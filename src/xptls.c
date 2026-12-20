/* ============================================================================
 *  XPSend - xptls.c
 *  TLS 1.2 传输层（mbedTLS，静态编入，不依赖系统 SChannel）。
 *
 *  为什么不用 Schannel：
 *    Win95/98/ME 的 SChannel 只到 SSL3/TLS1.0，XP 原生也只到 TLS1.0，
 *    而 LocalSend（Flutter/BoringSSL）要求 TLS1.2 以上。要"同一份 EXE 从 95
 *    跑到 11"，只能自带密码学实现。mbedTLS 是纯 C，正合适。
 *
 *  身份模型与 LocalSend 一致：自签名证书 + 不校验证书链（VERIFY_NONE）。
 *  也就是说 TLS 在这里提供的是"链路加密 + 防被动嗅探"，不是"证明对端是谁"。
 * ==========================================================================*/
#include "xpsend.h"
#include "xplang.h"
#include "xpsend_cert.h"

#include "mbedtls/ssl.h"
#include "mbedtls/entropy.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/x509_crt.h"
#include "mbedtls/pk.h"
#include "mbedtls/sha256.h"
#include "mbedtls/platform.h"

/* ------------------------------------------------------------ 全局状态 --- */

typedef struct {
    mbedtls_ssl_context ssl;
    SOCKET              s;
    int                 inited;
} XP_TLS;

static mbedtls_ssl_config      g_srv_conf;
static mbedtls_ssl_config      g_cli_conf;
static mbedtls_x509_crt        g_cert;
static mbedtls_pk_context      g_key;
static mbedtls_entropy_context g_ent;
static mbedtls_ctr_drbg_context g_drbg;

static int              g_tls_ok = 0;
static CRITICAL_SECTION g_tls_cs;
static int              g_tls_cs_init = 0;
static char             g_cert_note[64] = "内嵌证书";   /* 运行期用 TR() 取译名 */

static void tls_lock(void)
{
    if (!g_tls_cs_init) { InitializeCriticalSection(&g_tls_cs); g_tls_cs_init = 1; }
    EnterCriticalSection(&g_tls_cs);
}
static void tls_unlock(void) { LeaveCriticalSection(&g_tls_cs); }

/* ---------------------------------------------------------- 平台回调 --- */

/* mbedTLS 内部用 calloc/free，这里映射到进程堆 */
static void *tls_calloc(size_t n, size_t sz)
{
    void *p;
    if (n == 0 || sz == 0) return NULL;
    if (n > 0x10000000u / sz) return NULL;
    p = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (DWORD)(n * sz));
    return p;
}

static void tls_free(void *p)
{
    if (p) HeapFree(GetProcessHeap(), 0, p);
}

/* mbedTLS 的格式化回调（只在拼调试串/十六进制时用，功能需完整） */
int xp_tls_snprintf(char *buf, size_t n, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = xp_vsnprintf(buf, (int)n, fmt, ap);
    va_end(ap);
    return r;
}

/* 时间：mbedTLS 用它在解析证书时算有效期，不依赖 CRT 的 time() */
static mbedtls_time_t tls_time(mbedtls_time_t *out)
{
    SYSTEMTIME st;
    FILETIME   ft;
    ULARGE_INTEGER u;
    GetSystemTime(&st);
    if (!SystemTimeToFileTime(&st, &ft)) { if (out) *out = 0; return 0; }
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    /* FILETIME 起点 1601-01-01，转 Unix 纪元（秒） */
    u.QuadPart = u.QuadPart / 10000000ULL - 11644473600ULL;
    if (out) *out = (mbedtls_time_t)u.QuadPart;
    return (mbedtls_time_t)u.QuadPart;
}

/* 熵源：优先 CryptoAPI（动态加载，不污染导入表），失败则混合多种易变值 */
typedef BOOL (WINAPI *PFN_CRYPTACQ)(void **, const char *, const char *, DWORD, DWORD);
typedef BOOL (WINAPI *PFN_CRYPTGEN)(void *, DWORD, unsigned char *);
typedef BOOL (WINAPI *PFN_CRYPTREL)(void *, DWORD);

static int crypto_rand(unsigned char *buf, unsigned int len)
{
    static int tried = 0;
    static PFN_CRYPTACQ pAcq = NULL;
    static PFN_CRYPTGEN pGen = NULL;
    static PFN_CRYPTREL pRel = NULL;
    void *hProv = NULL;

    if (!tried) {
        HMODULE h = LoadLibraryA("advapi32.dll");
        if (h) {
            pAcq = (PFN_CRYPTACQ)GetProcAddress(h, "CryptAcquireContextA");
            pGen = (PFN_CRYPTGEN)GetProcAddress(h, "CryptGenRandom");
            pRel = (PFN_CRYPTREL)GetProcAddress(h, "CryptReleaseContext");
        }
        tried = 1;
    }
    if (!pAcq || !pGen) return 0;
    if (!pAcq(&hProv, NULL, NULL, 1 /*PROV_RSA_FULL*/, 0xF0000000 /*VERIFY_CONTEXT*/)) {
        if (!pAcq(&hProv, NULL, NULL, 1, 0)) return 0;
    }
    if (!pGen(hProv, len, buf)) { pRel(hProv, 0); return 0; }
    pRel(hProv, 0);
    return 1;
}

int mbedtls_hardware_poll(void *data, unsigned char *out, size_t len, size_t *olen)
{
    static unsigned int state = 0;
    size_t i;
    LARGE_INTEGER qpc;

    (void)data;
    if (crypto_rand(out, (unsigned int)len)) { *olen = len; return 0; }

    if (!state) {
        SYSTEMTIME st;
        GetLocalTime(&st);
        QueryPerformanceCounter(&qpc);
        state = (unsigned int)(qpc.LowPart ^ qpc.HighPart)
              ^ GetTickCount()
              ^ ((unsigned int)GetCurrentProcessId() << 16)
              ^ ((unsigned int)(size_t)&state)
              ^ ((unsigned int)st.wMilliseconds * 2654435761u)
              ^ ((unsigned int)st.wSecond << 24);
        if (!state) state = 0x1F123BB5u;
    }
    for (i = 0; i < len; i++) {
        state = state * 1103515245u + 12345u;
        out[i] = (unsigned char)((state >> 16) & 0xFF);
    }
    *olen = len;
    return 0;
}

/* ------------------------------------------------------------ 证书加载 --- */

static int read_whole_file(const char *path, unsigned char **out, int *outlen)
{
    HANDLE h;
    DWORD sz, rd = 0;
    unsigned char *p;

    h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    sz = GetFileSize(h, NULL);
    if (sz == 0xFFFFFFFF || sz == 0 || sz > 65536) { CloseHandle(h); return 0; }
    p = (unsigned char *)xp_alloc(sz + 1);
    if (!p) { CloseHandle(h); return 0; }
    if (!ReadFile(h, p, sz, &rd, NULL) || rd == 0) {
        xp_free(p); CloseHandle(h); return 0;
    }
    p[rd] = 0;
    CloseHandle(h);
    *out = p;
    *outlen = (int)rd;
    return 1;
}

/* 优先用 EXE 目录下的 xpsend.crt / xpsend.key（PEM 或 DER 均可） */
static int load_user_cert(void)
{
    char dir[XP_MAX_PATH], crt[XP_MAX_PATH], key[XP_MAX_PATH];
    unsigned char *cbuf = NULL, *kbuf = NULL;
    int clen = 0, klen = 0, ok = 0;

    xp_exe_dir(dir, sizeof(dir));
    xp_snprintf(crt, sizeof(crt), "%s\\xpsend.crt", dir);
    xp_snprintf(key, sizeof(key), "%s\\xpsend.key", dir);

    if (!read_whole_file(crt, &cbuf, &clen)) return 0;
    if (!read_whole_file(key, &kbuf, &klen)) { xp_free(cbuf); return 0; }

    if (mbedtls_x509_crt_parse(&g_cert, cbuf, (size_t)clen) == 0
        && mbedtls_pk_parse_key(&g_key, kbuf, (size_t)klen, NULL, 0,
                                mbedtls_ctr_drbg_random, &g_drbg) == 0) {
        ok = 1;
        xp_strcpy(g_cert_note, TR("用户证书"));
    }
    xp_free(cbuf);
    xp_free(kbuf);
    return ok;
}

static int load_embedded_cert(void)
{
    if (mbedtls_x509_crt_parse_der(&g_cert, xp_cert_der, sizeof(xp_cert_der)) != 0)
        return 0;
    if (mbedtls_pk_parse_key(&g_key, xp_key_der, sizeof(xp_key_der), NULL, 0,
                             mbedtls_ctr_drbg_random, &g_drbg) != 0)
        return 0;
    return 1;
}

/* ---------------------------------------------------------------- 初始化 --- */

int tls_init(void)
{
    int rc;
    static const char pers[] = "xpsend-tls";

    tls_lock();
    if (g_tls_ok) { tls_unlock(); return 1; }

    mbedtls_ssl_config_init(&g_srv_conf);
    mbedtls_ssl_config_init(&g_cli_conf);
    mbedtls_x509_crt_init(&g_cert);
    mbedtls_pk_init(&g_key);
    mbedtls_entropy_init(&g_ent);
    mbedtls_ctr_drbg_init(&g_drbg);

    mbedtls_platform_set_calloc_free(tls_calloc, tls_free);
    mbedtls_platform_set_time(tls_time);

    rc = mbedtls_ctr_drbg_seed(&g_drbg, mbedtls_entropy_func, &g_ent,
                               (const unsigned char *)pers, sizeof(pers) - 1);
    if (rc != 0) {
        xp_log(TR("TLS: 随机数发生器初始化失败 (-0x%04X)"), (unsigned)-rc);
        goto fail;
    }

    if (!load_user_cert() && !load_embedded_cert()) {
        xp_log(TR("TLS: 证书/私钥加载失败，退回明文 HTTP"));
        goto fail;
    }

    /* 服务端配置 */
    rc = mbedtls_ssl_config_defaults(&g_srv_conf, MBEDTLS_SSL_IS_SERVER,
                                     MBEDTLS_SSL_TRANSPORT_STREAM,
                                     MBEDTLS_SSL_PRESET_DEFAULT);
    if (rc != 0) { xp_log(TR("TLS: 服务端配置失败 (-0x%04X)"), (unsigned)-rc); goto fail; }
    mbedtls_ssl_conf_rng(&g_srv_conf, mbedtls_ctr_drbg_random, &g_drbg);
    mbedtls_ssl_conf_authmode(&g_srv_conf, MBEDTLS_SSL_VERIFY_NONE);
    mbedtls_ssl_conf_min_tls_version(&g_srv_conf, MBEDTLS_SSL_VERSION_TLS1_2);
    if (mbedtls_ssl_conf_own_cert(&g_srv_conf, &g_cert, &g_key) != 0) {
        xp_log(TR("TLS: 服务端证书绑定失败"));
        goto fail;
    }

    /* 客户端配置 */
    rc = mbedtls_ssl_config_defaults(&g_cli_conf, MBEDTLS_SSL_IS_CLIENT,
                                     MBEDTLS_SSL_TRANSPORT_STREAM,
                                     MBEDTLS_SSL_PRESET_DEFAULT);
    if (rc != 0) { xp_log(TR("TLS: 客户端配置失败 (-0x%04X)"), (unsigned)-rc); goto fail; }
    mbedtls_ssl_conf_rng(&g_cli_conf, mbedtls_ctr_drbg_random, &g_drbg);
    /* 与 LocalSend 生态一致：不校验证书链，只加密链路 */
    mbedtls_ssl_conf_authmode(&g_cli_conf, MBEDTLS_SSL_VERIFY_NONE);
    mbedtls_ssl_conf_min_tls_version(&g_cli_conf, MBEDTLS_SSL_VERSION_TLS1_2);

    g_tls_ok = 1;
    tls_unlock();
    return 1;

fail:
    tls_unlock();
    return 0;
}

int tls_ready(void) { return g_tls_ok; }

const char *tls_cert_source(void) { return TR(g_cert_note); }

/* 服务证书的 SHA-256，大写十六进制。
 * LocalSend 协议规定：HTTPS 模式下设备的 fingerprint 必须是证书的 SHA-256，
 * 官方客户端靠它区分设备、过滤“发现自己”。明文模式仍是随机串。 */
int tls_cert_fingerprint(char *out, int cap)
{
    unsigned char dg[32];
    int i, n = 0;

    if (cap > 0) out[0] = 0;
    if (!g_tls_ok || !g_cert.raw.p || g_cert.raw.len == 0) return 0;
    if (cap < 65) return 0;
    if (mbedtls_sha256(g_cert.raw.p, g_cert.raw.len, dg, 0) != 0) return 0;
    for (i = 0; i < 32; i++) {
        static const char hx[] = "0123456789ABCDEF";
        out[n++] = hx[(dg[i] >> 4) & 0xF];
        out[n++] = hx[dg[i] & 0xF];
    }
    out[n] = 0;
    return 1;
}

/* 文件 SHA-256（流式，64KB 一读，不在内存里整份装载）。
 * 用于 prepare-upload 里可选的 sha256 字段：对端收到后据此校验，
 * 不一致时要回 422 —— 这是协议里唯一能发现“传坏了”的手段。 */
int sha256_file(const char *path, char *hexout, int cap)
{
    mbedtls_sha256_context ctx;
    unsigned char dg[32];
    unsigned char *buf;
    HANDLE h;
    DWORD  rd = 0;
    int    i, n = 0, ok = 0;

    if (cap > 0) hexout[0] = 0;
    if (cap < 65) return 0;
    h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                    NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;

    buf = (unsigned char *)xp_alloc(65536);
    if (!buf) { CloseHandle(h); return 0; }

    mbedtls_sha256_init(&ctx);
    if (mbedtls_sha256_starts(&ctx, 0) == 0) {
        for (;;) {
            if (!ReadFile(h, buf, 65536, &rd, NULL) || rd == 0) break;
            if (mbedtls_sha256_update(&ctx, buf, rd) != 0) break;
        }
        if (mbedtls_sha256_finish(&ctx, dg) == 0) ok = 1;
    }
    mbedtls_sha256_free(&ctx);
    xp_free(buf);
    CloseHandle(h);

    if (!ok) return 0;
    for (i = 0; i < 32; i++) {
        static const char hx[] = "0123456789ABCDEF";
        hexout[n++] = hx[(dg[i] >> 4) & 0xF];
        hexout[n++] = hx[dg[i] & 0xF];
    }
    hexout[n] = 0;
    return 1;
}

/* ---------------------------------------------------------- BIO 回调 --- */

static int bio_send(void *ctx, const unsigned char *buf, size_t len)
{
    XP_TLS *t = (XP_TLS *)ctx;
    int n = send(t->s, (const char *)buf, (int)len, 0);
    if (n <= 0) return MBEDTLS_ERR_SSL_WANT_WRITE;
    return n;
}

static int bio_recv(void *ctx, unsigned char *buf, size_t len)
{
    XP_TLS *t = (XP_TLS *)ctx;
    int n = recv(t->s, (char *)buf, (int)len, 0);
    if (n == 0) return MBEDTLS_ERR_SSL_CONN_EOF;
    if (n < 0)  return MBEDTLS_ERR_SSL_WANT_READ;
    return n;
}

/* 阻塞式握手，带 20 秒总超时（对端不发数据时不至于永远卡住） */
static int do_handshake(XP_TLS *t)
{
    DWORD t0 = GetTickCount();
    int   rc;

    for (;;) {
        rc = mbedtls_ssl_handshake(&t->ssl);
        if (rc == 0) return 1;
        if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) {
            if ((int)(GetTickCount() - t0) > 20000) {
                xp_log(TR("TLS 握手超时"));
                return 0;
            }
            Sleep(2);
            continue;
        }
        xp_log(TR("TLS 握手失败: -0x%04X"), (unsigned)-rc);
        return 0;
    }
}

static XP_TLS *tls_new(SOCKET s, mbedtls_ssl_config *conf)
{
    XP_TLS *t;
    int tmo = 8000;

    if (!g_tls_ok) return NULL;
    t = (XP_TLS *)tls_calloc(1, sizeof(XP_TLS));
    if (!t) return NULL;
    t->s = s;
    mbedtls_ssl_init(&t->ssl);
    t->inited = 1;

    /* 收发超时：让阻塞的 recv 能定期返回，握手与读写循环才有机会检查超时 */
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tmo, sizeof(tmo));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&tmo, sizeof(tmo));

    if (mbedtls_ssl_setup(&t->ssl, conf) != 0) {
        mbedtls_ssl_free(&t->ssl);
        tls_free(t);
        return NULL;
    }
    mbedtls_ssl_set_bio(&t->ssl, t, bio_send, bio_recv, NULL);
    return t;
}

static void tls_destroy(XP_TLS *t)
{
    if (!t) return;
    mbedtls_ssl_free(&t->ssl);
    tls_free(t);
}

/* 服务端：为刚 accept 的连接建立 TLS */
int tls_srv_attach(XIO *io)
{
    XP_TLS *t;

    if (!io || !g_tls_ok) return 0;
    t = tls_new(io->s, &g_srv_conf);
    if (!t) return 0;
    if (!do_handshake(t)) { tls_destroy(t); return 0; }
    io->tls = t;
    return 1;
}

/* 客户端：连上之后建立 TLS；失败返回 0，调用方决定是否退回明文 */
int tls_cli_attach(XIO *io, const char *ip, int port)
{
    XP_TLS *t;

    (void)ip;
    (void)port;
    if (!io || !g_tls_ok) return 0;
    t = tls_new(io->s, &g_cli_conf);
    if (!t) return 0;
    /* 客户端侧必须显式设置主机名才能做 SNI；不需要，跳过 */
    if (!do_handshake(t)) { tls_destroy(t); return 0; }
    io->tls = t;
    return 1;
}

/* 窥探首字节判断是 TLS ClientHello(0x16) 还是明文 HTTP 方法名 */
int tls_peek_is_tls(SOCKET s)
{
    unsigned char b = 0;
    int n = recv(s, (char *)&b, 1, MSG_PEEK);
    if (n <= 0) return 0;
    return b == 0x16;
}

/* ------------------------------------------------------------ 读写封装 --- */

int xio_recv(XIO *io, char *buf, int len)
{
    if (!io) return -1;
    if (io->tls) {
        XP_TLS *t = (XP_TLS *)io->tls;
        DWORD t0 = GetTickCount();
        for (;;) {
            int rc = mbedtls_ssl_read(&t->ssl, (unsigned char *)buf, (size_t)len);
            if (rc > 0) return rc;
            if (rc == 0 || rc == MBEDTLS_ERR_SSL_CONN_EOF
                || rc == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) return 0;
            if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) {
                if ((int)(GetTickCount() - t0) > 30000) return -1;
                Sleep(1);
                continue;
            }
            return -1;
        }
    }
    return recv(io->s, buf, len, 0);
}

int xio_send(XIO *io, const char *buf, int len)
{
    int sent = 0;

    if (!io) return 0;
    if (io->tls) {
        XP_TLS *t = (XP_TLS *)io->tls;
        DWORD t0 = GetTickCount();
        while (sent < len) {
            int rc = mbedtls_ssl_write(&t->ssl, (const unsigned char *)buf + sent,
                                       (size_t)(len - sent));
            if (rc > 0) { sent += rc; continue; }
            if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) {
                if ((int)(GetTickCount() - t0) > 30000) return 0;
                Sleep(1);
                continue;
            }
            return 0;
        }
        return sent;
    }
    while (sent < len) {
        int n = send(io->s, buf + sent, len - sent, 0);
        if (n <= 0) return 0;
        sent += n;
    }
    return sent;
}

void xio_close(XIO *io)
{
    if (!io) return;
    if (io->tls) {
        XP_TLS *t = (XP_TLS *)io->tls;
        mbedtls_ssl_close_notify(&t->ssl);
        tls_destroy(t);
        io->tls = NULL;
    }
    if (io->s != INVALID_SOCKET) {
        closesocket(io->s);
        io->s = INVALID_SOCKET;
    }
}
