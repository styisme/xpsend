/* ============================================================================
 *  XPSend - xphttp.c
 *  自带的 HTTP/1.1 服务端与客户端（仅实现协议所需子集）。
 *  不使用 WinHTTP / WinInet —— 它们在 Win95 上不存在或行为不一致。
 *
 *  接口（与 LocalSend v2 对齐）：
 *    GET  /api/localsend/v2/info
 *    POST /api/localsend/v2/register
 *    POST /api/localsend/v2/prepare-upload
 *    POST /api/localsend/v2/upload?sessionId=&fileId=&token=
 *    POST /api/localsend/v2/cancel?sessionId=
 * ==========================================================================*/
#include "xpsend.h"
#include "xplang.h"
#include "mbedtls/sha256.h"

#ifndef SO_RCVTIMEO
#define SO_RCVTIMEO 0x1006
#endif
#ifndef SO_SNDTIMEO
#define SO_SNDTIMEO 0x1005
#endif

#define RX_CHUNK 65536

static SOCKET           g_lsn = INVALID_SOCKET;
static HANDLE           g_srv_th = NULL;
static volatile int     g_srv_run = 0;
static HWND             g_srv_hwnd = NULL;

int http_srv_running(void) { return g_srv_run; }

/* ============================================================ 接收会话 === */

typedef struct {
    /* 官方客户端的 fileId 是 UUID v4（36 字符带连字符），1.3.1 之前这里只有 16
     * 字节，key 被截断后回给客户端的令牌表对不上，对方直接判 "Invalid
     * prepare-upload response"。 */
    char    id[64];
    char    token[24];
    char    name[128];
    char    outpath[XP_MAX_PATH];
    char    sha[68];            /* 对端声明的 SHA-256（可空），收到后据此校验 */
    XP_U64  size;
    int     xferidx;
    int     got;
} SESSFILE;

typedef struct {
    int      active;
    char     sessionId[40];
    char     peer[64];
    char     peerip[32];
    int      nfiles;
    SESSFILE f[XP_MAX_FILES];
} XPSESS;

static XPSESS g_sess;

/* ------------------------------------------------ 下载分享（download API） ---
 * 把本机队列里的文件挂成一个只读会话：
 *   浏览器打开 http://<ip>:<port>/  → 列出文件 → GET /api/localsend/v2/download
 *   官方客户端有 download:true 时会走 POST prepare-download 拿清单，再逐个 GET。
 * 分享用明文 HTTP（浏览器不认自签名证书，这也是协议本身的要求）。
 * ------------------------------------------------------------------------ */
typedef struct {
    int    used;
    char   id[64];
    char   name[128];
    char   path[XP_MAX_PATH];
    char   type[80];
    XP_U64 size;
} SHAREFILE;

static SHAREFILE g_share[XP_MAX_FILES];
static int       g_share_n = 0;
static char      g_share_sid[40];

int share_count(void) { return g_share_n; }

const char *share_session(void) { return g_share_sid; }

static void rand_hex_id(char *out, int cap, int bytes)
{
    unsigned char rb[16];
    static const char hx[] = "0123456789ABCDEF";
    int i, n = 0;

    if (bytes > 16) bytes = 16;
    xp_random_bytes(rb, bytes);
    for (i = 0; i < bytes && n + 2 < cap; i++) {
        out[n++] = hx[(rb[i] >> 4) & 0xF];
        out[n++] = hx[rb[i] & 0xF];
    }
    out[n] = 0;
}

/* 用法：只保留文件名做显示名，路径本身留在内存里不对外暴露 */
void share_end(void)
{
    memset(g_share, 0, sizeof(g_share));
    g_share_n = 0;
    g_share_sid[0] = 0;
}

/* 把发送队列里还没发出的文件建成分享清单。
 * 目录递归在入队时已经展开过，所以这里逐个文件都是真实存在的路径。 */
int share_begin_from_queue(void)
{
    int i, n = 0;

    share_end();
    xfer_lock();
    for (i = 0; i < XP_MAX_XFER && n < XP_MAX_FILES; i++) {
        XP_XFER *x = xfer_ref(i);
        SHAREFILE *s;
        if (!x || !x->used || x->dir != XF_SEND) continue;
        if (x->state == XS_DONE || x->state == XS_CANCEL) continue;
        if (GetFileAttributesA(x->path) == 0xFFFFFFFF) continue;
        s = &g_share[n];
        s->used = 1;
        s->size = x->size;
        xp_strncpy(s->path, x->path, sizeof(s->path) - 1);
        xp_strncpy(s->name, x->name, sizeof(s->name) - 1);
        xp_strncpy(s->type, mime_type(x->name), sizeof(s->type) - 1);
        {
            char id[16];
            xp_sprintf(id, sizeof(id), "f%d", n);
            xp_strncpy(s->id, id, sizeof(s->id) - 1);
        }
        n++;
    }
    xfer_unlock();

    g_share_n = n;
    if (n > 0) rand_hex_id(g_share_sid, sizeof(g_share_sid), 12);
    else g_share_sid[0] = 0;
    return n;
}

int share_info(int i, char *name, int ncap, XP_U64 *size,
               char *id, int idcap, char *type, int tcap)
{
    SHAREFILE *s;
    if (i < 0 || i >= g_share_n) return 0;
    s = &g_share[i];
    if (!s->used) return 0;
    if (name) xp_strncpy(name, s->name, (unsigned int)ncap - 1), name[ncap - 1] = 0;
    if (id)   xp_strncpy(id, s->id, (unsigned int)idcap - 1), id[idcap - 1] = 0;
    if (type) xp_strncpy(type, s->type, (unsigned int)tcap - 1), type[tcap - 1] = 0;
    if (size) *size = s->size;
    return 1;
}

int share_lookup(const char *id, char *path, int cap, XP_U64 *size)
{
    int i;
    for (i = 0; i < g_share_n; i++) {
        if (g_share[i].used && xp_strcmp(g_share[i].id, id) == 0) {
            xp_strncpy(path, g_share[i].path, (unsigned int)cap - 1);
            path[cap - 1] = 0;
            if (size) *size = g_share[i].size;
            return 1;
        }
    }
    return 0;
}

static SHAREFILE *share_by_index_id(const char *id, int *index)
{
    int i;
    for (i = 0; i < g_share_n; i++) {
        if (g_share[i].used && xp_strcmp(g_share[i].id, id) == 0) {
            if (index) *index = i;
            return &g_share[i];
        }
    }
    return NULL;
}

/* ========================================================== 连接缓冲 === */

typedef struct {
    XIO    io;
    char   buf[4096];
    int    len;
    int    pos;
} XCONN;

static int xc_fill(XCONN *c)
{
    int n;
    if (c->pos < c->len) return 1;
    c->pos = 0;
    c->len = 0;
    n = xio_recv(&c->io, c->buf, sizeof(c->buf));
    if (n <= 0) return 0;
    c->len = n;
    return 1;
}

static int xc_readline(XCONN *c, char *out, int cap)
{
    int n = 0;
    for (;;) {
        int ch;
        if (!xc_fill(c)) break;
        ch = (unsigned char)c->buf[c->pos++];
        if (ch == '\n') break;
        if (ch == '\r') continue;
        if (n + 1 < cap) out[n++] = (char)ch;
        if (n >= cap - 1) {
            /* 超长行：丢弃剩余部分 */
            while (xc_fill(c)) {
                if (c->buf[c->pos++] == '\n') break;
            }
            break;
        }
    }
    out[n] = 0;
    return n;
}

static int xc_read(XCONN *c, char *dst, int want)
{
    int got = 0;
    while (got < want) {
        int avail = c->len - c->pos;
        if (avail > 0) {
            int take = want - got;
            if (take > avail) take = avail;
            memcpy(dst + got, c->buf + c->pos, (unsigned int)take);
            c->pos += take;
            got += take;
            continue;
        }
        c->pos = c->len = 0;
        {
            int n = xio_recv(&c->io, dst + got, want - got);
            if (n <= 0) break;
            got += n;
        }
    }
    return got;
}


/* ------------------------------------------------------- 请求体读取 --- */
/* 官方 LocalSend 2.x 上传文件时把文件做成流当 body（reqwest 的 wrap_stream），
 * 于是没有 Content-Length，走 Transfer-Encoding: chunked。
 * 1.3.0 之前只认 Content-Length，对方一传就是空 body，表现为"能发现但传不了"。
 * 这里统一成一个小迭代器，上层不再关心用的是哪种方式。 */
typedef struct {
    XCONN *c;
    long   remain;      /* Content-Length 还剩多少（chunked 时不用） */
    int    chunked;
    int    chunk_left;  /* 当前分块还剩多少字节 */
    int    done;
} XBODY;

static void xbody_init(XBODY *b, XCONN *c, long clen, int chunked)
{
    b->c = c;
    b->remain = clen;
    b->chunked = chunked;
    b->chunk_left = 0;
    b->done = (!chunked && clen <= 0);
}

/* 取下一个分块长度；0 = 结束，-1 = 出错。分号后的扩展直接忽略。 */
static long xbody_next_chunk(XBODY *b)
{
    char line[64];
    long n = 0;
    int  i = 0, any = 0;

    if (xc_readline(b->c, line, sizeof(line)) <= 0) return -1;
    while (line[i] == ' ' || line[i] == '\t') i++;
    for (; line[i]; i++) {
        int d;
        char ch = line[i];
        if (ch == ';' || ch == ' ' || ch == '\t') break;
        if (ch >= '0' && ch <= '9') d = ch - '0';
        else if (ch >= 'a' && ch <= 'f') d = ch - 'a' + 10;
        else if (ch >= 'A' && ch <= 'F') d = ch - 'A' + 10;
        else return -1;
        n = n * 16 + d;
        any = 1;
        if (n > 0x7FFFFFFFL) return -1;
    }
    return any ? n : -1;
}

/* 读请求体：>0 = 本次读到的字节数，0 = 正常结束，-1 = 连接坏了 */
static int xbody_read(XBODY *b, char *dst, int want)
{
    int got = 0;

    while (got < want && !b->done) {
        if (b->chunked) {
            int take;
            if (b->chunk_left == 0) {
                long n = xbody_next_chunk(b);
                if (n < 0) return -1;
                if (n == 0) {
                    char line[64];      /* 吃掉 trailer，直到空行 */
                    while (xc_readline(b->c, line, sizeof(line)) > 0) { }
                    b->done = 1;
                    break;
                }
                b->chunk_left = (int)n;
            }
            take = want - got;
            if (take > b->chunk_left) take = b->chunk_left;
            take = xc_read(b->c, dst + got, take);
            if (take <= 0) return -1;
            got += take;
            b->chunk_left -= take;
            if (b->chunk_left == 0) {
                char crlf[4];
                if (xc_read(b->c, crlf, 2) != 2) return -1;
            }
        } else {
            int take = want - got;
            if ((long)take > b->remain) take = (int)b->remain;
            if (take <= 0) { b->done = 1; break; }
            take = xc_read(b->c, dst + got, take);
            if (take <= 0) { b->done = 1; break; }
            got += take;
            b->remain -= take;
            if (b->remain <= 0) b->done = 1;
        }
    }
    return got;
}

/* 把整个请求体读进内存（prepare-upload 这种 JSON）。返回长度，-1 = 失败 */
static int xbody_read_all(XCONN *c, long clen, int chunked, char **out, int cap)
{
    XBODY b;
    char *buf;
    int total = 0;

    buf = (char *)xp_alloc((unsigned int)cap + 1);
    if (!buf) return -1;
    xbody_init(&b, c, clen, chunked);
    for (;;) {
        int n = xbody_read(&b, buf + total, cap - total);
        if (n < 0) { xp_free(buf); return -1; }
        if (n == 0) break;
        total += n;
        if (total >= cap) break;        /* 超上限：当成坏请求 */
    }
    buf[total] = 0;
    *out = buf;
    return total;
}

static int send_all(XIO *io, const char *buf, int len);

/* 客户端带 Expect: 100-continue 时先回一个临时响应，
 * 否则它要等 ~1 秒超时才发 body（甚至不发）。 */
static void http_continue(XCONN *c)
{
    const char *s = "HTTP/1.1 100 Continue\r\n\r\n";
    send_all(&c->io, s, (int)xp_strlen(s));
}

/* 发送全部数据（明文或 TLS 由 xio_send 决定） */
static int send_all(XIO *io, const char *buf, int len)
{
    return xio_send(io, buf, len) == len;
}

/* ========================================================= 客户端 === */

/* 建一条 TCP 连接（不含 TLS） */
static int conn_connect(XP_CONN *c)
{
    struct sockaddr_in addr;
    int tmo = 8000;

    c->io.s = socket(AF_INET, SOCK_STREAM, 0);
    if (c->io.s == INVALID_SOCKET) return 0;

    setsockopt(c->io.s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tmo, sizeof(tmo));
    setsockopt(c->io.s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&tmo, sizeof(tmo));

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)c->port);
    addr.sin_addr.s_addr = inet_addr(c->ip);
    if (connect(c->io.s, (struct sockaddr *)&addr, sizeof(addr)) == SOCKET_ERROR) {
        closesocket(c->io.s);
        c->io.s = INVALID_SOCKET;
        return 0;
    }
    return 1;
}

int http_conn_open(XP_CONN *c, const char *ip, int port, int tlsmode)
{
    c->io.s = INVALID_SOCKET;
    c->io.tls = NULL;
    c->port = port;
    xp_strncpy(c->ip, ip, sizeof(c->ip) - 1);

    if (!conn_connect(c)) return 0;

    if (tlsmode != 0) {
        if (tls_ready() && tls_cli_attach(&c->io, ip, port)) return 1;
        if (tlsmode > 0) {
            /* 明确要求 TLS 却失败：不再退回明文 */
            http_conn_close(c);
            return 0;
        }
        /* 自动模式：TLS 握手失败，重连一次用明文（对端可能是老版本 XPSend） */
        http_conn_close(c);
        if (!conn_connect(c)) return 0;
    }
    return 1;
}

void http_conn_close(XP_CONN *c)
{
    xio_close(&c->io);
}

/* 解析响应：返回状态码，正文写入 resp */
static int read_response(XIO *io, char *resp, int rcap, int *blen, int *code)
{
    char hdr[1024];
    int  total = 0, want = -1, n;
    int  rd = 0;

    *code = 0;
    *blen = 0;

    /* 状态行 */
    for (;;) {
        char ch;
        n = xio_recv(io, &ch, 1);
        if (n <= 0) return 0;
        if (ch == '\n') break;
        if (ch != '\r' && rd < (int)sizeof(hdr) - 1) hdr[rd++] = ch;
    }
    hdr[rd] = 0;
    {
        char *sp = xp_strchr(hdr, ' ');
        if (sp) *code = xp_atoi(sp + 1);
    }

    /* 头部 */
    for (;;) {
        rd = 0;
        for (;;) {
            char ch;
            n = xio_recv(io, &ch, 1);
            if (n <= 0) { hdr[rd] = 0; break; }
            if (ch == '\n') break;
            if (ch != '\r' && rd < (int)sizeof(hdr) - 1) hdr[rd++] = ch;
        }
        hdr[rd] = 0;
        if (rd == 0) break;
        if (xp_stricmp("Content-Length:", hdr) == 0) {
            want = xp_atoi(hdr + 15);
        } else {
            char low[64];
            xp_strncpy(low, hdr, 15);
            low[15] = 0;
            if (xp_stricmp(low, "content-length:") == 0) want = xp_atoi(hdr + 15);
        }
    }

    if (want < 0) want = rcap - 1;
    if (want > rcap - 1) want = rcap - 1;

    while (total < want) {
        n = xio_recv(io, resp + total, want - total);
        if (n <= 0) break;
        total += n;
    }
    resp[total] = 0;
    *blen = total;
    return 1;
}

int http_call(XP_CONN *c, const char *method, const char *path,
              const char *ctype, const char *body, int blen,
              char *resp, int rcap, int *code)
{
    XPBUF h;
    int ok, rl = 0;

    if (!c || c->io.s == INVALID_SOCKET) return 0;

    xb_init(&h, 512);
    xb_addf(&h, "%s %s HTTP/1.1\r\n", method, path);
    xb_addf(&h, "Host: %s:%d\r\n", c->ip, c->port);
    xb_add(&h, "User-Agent: XPSend/" XP_VERSION_STRING "\r\n");
    xb_add(&h, "Accept: application/json\r\n");
    xb_add(&h, "Connection: close\r\n");
    if (body) {
        xb_add(&h, "Content-Type: ");
        xb_add(&h, ctype ? ctype : "application/json");
        xb_add(&h, "\r\n");
        xb_addf(&h, "Content-Length: %d\r\n", blen);
    } else if (xp_strcmp(method, "POST") == 0) {
        xb_add(&h, "Content-Length: 0\r\n");
    }
    xb_add(&h, "\r\n");

    ok = send_all(&c->io, h.p, h.len);
    xb_free(&h);
    if (!ok) return 0;
    if (body && blen > 0) {
        if (!send_all(&c->io, body, blen)) return 0;
    }
    if (!read_response(&c->io, resp, rcap, &rl, code)) return 0;
    return 1;
}

/* 流式上传：边读文件边发，支持进度回调与取消 */
int http_put_file(XP_CONN *c, const char *route, const char *qs,
                  const char *path, XP_U64 size,
                  int xfer_index, int *cancelled)
{
    XPBUF h;
    HANDLE fh;
    char  *chunk;
    XP_U64 sent = 0;
    int    ok = 1;
    DWORD  last_ui = 0;

    fh = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                     NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (fh == INVALID_HANDLE_VALUE) return 0;

    xb_init(&h, 512);
    xb_addf(&h, "POST %s%s HTTP/1.1\r\n", route ? route : "/api/localsend/v2/upload", qs);
    xb_addf(&h, "Host: %s:%d\r\n", c->ip, c->port);
    xb_add(&h, "User-Agent: XPSend/" XP_VERSION_STRING "\r\n");
    xb_add(&h, "Content-Type: application/octet-stream\r\n");
    xb_addf(&h, "Content-Length: %I64u\r\n", size);
    xb_add(&h, "Connection: close\r\n\r\n");
    ok = send_all(&c->io, h.p, h.len);
    xb_free(&h);

    chunk = (char *)xp_alloc(RX_CHUNK);
    if (!chunk) { CloseHandle(fh); return 0; }

    while (ok && sent < size) {
        DWORD got = 0;
        int   want = RX_CHUNK;

        if (cancelled && *cancelled) { ok = 0; break; }
        if ((XP_U64)want > size - sent) want = (int)(size - sent);

        if (!ReadFile(fh, chunk, (DWORD)want, &got, NULL) || got == 0) { ok = 0; break; }
        if (!send_all(&c->io, chunk, (int)got)) { ok = 0; break; }
        sent += got;

        if (xfer_index >= 0 && GetTickCount() - last_ui > 120) {
            last_ui = GetTickCount();
            xfer_lock();
            {
                XP_XFER *x = xfer_ref(xfer_index);
                if (x) x->done = sent;
            }
            xfer_unlock();
            if (g_hwnd) PostMessage(g_hwnd, WM_XP_XFER, 0, 0);
        }
    }

    xp_free(chunk);
    CloseHandle(fh);

    if (xfer_index >= 0) {
        xfer_lock();
        {
            XP_XFER *x = xfer_ref(xfer_index);
            if (x) x->done = sent;
        }
        xfer_unlock();
    }

    if (ok) {
        char resp[512];
        int  blen = 0, code = 0;
        ok = read_response(&c->io, resp, sizeof(resp), &blen, &code);
        if (ok && code != 200 && code != 204) ok = 0;
    }
    return ok;
}

/* ====================================================== 服务端工具 === */

static void http_resp(XCONN *c, int code, const char *ctype, const char *body, int blen)
{
    XPBUF h;
    const char *reason = "OK";
    if (code == 204) reason = "No Content";
    else if (code == 400) reason = "Bad Request";
    else if (code == 401) reason = "Unauthorized";
    else if (code == 403) reason = "Forbidden";
    else if (code == 404) reason = "Not Found";
    else if (code == 409) reason = "Conflict";
    else if (code == 422) reason = "Unprocessable Entity";
    else if (code == 429) reason = "Too Many Requests";
    else if (code == 500) reason = "Internal Server Error";

    xb_init(&h, 256);
    xb_addf(&h, "HTTP/1.1 %d %s\r\n", code, reason);
    xb_add(&h, "Server: XPSend/" XP_VERSION_STRING "\r\n");
    xb_add(&h, "Connection: close\r\n");
    if (body && blen > 0) {
        xb_addf(&h, "Content-Type: %s\r\n", ctype ? ctype : "application/json");
        xb_addf(&h, "Content-Length: %d\r\n", blen);
    } else {
        xb_add(&h, "Content-Length: 0\r\n");
    }
    xb_add(&h, "\r\n");
    send_all(&c->io, h.p, h.len);
    xb_free(&h);
    if (body && blen > 0) send_all(&c->io, body, blen);
}

static void build_self_info(XPBUF *b)
{
    xb_add(b, "{");
    peer_build_info(b);
    xb_add(b, ",\"announce\":false}");
}

/* v1 的 /info 只认这几个字段（老版本客户端按固定结构解析，多了无所谓但少了不行） */
static void build_self_info_v1(XPBUF *b)
{
    xb_add(b, "{\"alias\":");
    xb_js(b, g_cfg.alias);
    xb_add(b, ",\"version\":");
    xb_js(b, XP_PROTO_VER);
    xb_add(b, ",\"deviceModel\":\"XPSend " XP_VERSION_STRING "\",");
    xb_add(b, "\"deviceType\":\"desktop\",\"fingerprint\":");
    xb_js(b, g_cfg.fingerprint);
    xb_addf(b, ",\"download\":%s}", share_count() > 0 ? "true" : "false");
}

/* 把 /api/localsend/v1/xxx 与 /api/localsend/v2/xxx 拆成 (版本, 名字)。
 * "/" 单独处理（浏览器的分享页）。返回 0 表示路径不认识。 */
static int split_route(const char *path, char *name, int cap, int *v1)
{
    const char *p1 = "/api/localsend/v1/";
    const char *p2 = "/api/localsend/v2/";
    name[0] = 0;
    *v1 = 0;
    if (!path || !path[0] || xp_strcmp(path, "/") == 0) return 1;
    /* 前缀长度用 xp_strlen 现算：写死的 19 是错的（真实长度 18），
     * 会让每个 /api/localsend/v2/... 都落到 404 —— 1.3.0 的致命 bug。 */
    {
        int n1 = (int)xp_strlen(p1);
        int n2 = (int)xp_strlen(p2);
        if (xp_strncmp(path, p1, (unsigned int)n1) == 0) {
            *v1 = 1;
            xp_strncpy(name, path + n1, (unsigned int)cap - 1);
            return 1;
        }
        if (xp_strncmp(path, p2, (unsigned int)n2) == 0) {
            *v1 = 0;
            xp_strncpy(name, path + n2, (unsigned int)cap - 1);
            return 1;
        }
    }
    return 0;
}

/* 取查询参数 */
static void qs_param(const char *qs, const char *key, char *out, int cap)
{
    char pat[64];
    const char *p;
    out[0] = 0;
    if (!qs) return;
    xp_strcpy(pat, key);
    xp_strcat(pat, "=");
    p = xp_strstr(qs, pat);
    if (p) {
        int i = 0;
        p += xp_strlen(pat);
        while (*p && *p != '&' && i < cap - 1) out[i++] = *p++;
        out[i] = 0;
        /* 简单 %XX 解码 */
        {
            char dec[256];
            int  di = 0, si = 0;
            while (out[si] && di < (int)sizeof(dec) - 1) {
                if (out[si] == '%' && out[si + 1] && out[si + 2]) {
                    int h1 = out[si + 1], h2 = out[si + 2];
                    int v = 0;
                    if (h1 >= '0' && h1 <= '9') v = (h1 - '0') << 4;
                    else if (h1 >= 'A' && h1 <= 'F') v = (h1 - 'A' + 10) << 4;
                    else if (h1 >= 'a' && h1 <= 'f') v = (h1 - 'a' + 10) << 4;
                    if (h2 >= '0' && h2 <= '9') v |= (h2 - '0');
                    else if (h2 >= 'A' && h2 <= 'F') v |= (h2 - 'A' + 10);
                    else if (h2 >= 'a' && h2 <= 'f') v |= (h2 - 'a' + 10);
                    dec[di++] = (char)v;
                    si += 3;
                } else if (out[si] == '+') {
                    dec[di++] = ' ';
                    si++;
                } else {
                    dec[di++] = out[si++];
                }
            }
            dec[di] = 0;
            xp_strncpy(out, dec, (unsigned int)cap - 1);
            out[cap - 1] = 0;
        }
    }
}

/* PIN 配对：本机设了 pin 之后，prepare-upload / prepare-download 必须带
 * ?pin=xxxx 且一致，否则回 401（协议规定：缺 PIN 与 PIN 错都是 401）。
 * 这只是“防隔壁同事误点接收”的低门槛保护，不是安全机制 —— 明文 HTTP 下
 * PIN 在链路上是可见的，真要防人请开 TLS。 */
static int pin_ok(const char *qs)
{
    char got[16];
    if (!g_cfg.pin[0]) return 1;
    qs_param(qs, "pin", got, sizeof(got));
    return xp_strcmp(got, g_cfg.pin) == 0;
}

/* 信任设备：ini 里存指纹列表，来自这些设备的请求即便没开“自动接收”也直接收 */
static int is_trusted(const char *fp)
{
    const char *p = g_cfg.trusted;
    char item[80];

    if (!fp || !fp[0] || !p || !p[0]) return 0;
    while (*p) {
        int n = 0;
        while (*p && *p != ',' && *p != ' ') {
            if (n < (int)sizeof(item) - 1) item[n++] = *p;
            p++;
        }
        item[n] = 0;
        if (n > 0 && xp_stricmp(item, fp) == 0) return 1;
        while (*p == ',' || *p == ' ') p++;
    }
    return 0;
}

/* 只保留文件名，防目录穿越 */
static void sanitize_name(const char *in, char *out, int cap)
{
    const char *base = in;
    const char *p = in;
    int i = 0;
    while (*p) {
        if (*p == '\\' || *p == '/' || *p == ':') base = p + 1;
        p++;
    }
    if (!*base) base = "unnamed";
    while (*base && i < cap - 1) {
        char c = *base++;
        if (c == '<' || c == '>' || c == '"' || c == '|' || c == '?' || c == '*') c = '_';
        out[i++] = c;
    }
    out[i] = 0;
}

static void make_unique_path(char *out, const char *dir, const char *name)
{
    char      base[128], ext[32];
    char      *dot;
    int       n;
    int       idx = 0;

    xp_strncpy(base, name, sizeof(base) - 1);
    base[sizeof(base) - 1] = 0;
    ext[0] = 0;
    dot = xp_strrchr(base, '.');
    if (dot && dot != base) {
        xp_strncpy(ext, dot, sizeof(ext) - 1);
        *dot = 0;
    }

    for (;;) {
        xp_strcpy(out, dir);
        n = (int)xp_strlen(out);
        if (n > 0 && out[n - 1] != '\\') xp_strcat(out, "\\");
        xp_strcat(out, base);
        if (idx > 0) {
            char num[12];
            xp_strcat(out, " (");
            xp_itoa(idx, num);
            xp_strcat(out, num);
            xp_strcat(out, ")");
        }
        xp_strcat(out, ext);
        if (GetFileAttributesA(out) == 0xFFFFFFFF) break;
        idx++;
        if (idx > 999) break;
    }
}

/* =================================================== 请求处理 === */

static void handle_register(XCONN *c, const char *body, int blen, const char *fromip)
{
    JNODE *root = json_parse(body, blen);
    XPBUF  out;

    if (root) {
        const char *alias = json_str(root, "alias", "?");
        const char *fp = json_str(root, "fingerprint", "");
        const char *proto = json_str(root, "protocol", "http");
        const char *model = json_str(root, "deviceModel", "");
        const char *dtype = json_str(root, "deviceType", "");
        int port = json_int(root, "port", XP_PORT_DEFAULT);

        peer_seen(fromip, port, proto, alias, fp, model, dtype,
                  json_str(root, "version", XP_PROTO_VER));
        if (g_srv_hwnd) PostMessage(g_srv_hwnd, WM_XP_REFRESH, 0, 0);
        json_free(root);
    }

    xb_init(&out, 512);
    build_self_info(&out);
    http_resp(c, 200, "application/json", out.p, out.len);
    xb_free(&out);
}

static void handle_prepare(XCONN *c, const char *qs, const char *body, int blen,
                           const char *fromip, int v1)
{
    JNODE *root;
    XPBUF  out;
    int    nf = 0, i, accepted = 1;
    char   *names[XP_MAX_FILES];
    XP_U64 total = 0;
    const char *peerAlias = "?";
    const char *peerFp = "";
    char        peerAliasBuf[384];
    JNODE *files, *info;

    /* PIN 不对就别费劲解析正文了，直接按协议回 401 */
    if (!pin_ok(qs)) {
        xp_log(TR("拒绝 %s：PIN 不正确（401）"), fromip);
        http_resp(c, 401, NULL, NULL, 0);
        return;
    }

    root = json_parse(body, blen);
    if (!root) { http_resp(c, 400, NULL, NULL, 0); return; }

    info = json_get(root, "info");
    if (info) {
        char a8[384];
        xp_u2a(json_str(info, "alias", "?"), a8, sizeof(a8));
        xp_strncpy(peerAliasBuf, a8, sizeof(peerAliasBuf) - 1);
        peerAlias = peerAliasBuf;
    }
    if (info) peerFp = json_str(info, "fingerprint", "");
    if (info) {
        peer_seen(fromip, json_int(info, "port", XP_PORT_DEFAULT),
                  json_str(info, "protocol", "http"),
                  json_str(info, "alias", "?"),
                  json_str(info, "fingerprint", ""),
                  json_str(info, "deviceModel", ""),
                  json_str(info, "deviceType", ""),
                  json_str(info, "version", XP_PROTO_VER));
    }

    memset(&g_sess, 0, sizeof(g_sess));
    files = json_get(root, "files");
    if (files) {
        JNODE *f = json_child(files);
        while (f && nf < XP_MAX_FILES) {
            const char *id = json_key(f);
            JNODE *fn = json_get(f, "fileName");
            SESSFILE *sf = &g_sess.f[nf];
            char clean[128];

            if (fn) {
                char a8[512];
                xp_u2a(json_val(fn), a8, sizeof(a8));   /* 协议是 UTF-8，落盘要 GBK */
                sanitize_name(a8, clean, sizeof(clean));
                xp_strncpy(sf->name, clean, sizeof(sf->name) - 1);
                xp_strncpy(sf->id, id ? id : "f0", sizeof(sf->id) - 1);
                sf->size = (XP_U64)json_int(f, "size", 0);
                {
                    JNODE *sn = json_get(f, "size");
                    if (sn && sn->type == JNUM) sf->size = sn->num;
                }
                make_unique_path(sf->outpath, xp_save_dir(), sf->name);
                sf->xferidx = -1;
                sf->got = 0;
                sf->sha[0] = 0;
                {
                    const char *sh = json_str(f, "sha256", "");
                    if (sh[0]) xp_strncpy(sf->sha, sh, sizeof(sf->sha) - 1);
                }
                total += sf->size;
                names[nf] = sf->name;
                nf++;
            }
            f = json_next(f);
        }
    }

    if (nf == 0) {
        json_free(root);
        http_resp(c, 400, NULL, NULL, 0);
        return;
    }

    g_sess.nfiles = nf;
    xp_strncpy(g_sess.peer, peerAlias, sizeof(g_sess.peer) - 1);
    xp_strncpy(g_sess.peerip, fromip, sizeof(g_sess.peerip) - 1);

    if (!g_cfg.autoAccept && !is_trusted(peerFp)) {
        accepted = ui_ask_accept(peerAlias, names, nf, total);
    } else if (is_trusted(peerFp)) {
        xp_log(TR("信任设备 %s 自动接收 %d 个文件"), peerAlias, nf);
    } else {
        xp_log(TR("自动接收来自 %s 的 %d 个文件"), peerAlias, nf);
    }
    json_free(root);

    if (!accepted) {
        memset(&g_sess, 0, sizeof(g_sess));
        http_resp(c, 403, NULL, NULL, 0);
        return;
    }

    /* 生成会话与令牌 */
    {
        unsigned char rb[16];
        char hex[40];
        xp_random_bytes(rb, 16);
        xp_hex(hex, ((unsigned int)rb[0] << 8) | rb[1], 4);
        xp_strncpy(g_sess.sessionId, hex, sizeof(g_sess.sessionId) - 1);
        for (i = 2; i < 16; i++) {
            char t[8];
            xp_hex(t, rb[i], 2);
            xp_strcat(g_sess.sessionId, t);
            if (xp_strlen(g_sess.sessionId) > 36) break;
        }
    }
    for (i = 0; i < nf; i++) {
        unsigned char rb[8];
        xp_random_bytes(rb, 8);
        xp_hex(g_sess.f[i].token, ((unsigned int)rb[0] << 8) | rb[1], 4);
        {
            char t[8];
            int k;
            for (k = 2; k < 8; k++) {
                xp_hex(t, rb[k], 2);
                xp_strcat(g_sess.f[i].token, t);
            }
        }
        /* 在传输列表里登记一个接收条目 */
        g_sess.f[i].xferidx = xfer_add_file(g_sess.f[i].outpath, XF_RECV);
        xfer_lock();
        {
            XP_XFER *x = xfer_ref(g_sess.f[i].xferidx);
            if (x) {
                xp_strncpy(x->name, g_sess.f[i].name, sizeof(x->name) - 1);
                x->size = g_sess.f[i].size;
                x->state = XS_QUEUED;
                xp_strcpy(x->status, TR("等待中"));
            }
        }
        xfer_unlock();
    }
    g_sess.active = 1;
    xp_log(TR("已接受来自 %s 的 %d 个文件，会话 %s"), peerAlias, nf, g_sess.sessionId);
    if (g_srv_hwnd) PostMessage(g_srv_hwnd, WM_XP_XFER, 0, 0);

    xb_init(&out, 512);
    if (v1) {
        /* v1（/send-request）：响应体是扁平 map {fileId: token}，没有 sessionId */
        xb_addc(&out, '{');
        for (i = 0; i < nf; i++) {
            if (i) xb_addc(&out, ',');
            xb_js(&out, g_sess.f[i].id);
            xb_addc(&out, ':');
            xb_js(&out, g_sess.f[i].token);
        }
        xb_addc(&out, '}');
    } else {
        xb_addf(&out, "{\"sessionId\":\"%s\",\"files\":{", g_sess.sessionId);
        for (i = 0; i < nf; i++) {
            if (i) xb_addc(&out, ',');
            xb_js(&out, g_sess.f[i].id);
            xb_addc(&out, ':');
            xb_js(&out, g_sess.f[i].token);
        }
        xb_add(&out, "}}");
    }
    http_resp(c, 200, "application/json", out.p, out.len);
    xb_free(&out);
}

static void handle_upload(XCONN *c, const char *qs, int clen, int chunked, int v1)
{
    char sid[40], fid[64], tok[24];
    SESSFILE *sf = NULL;
    int i, written = 0;
    char *chunk;
    HANDLE fh;
    DWORD last_ui = 0;
    mbedtls_sha256_context shactx;
    XBODY body;
    int   hashing = 0;
    char  digest[68];

    qs_param(qs, "sessionId", sid, sizeof(sid));
    qs_param(qs, "fileId", fid, sizeof(fid));
    qs_param(qs, "token", tok, sizeof(tok));

    /* v1 的 /send 不带 sessionId（老客户端拿不到它），只认 fileId + token */
    if (!g_sess.active) {
        http_resp(c, 403, NULL, NULL, 0);
        return;
    }
    if (!v1 && xp_strcmp(sid, g_sess.sessionId) != 0) {
        http_resp(c, 403, NULL, NULL, 0);
        return;
    }
    for (i = 0; i < g_sess.nfiles; i++) {
        if (xp_strcmp(g_sess.f[i].id, fid) == 0) { sf = &g_sess.f[i]; break; }
    }
    if (!sf || !sf->token[0] || xp_strcmp(sf->token, tok) != 0) {
        http_resp(c, 403, NULL, NULL, 0);
        return;
    }
    /* 令牌一次性：官方收端拿到即作废，重放同一个 token 一律 403 */
    sf->token[0] = 0;

    /* 保存目录可能在运行期间被删掉、或者 ini 里写的是多级路径：开文件前先补齐 */
    xp_ensure_dir(xp_save_dir());
    fh = CreateFileA(sf->outpath, GENERIC_WRITE, 0, NULL,
                     CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (fh == INVALID_HANDLE_VALUE) {
        xfer_lock();
        {
            XP_XFER *x = xfer_ref(sf->xferidx);
            if (x) { x->state = XS_FAIL; xp_strcpy(x->status, TR("无法创建文件")); }
        }
        xfer_unlock();
        http_resp(c, 500, NULL, NULL, 0);
        return;
    }

    /* 对端给了 sha256 就边收边算，收完比对（协议要求不一致回 422） */
    digest[0] = 0;
    if (sf->sha[0]) {
        mbedtls_sha256_init(&shactx);
        if (mbedtls_sha256_starts(&shactx, 0) == 0) hashing = 1;
    }

    xfer_lock();
    {
        XP_XFER *x = xfer_ref(sf->xferidx);
        if (x) { x->state = XS_ACTIVE; xp_strcpy(x->status, TR("接收中")); }
    }
    xfer_unlock();
    if (g_srv_hwnd) PostMessage(g_srv_hwnd, WM_XP_XFER, 0, 0);

    chunk = (char *)xp_alloc(RX_CHUNK);
    if (!chunk) { CloseHandle(fh); http_resp(c, 500, NULL, NULL, 0); return; }

    xbody_init(&body, c, clen, chunked);
    for (;;) {
        int got = xbody_read(&body, chunk, RX_CHUNK);
        if (got <= 0) break;
        {
            DWORD w = 0;
            if (!WriteFile(fh, chunk, (DWORD)got, &w, NULL) || (int)w != got) break;
        }
        if (hashing) mbedtls_sha256_update(&shactx, (const unsigned char *)chunk, (size_t)got);
        written += got;
        sf->got += got;

        if (GetTickCount() - last_ui > 120) {
            last_ui = GetTickCount();
            xfer_lock();
            {
                XP_XFER *x = xfer_ref(sf->xferidx);
                if (x) x->done = sf->got;
            }
            xfer_unlock();
            if (g_srv_hwnd) PostMessage(g_srv_hwnd, WM_XP_XFER, 0, 0);
        }
    }
    xp_free(chunk);

    if (hashing) {
        unsigned char raw[32];
        int k, n = 0;
        if (mbedtls_sha256_finish(&shactx, raw) == 0) {
            static const char hx[] = "0123456789ABCDEF";
            for (k = 0; k < 32; k++) {
                digest[n++] = hx[(raw[k] >> 4) & 0xF];
                digest[n++] = hx[raw[k] & 0xF];
            }
            digest[n] = 0;
        }
        mbedtls_sha256_free(&shactx);
    }

    CloseHandle(fh);

    /* chunked 上传没有 Content-Length，用 prepare-upload 里声明的 size 判断完整性 */
    {
    long expect = (clen > 0) ? (long)clen : (long)(sf->size ? sf->size : (XP_U64)written);

    /* 校验：对端提供了 sha256 但现在算出来的不一样 → 422，并删掉半成品 */
    if (written >= expect && digest[0] && xp_stricmp(digest, sf->sha) != 0) {
        xp_log(TR("校验失败: %s（sha256 不一致，已删除）"), sf->name);
        DeleteFileA(sf->outpath);
        xfer_lock();
        {
            XP_XFER *x = xfer_ref(sf->xferidx);
            if (x) { x->state = XS_FAIL; xp_strcpy(x->status, TR("校验失败")); }
        }
        xfer_unlock();
        hist_add(TR("收"), g_sess.peer, sf->name, (XP_U64)written, TR("校验失败"));
        if (g_srv_hwnd) PostMessage(g_srv_hwnd, WM_XP_XFER, 0, 0);
        http_resp(c, 422, NULL, NULL, 0);
        return;
    }

    {
        int ok = (written >= expect);
        xfer_lock();
        {
            XP_XFER *x = xfer_ref(sf->xferidx);
            if (x) {
                x->done = sf->got;
                x->state = ok ? XS_DONE : XS_FAIL;
                xp_strcpy(x->status, ok ? TR("已完成") : TR("接收中断"));
            }
        }
        xfer_unlock();
        if (g_srv_hwnd) PostMessage(g_srv_hwnd, WM_XP_XFER, 0, 0);
        if (ok) {
            xp_log(TR("接收完成: %s (%d 字节)"), sf->name, written);
            hist_add(TR("收"), g_sess.peer, sf->name, (XP_U64)written, TR("成功"));
            if (g_cfg.sound) MessageBeep(0xFFFFFFFFu);
        } else {
            xp_log(TR("接收失败: %s"), sf->name);
            hist_add(TR("收"), g_sess.peer, sf->name, (XP_U64)written, TR("失败"));
        }
        http_resp(c, ok ? 200 : 500, NULL, NULL, 0);
    }
    }
}

/* POST /show：对端要“把界面叫到前面”（v1/v2 都有这个端点，body 带 token） */
static void handle_show(XCONN *c)
{
    if (g_srv_hwnd) PostMessage(g_srv_hwnd, WM_XP_SHOW, 0, 0);
    xp_log(TR("对端请求显示窗口"));
    http_resp(c, 200, NULL, NULL, 0);
}

static void handle_cancel(const char *qs, const char *fromip, int v1)
{
    char sid[40];
    qs_param(qs, "sessionId", sid, sizeof(sid));
    /* v1 的 /cancel 只有来源 IP 可依据；v2 必须 sessionId 对得上 */
    if (g_sess.active
        && ((v1 && (!sid[0] || xp_strcmp(sid, g_sess.sessionId) == 0)
             && (!g_sess.peerip[0] || !fromip || !fromip[0]
                 || xp_strcmp(g_sess.peerip, fromip) == 0))
            || (!v1 && xp_strcmp(sid, g_sess.sessionId) == 0))) {
        int i;
        for (i = 0; i < g_sess.nfiles; i++) {
            xfer_lock();
            {
                XP_XFER *x = xfer_ref(g_sess.f[i].xferidx);
                if (x && x->state == XS_QUEUED) {
                    x->state = XS_CANCEL;
                    xp_strcpy(x->status, TR("已取消"));
                }
            }
            xfer_unlock();
        }
        g_sess.active = 0;
    }
    if (g_srv_hwnd) PostMessage(g_srv_hwnd, WM_XP_XFER, 0, 0);
}

static void handle_info(XCONN *c, const char *qs, int v1)
{
    XPBUF out;
    char  fp[80];

    /* 协议规定：对端用 ?fingerprint= 查询且等于自己时回 412，避免“发现自己” */
    qs_param(qs, "fingerprint", fp, sizeof(fp));
    if (fp[0] && g_cfg.fingerprint[0] && xp_stricmp(fp, g_cfg.fingerprint) == 0) {
        http_resp(c, 412, NULL, NULL, 0);
        return;
    }

    xb_init(&out, 512);
    if (v1) build_self_info_v1(&out);
    else    build_self_info(&out);
    http_resp(c, 200, "application/json", out.p, out.len);
    xb_free(&out);
}

/* HTML 转义：文件名是对端给的，直接拼进页面会被注入 */
static void xb_html(XPBUF *b, const char *s)
{
    while (s && *s) {
        char c = *s++;
        if (c == '&') xb_add(b, "&amp;");
        else if (c == '<') xb_add(b, "&lt;");
        else if (c == '>') xb_add(b, "&gt;");
        else if (c == '\"') xb_add(b, "&quot;");
        else xb_addc(b, c);
    }
}

/* 浏览器地址栏里的 ASCII 化文件名（下载时用；中文名让浏览器按 URL 末段猜） */
static void ascii_name(const char *in, char *out, int cap)
{
    int n = 0;
    while (*in && n < cap - 1) {
        unsigned char c = (unsigned char)*in++;
        if (c < 32 || c > 126 || c == '\"' || c == '\\' || c == '/' || c == '?') c = '_';
        out[n++] = (char)c;
    }
    out[n] = 0;
    if (!out[0]) { xp_strcpy(out, "download"); }
}

static void handle_root(XCONN *c, const char *qs)
{
    XPBUF p;
    char  ips[256];
    char  got[16];
    int   i, pinbad = 0;

    /* 设了 PIN 而浏览器没带对 → 先给一个输入框 */
    if (g_cfg.pin[0]) {
        qs_param(qs, "pin", got, sizeof(got));
        if (xp_strcmp(got, g_cfg.pin) != 0) pinbad = 1;
    }

    xb_init(&p, 3072);
    xb_add(&p, "<!DOCTYPE html><html><head><meta http-equiv=\"Content-Type\" "
               "content=\"text/html; charset=utf-8\"><title>XPSend " XP_VERSION_STRING
               "</title></head><body bgcolor=\"#ffffff\">"
               "<font face=\"Tahoma,Arial\" size=2>");
    xb_addf(&p, "<h2>XPSend " XP_VERSION_STRING "</h2>");
    xb_add(&p, "<p>Device: ");
    xb_html(&p, g_cfg.alias);
    xb_addf(&p, "<br>Port: %d<br>Address: %s</p>", g_cfg.port,
            net_local_ip_list(ips, sizeof(ips)));

    if (pinbad) {
        xb_add(&p, "<form method=\"get\"><p>PIN: <input name=\"pin\" size=\"8\">"
                   "<input type=\"submit\" value=\"OK\"></p></form>");
    } else if (g_share_n > 0) {
        xb_addf(&p, "<p>Shared files (%d):</p><ul>", g_share_n);
        for (i = 0; i < g_share_n; i++) {
            char szs[32];
            if (!g_share[i].used) continue;
            xp_size_str(g_share[i].size, szs);
            xb_add(&p, "<li><a href=\"/api/localsend/v2/download?sessionId=");
            xb_add(&p, g_share_sid);
            xb_add(&p, "&amp;fileId=");
            xb_add(&p, g_share[i].id);
            if (g_cfg.pin[0]) {
                xb_add(&p, "&amp;pin=");
                xb_add(&p, g_cfg.pin);
            }
            xb_add(&p, "\">");
            xb_html(&p, g_share[i].name);
            xb_addf(&p, "</a> (%s)</li>", szs);
        }
        xb_add(&p, "</ul>");
    } else {
        xb_add(&p, "<p>LocalSend v2 endpoint is running. "
                   "No files are being shared right now.</p>");
    }
    xb_add(&p, "</font></body></html>");
    http_resp(c, 200, "text/html; charset=utf-8", p.p, p.len);
    xb_free(&p);
}

/* 官方客户端（download:true）会先要清单：POST prepare-download */
static void handle_prepare_download(XCONN *c, const char *qs)
{
    XPBUF out;
    char  sid[40];
    int   i;

    if (!pin_ok(qs)) {
        xp_log(TR("拒绝下载清单：PIN 不正确（401）"));
        http_resp(c, 401, NULL, NULL, 0);
        return;
    }
    if (g_share_n == 0) { http_resp(c, 403, NULL, NULL, 0); return; }

    /* 浏览器刷新时允许带上原 sessionId */
    qs_param(qs, "sessionId", sid, sizeof(sid));
    if (xp_strcmp(sid, g_share_sid) != 0) {
        xp_strncpy(sid, g_share_sid, sizeof(sid) - 1);
    }

    xb_init(&out, 1024);
    xb_add(&out, "{\"info\":{");
    peer_build_info(&out);
    xb_add(&out, "},\"sessionId\":");
    xb_js(&out, g_share_sid);
    xb_add(&out, ",\"files\":{");
    for (i = 0; i < g_share_n; i++) {
        char num[32];
        if (!g_share[i].used) continue;
        if (i) xb_addc(&out, ',');
        xb_js(&out, g_share[i].id);
        xb_add(&out, ":{\"id\":");
        xb_js(&out, g_share[i].id);
        xb_add(&out, ",\"fileName\":");
        {
            char a8[384];
            xp_a2u(g_share[i].name, a8, sizeof(a8));
            xb_js(&out, a8);
        }
        xb_add(&out, ",\"size\":");
        xp_u64toa(g_share[i].size, num);
        xb_add(&out, num);
        xb_add(&out, ",\"fileType\":");
        xb_js(&out, g_share[i].type);
        xb_add(&out, "}");
    }
    xb_add(&out, "}}");
    http_resp(c, 200, "application/json", out.p, out.len);
    xb_free(&out);
}

/* 真正把文件流出去：GET download?sessionId=&fileId= */
static void handle_download(XCONN *c, const char *qs)
{
    char  sid[40], fid[64];
    char  path[XP_MAX_PATH], asciiname[200];
    XP_U64 size = 0;
    HANDLE fh;
    char  hdr[512];
    char *chunk;
    int   ok = 1;

    if (!pin_ok(qs)) { http_resp(c, 401, NULL, NULL, 0); return; }

    qs_param(qs, "sessionId", sid, sizeof(sid));
    qs_param(qs, "fileId", fid, sizeof(fid));
    if (g_share_n == 0) { http_resp(c, 403, NULL, NULL, 0); return; }
    if (sid[0] && xp_strcmp(sid, g_share_sid) != 0) {
        http_resp(c, 403, NULL, NULL, 0);
        return;
    }
    if (!share_lookup(fid, path, sizeof(path), &size)) {
        http_resp(c, 404, NULL, NULL, 0);
        return;
    }

    fh = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                     NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (fh == INVALID_HANDLE_VALUE) { http_resp(c, 404, NULL, NULL, 0); return; }

    {
        SHAREFILE *s = share_by_index_id(fid, NULL);
        ascii_name(s ? s->name : "download", asciiname, sizeof(asciiname));
    }
    /* 64 位长度单独转字符串，xp_snprintf 的 %d 只到 32 位 */
    {
        char num[32];
        xp_u64toa(size, num);
        xp_snprintf(hdr, sizeof(hdr),
            "HTTP/1.1 200 OK\r\n"
            "Server: XPSend/" XP_VERSION_STRING "\r\n"
            "Content-Type: application/octet-stream\r\n"
            "Content-Disposition: attachment; filename=\"%s\"\r\n"
            "Content-Length: %s\r\n"
            "Connection: close\r\n\r\n",
            asciiname, num);
    }
    if (xio_send(&c->io, hdr, (int)xp_strlen(hdr)) <= 0) { CloseHandle(fh); return; }

    chunk = (char *)xp_alloc(RX_CHUNK);
    if (!chunk) { CloseHandle(fh); return; }
    for (;;) {
        DWORD rd = 0;
        if (!ReadFile(fh, chunk, RX_CHUNK, &rd, NULL) || rd == 0) break;
        if (xio_send(&c->io, chunk, (int)rd) <= 0) { ok = 0; break; }
    }
    xp_free(chunk);
    CloseHandle(fh);
    xp_log(TR("下载 %s %s (%s)"), ok ? TR("完成") : TR("中断"), asciiname, g_share_sid);
}

static void handle_client(XCONN *c, const char *fromip)
{
    int   is_tls = 0;
    char  line[1024];
    char  method[16], path[512], query[256], route[64];
    int   v1 = 0;
    int   clen = 0;
    int   chunked = 0, expect100 = 0;
    char  hname[128], hval[512];

    c->len = c->pos = 0;

    /* 同端口双协议：首字节 0x16 是 TLS ClientHello，其余按明文 HTTP 处理。
     * 这样老版本 XPSend 或配置成 http 的对端仍能直连，不用换端口。 */
    if (g_cfg.tls && tls_ready() && tls_peek_is_tls(c->io.s)) {
        if (tls_srv_attach(&c->io)) {
            is_tls = 1;
        } else {
            xp_log(TR("TLS 握手失败，断开 %s"), fromip);
            return;
        }
    }

    if (xc_readline(c, line, sizeof(line)) <= 0) return;
    {
        char *sp1 = xp_strchr(line, ' ');
        char *sp2;
        if (!sp1) return;
        *sp1 = 0;
        xp_strncpy(method, line, sizeof(method) - 1);
        sp2 = xp_strchr(sp1 + 1, ' ');
        if (!sp2) return;
        *sp2 = 0;
        xp_strncpy(path, sp1 + 1, sizeof(path) - 1);
    }
    query[0] = 0;
    {
        char *q = xp_strchr(path, '?');
        if (q) {
            *q = 0;
            xp_strncpy(query, q + 1, sizeof(query) - 1);
        }
    }

    /* 头部 */
    for (;;) {
        int n = xc_readline(c, line, sizeof(line));
        char *colon;
        if (n <= 0) break;
        colon = xp_strchr(line, ':');
        if (!colon) continue;
        *colon = 0;
        xp_strncpy(hname, line, sizeof(hname) - 1);
        xp_strncpy(hval, colon + 1, sizeof(hval) - 1);
        xp_trim(hval);
        if (xp_stricmp(hname, "Content-Length") == 0) clen = xp_atoi(hval);
        else if (xp_stricmp(hname, "Transfer-Encoding") == 0) {
            char low[64];
            int k;
            for (k = 0; hval[k] && k < 63; k++)
                low[k] = (hval[k] >= 'A' && hval[k] <= 'Z') ? (char)(hval[k] + 32) : hval[k];
            low[k] = 0;
            if (xp_strstr(low, "chunked")) chunked = 1;
        }
        else if (xp_stricmp(hname, "Expect") == 0) {
            char low[64];
            int k;
            for (k = 0; hval[k] && k < 63; k++)
                low[k] = (hval[k] >= 'A' && hval[k] <= 'Z') ? (char)(hval[k] + 32) : hval[k];
            low[k] = 0;
            if (xp_strstr(low, "100-continue")) expect100 = 1;
        }
    }

    if (expect100 && (clen > 0 || chunked)) http_continue(c);

    xp_log("HTTP%s %s %s <- %s", is_tls ? "S" : "", method, path, fromip);

    if (!split_route(path, route, sizeof(route), &v1)) {
        http_resp(c, 404, NULL, NULL, 0);
        return;
    }

    if (xp_strcmp(method, "GET") == 0) {
        if (xp_strcmp(route, "info") == 0) handle_info(c, query, v1);
        else if (!v1 && xp_strcmp(route, "download") == 0) handle_download(c, query);
        else if (!route[0]) handle_root(c, query);
        else http_resp(c, 404, NULL, NULL, 0);
        return;
    }

    if (xp_strcmp(method, "POST") != 0) { http_resp(c, 404, NULL, NULL, 0); return; }

    if (!v1 && xp_strcmp(route, "prepare-download") == 0) {
        handle_prepare_download(c, query);
        return;
    }

    if (xp_strcmp(route, "register") == 0) {
        char *body = NULL;
        int   blen = xbody_read_all(c, clen, chunked, &body, 256 * 1024);
        if (blen < 0) { http_resp(c, 400, NULL, NULL, 0); return; }
        handle_register(c, body, blen, fromip);
        xp_free(body);
        return;
    }

    if (xp_strcmp(route, "prepare-upload") == 0 || (v1 && xp_strcmp(route, "send-request") == 0)) {
        char *body = NULL;
        /* 官方客户端会把预览图塞进 files[].preview，8 MB 足够 */
        int   blen = xbody_read_all(c, clen, chunked, &body, 8 * 1024 * 1024);
        if (blen < 0) { http_resp(c, 400, NULL, NULL, 0); return; }
        handle_prepare(c, query, body, blen, fromip, v1);
        xp_free(body);
        return;
    }

    if (xp_strcmp(route, "upload") == 0 || (v1 && xp_strcmp(route, "send") == 0)) {
        handle_upload(c, query, clen, chunked, v1);
        return;
    }

    if (xp_strcmp(route, "show") == 0) {
        handle_show(c);
        return;
    }

    if (xp_strcmp(route, "cancel") == 0) {
        handle_cancel(query, fromip, v1);
        http_resp(c, 200, NULL, NULL, 0);
        return;
    }

    http_resp(c, 404, NULL, NULL, 0);
}

/* ==================================================== 监听线程 === */

static DWORD WINAPI srv_thread(LPVOID param)
{
    (void)param;
    while (g_srv_run) {
        fd_set rd;
        struct timeval tv;
        int rc;

        FD_ZERO(&rd);
        FD_SET(g_lsn, &rd);
        tv.tv_sec = 0;
        tv.tv_usec = 300000;
        rc = select(0, &rd, NULL, NULL, &tv);
        if (!g_srv_run) break;
        if (rc > 0 && g_lsn != INVALID_SOCKET) {
            struct sockaddr_in from;
            int flen = sizeof(from);
            SOCKET cl = accept(g_lsn, (struct sockaddr *)&from, &flen);
            if (cl != INVALID_SOCKET) {
                char   ip[32];
                XCONN *c = (XCONN *)xp_alloc(sizeof(XCONN));
                xp_strncpy(ip, inet_ntoa(from.sin_addr), sizeof(ip) - 1);
                if (c) {
                    memset(c, 0, sizeof(*c));
                    c->io.s = cl;
                    c->io.tls = NULL;
                    handle_client(c, ip);
                    xio_close(&c->io);
                    xp_free(c);
                } else {
                    closesocket(cl);
                }
            }
        }
    }
    return 0;
}

int http_srv_start(HWND hwnd)
{
    struct sockaddr_in addr;
    BOOL yes = TRUE;
    DWORD tid;

    g_srv_hwnd = hwnd;
    g_lsn = socket(AF_INET, SOCK_STREAM, 0);
    if (g_lsn == INVALID_SOCKET) return 0;

    setsockopt(g_lsn, SOL_SOCKET, SO_REUSEADDR, (const char *)&yes, sizeof(yes));

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)g_cfg.port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(g_lsn, (struct sockaddr *)&addr, sizeof(addr)) == SOCKET_ERROR) {
        closesocket(g_lsn);
        g_lsn = INVALID_SOCKET;
        return 0;
    }
    if (listen(g_lsn, 4) == SOCKET_ERROR) {
        closesocket(g_lsn);
        g_lsn = INVALID_SOCKET;
        return 0;
    }

    g_srv_run = 1;
    g_srv_th = CreateThread(NULL, 0, srv_thread, NULL, 0, &tid);
    if (!g_srv_th) { g_srv_run = 0; return 0; }
    return 1;
}

void http_srv_stop(void)
{
    if (g_srv_run) {
        g_srv_run = 0;
        if (g_lsn != INVALID_SOCKET) {
            closesocket(g_lsn);
            g_lsn = INVALID_SOCKET;
        }
        if (g_srv_th) {
            WaitForSingleObject(g_srv_th, 3000);
            CloseHandle(g_srv_th);
            g_srv_th = NULL;
        }
    }
}

/* ==================================================== 主动探测设备 === */

typedef struct {
    char ip[32];
    int  port;
} PROBEARG;

static int probe_absorb(const char *resp, const char *ip, int port)
{
    JNODE *root = json_parse(resp, (int)xp_strlen(resp));
    int ok = 0;
    if (root) {
        const char *fp = json_str(root, "fingerprint", "");
        if (fp && fp[0] && xp_stricmp(fp, g_cfg.fingerprint) != 0) {
            peer_seen(ip, json_int(root, "port", port),
                      json_str(root, "protocol", "http"),
                      json_str(root, "alias", "?"),
                      fp,
                      json_str(root, "deviceModel", ""),
                      json_str(root, "deviceType", ""),
                      json_str(root, "version", XP_PROTO_VER));
            ok = 1;
        }
        json_free(root);
    }
    return ok;
}

static DWORD WINAPI probe_thread(LPVOID param)
{
    PROBEARG *a = (PROBEARG *)param;
    XP_CONN   c;
    XPBUF     body;
    char      resp[2048];
    int       code = 0, ok = 0;

    if (http_conn_open(&c, a->ip, a->port, -1)) {
        xb_init(&body, 512);
        build_self_info(&body);
        if (http_call(&c, "POST", "/api/localsend/v2/register", "application/json",
                      body.p, body.len, resp, sizeof(resp), &code) && code == 200) {
            ok = probe_absorb(resp, a->ip, a->port);
        }
        xb_free(&body);
        http_conn_close(&c);
    }

    if (!ok && http_conn_open(&c, a->ip, a->port, 0)) {
        if (http_call(&c, "GET", "/api/localsend/v2/info", NULL, NULL, 0,
                      resp, sizeof(resp), &code) && code == 200) {
            ok = probe_absorb(resp, a->ip, a->port);
        }
        http_conn_close(&c);
    }

    if (ok) {
        xp_log(TR("已连接 %s:%d"), a->ip, a->port);
        if (g_hwnd) PostMessage(g_hwnd, WM_XP_REFRESH, 0, 0);
    } else {
        xp_log(TR("无法连接到 %s:%d（对方未运行或非 LocalSend 服务）"), a->ip, a->port);
    }
    xp_free(a);
    return 0;
}

void peer_probe(const char *ip, int port)
{
    PROBEARG *a;
    DWORD tid;

    if (!ip || !ip[0]) return;
    a = (PROBEARG *)xp_alloc(sizeof(PROBEARG));
    if (!a) return;
    memset(a, 0, sizeof(*a));
    xp_strncpy(a->ip, ip, sizeof(a->ip) - 1);
    a->port = port > 0 ? port : XP_PORT_DEFAULT;
    CreateThread(NULL, 0, probe_thread, a, 0, &tid);
}
