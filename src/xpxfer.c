/* ============================================================================
 *  XPSend - xpxfer.c
 *  传输队列与发送流程（LocalSend v2 与 v1 双协议发送客户端）。
 *  v1 是 LocalSend <=1.10 的老端点（/v1/send-request、/v1/send），
 *  差别：snapshot 响应是扁平 {fileId: token}、没有 sessionId、fileType 用老枚举名。
 * ==========================================================================*/
#include "xpsend.h"
#include "xplang.h"

static XP_XFER          g_xfers[XP_MAX_XFER];
static CRITICAL_SECTION g_xcs;
static int              g_xcs_init = 0;
static volatile int     g_cancel = 0;
static volatile int     g_busy = 0;
static HANDLE           g_send_th = NULL;

char g_cli_pin[16];         /* --pin 参数：CLI 直接给，UI 由弹窗填 */

static void ensure_cs(void)
{
    if (!g_xcs_init) { InitializeCriticalSection(&g_xcs); g_xcs_init = 1; }
}

void xfer_lock(void)   { ensure_cs(); EnterCriticalSection(&g_xcs); }
void xfer_unlock(void) { LeaveCriticalSection(&g_xcs); }

XP_XFER *xfer_ref(int i)
{
    if (i < 0 || i >= XP_MAX_XFER) return NULL;
    return &g_xfers[i];
}

int xfer_count(void)
{
    int i, n = 0;
    for (i = 0; i < XP_MAX_XFER; i++) if (g_xfers[i].used) n++;
    return n;
}

void xfer_clear(void)
{
    int i;
    xfer_lock();
    for (i = 0; i < XP_MAX_XFER; i++) {
        if (g_xfers[i].used && g_xfers[i].state != XS_ACTIVE) {
            memset(&g_xfers[i], 0, sizeof(XP_XFER));
        }
    }
    xfer_unlock();
}

static void base_name(const char *path, char *out, int cap)
{
    const char *base = path;
    const char *p = path;
    int i = 0;
    while (*p) { if (*p == '\\' || *p == '/') base = p + 1; p++; }
    while (*base && i < cap - 1) out[i++] = *base++;
    out[i] = 0;
}

static XP_U64 file_size_win32(const char *path)
{
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    XP_U64 sz = 0;
    if (h == INVALID_HANDLE_VALUE) return 0;
    sz = (XP_U64)GetFileSize(h, NULL);
    CloseHandle(h);
    return sz;
}

int xfer_add_file(const char *path, int dir)
{
    int i, slot = -1;
    XP_XFER *x;

    ensure_cs();
    xfer_lock();
    for (i = 0; i < XP_MAX_XFER; i++) {
        if (!g_xfers[i].used) { slot = i; break; }
    }
    if (slot < 0) { xfer_unlock(); return -1; }

    x = &g_xfers[slot];
    memset(x, 0, sizeof(*x));
    x->used = 1;
    x->dir = dir;
    x->state = XS_QUEUED;
    x->id = slot;
    xp_strncpy(x->path, path, sizeof(x->path) - 1);
    base_name(path, x->name, sizeof(x->name));
    if (dir == XF_SEND) x->size = file_size_win32(path);
    xp_strcpy(x->status, dir == XF_SEND ? TR("待发送") : TR("等待中"));
    xfer_unlock();
    return slot;
}

int xfer_add_dir(const char *path)
{
    WIN32_FIND_DATAA fd;
    HANDLE h;
    char pat[XP_MAX_PATH];
    char sub[XP_MAX_PATH];
    int added = 0;

    xp_strcpy(pat, path);
    {
        int n = (int)xp_strlen(pat);
        if (n > 0 && pat[n - 1] != '\\') xp_strcat(pat, "\\");
    }
    xp_strcat(pat, "*.*");

    h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;

    do {
        if (xp_strcmp(fd.cFileName, ".") == 0 || xp_strcmp(fd.cFileName, "..") == 0)
            continue;
        xp_strcpy(sub, path);
        {
            int n = (int)xp_strlen(sub);
            if (n > 0 && sub[n - 1] != '\\') xp_strcat(sub, "\\");
        }
        xp_strcat(sub, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            added += xfer_add_dir(sub);
        } else {
            if (xfer_add_file(sub, XF_SEND) >= 0) added++;
        }
    } while (FindNextFileA(h, &fd));

    FindClose(h);
    return added;
}

/* ------------------------------------------------------------ 发送 ----- */

/* 对端声明的协议决定用不用 TLS：https 必须 TLS，http 直接明文 */
static int use_tls(const char *proto)
{
    if (proto && xp_stricmp(proto, "https") == 0) return 1;
    return 0;
}

typedef struct {
    char  ip[32];
    int   port;
    char  proto[8];
    char  ver[8];               /* 对端报的协议版本，"1.x" 表示只能走 v1 */
} SENDARG;

/* MIME -> v1 老枚举名（老客户端只认 image/video/pdf/text/apk/other） */

/* 生成官方客户端同款 UUID v4 字符串（36 字符，8-4-4-4-12）。
 * 官方收端把 fileId 当 map key 用，虽然任意字符串都能对上，
 * 但部分第三方实现会按 UUID 校验，统一成 UUID 最稳。 */
static void make_uuid(char *out, int cap)
{
    unsigned char rb[16];
    static const char hx[] = "0123456789abcdef";
    int i, k = 0;

    if (cap < 37) { if (cap > 0) out[0] = 0; return; }
    xp_random_bytes(rb, 16);
    rb[6] = (unsigned char)((rb[6] & 0x0F) | 0x40);   /* version 4 */
    rb[8] = (unsigned char)((rb[8] & 0x3F) | 0x80);   /* variant 10 */
    for (i = 0; i < 16; i++) {
        if (i == 4 || i == 6 || i == 8 || i == 10) out[k++] = '-';
        out[k++] = hx[(rb[i] >> 4) & 0xF];
        out[k++] = hx[rb[i] & 0xF];
    }
    out[k] = 0;
}

static const char *legacy_type(const char *mime)
{
    if (!mime) return "other";
    if (xp_strncmp(mime, "image/", 6) == 0) return "image";
    if (xp_strncmp(mime, "video/", 6) == 0) return "video";
    if (xp_strncmp(mime, "text/", 5) == 0) return "text";
    if (xp_strcmp(mime, "application/pdf") == 0) return "pdf";
    if (xp_strcmp(mime, "application/vnd.android.package-archive") == 0) return "apk";
    return "other";
}

static int ver_is_v1(const char *ver)
{
    return ver && ver[0] == '1' && (ver[1] == '.' || ver[1] == 0);
}

static void set_state(int idx, int state, const char *status)
{
    xfer_lock();
    {
        XP_XFER *x = xfer_ref(idx);
        if (x) {
            x->state = state;
            if (status) xp_strncpy(x->status, status, sizeof(x->status) - 1);
        }
    }
    xfer_unlock();
    if (g_hwnd) PostMessage(g_hwnd, WM_XP_XFER, 0, 0);
}

static DWORD WINAPI send_thread(LPVOID param)
{
    SENDARG *arg = (SENDARG *)param;
    XP_CONN  conn;
    int      idx[XP_MAX_FILES];
    int      n = 0, i, code = 0;
    char     resp[2048];
    XPBUF    body, qs;
    char     sessionId[64];
    char     tokens[XP_MAX_FILES][40];
    char     ids[XP_MAX_FILES][40];
    int      ok;
    int      legacy = ver_is_v1(arg->ver);

    /* 收集队列中待发送的条目 */
    xfer_lock();
    for (i = 0; i < XP_MAX_XFER && n < XP_MAX_FILES; i++) {
        if (g_xfers[i].used && g_xfers[i].dir == XF_SEND && g_xfers[i].state == XS_QUEUED) {
            idx[n] = i;
            tokens[n][0] = 0;
            n++;
        }
    }
    xfer_unlock();

    if (n == 0) {
        g_busy = 0;
        xp_free(arg);
        return 0;
    }

    xp_log(TR("开始向 %s:%d 发送 %d 个文件（%s）"), arg->ip, arg->port, n,
           legacy ? TR("v1 老协议") : TR("v2 协议"));

    /* 构造 prepare-upload 请求。
     * 顺带把每个文件的 SHA-256 算出来塞进 sha256 字段：协议里它是可选的，
     * 但填上之后对端能在落盘后校验，传坏了会回 422 而不是留下半个坏文件。 */
    for (i = 0; i < n; i++) make_uuid(ids[i], sizeof(ids[i]));
    xb_init(&body, 1024);
    xb_add(&body, "{\"info\":{");
    peer_build_info(&body);
    xb_add(&body, "},\"files\":{");
    for (i = 0; i < n; i++) {
        char num[32];
        char path[XP_MAX_PATH];
        char sha[68];
        XP_U64 sz = 0;
        xfer_lock();
        {
            XP_XFER *x = xfer_ref(idx[i]);
            if (x) { sz = x->size; xp_strncpy(path, x->path, sizeof(path) - 1); }
            else path[0] = 0;
        }
        xfer_unlock();
        if (i) xb_addc(&body, ',');
        xb_addf(&body, "\"%s\":{\"id\":\"%s\",", ids[i], ids[i]);
        xb_add(&body, "\"fileName\":");
        xfer_lock();
        {
            XP_XFER *x = xfer_ref(idx[i]);
            char a8[384];
            xp_a2u(x ? x->name : "file", a8, sizeof(a8));   /* 协议要求 UTF-8 */
            xb_js(&body, a8);
        }
        xfer_unlock();
        xb_add(&body, ",\"size\":");
        xp_u64toa(sz, num);
        xb_add(&body, num);
        xb_add(&body, ",\"fileType\":");
        /* v1 只认老枚举名；v2 是 MIME。老协议也没有 sha256 字段 */
        xb_js(&body, legacy ? legacy_type(mime_type(path)) : mime_type(path));
        if (!legacy && path[0] && sha256_file(path, sha, sizeof(sha))) {
            xb_add(&body, ",\"sha256\":");
            xb_js(&body, sha);
        }
        xb_add(&body, "}");
    }
    xb_add(&body, "}}");

    /* prepare-upload：对端可能要求 PIN（401），这时问一次再重试 */
    {
        int  attempt;
        char pincode[16];

        xp_strncpy(pincode, g_cli_pin, sizeof(pincode) - 1);
        for (attempt = 0; ; attempt++) {
            char ppath[96];

            if (pincode[0]) {
                xp_sprintf(ppath, sizeof(ppath), "%s?pin=%s",
                           legacy ? "/api/localsend/v1/send-request" : "/api/localsend/v2/prepare-upload",
                           pincode);
            } else {
                xp_strcpy(ppath, legacy ? "/api/localsend/v1/send-request"
                                       : "/api/localsend/v2/prepare-upload");
            }
            if (!http_conn_open(&conn, arg->ip, arg->port, use_tls(arg->proto))) {
                xb_free(&body);
                for (i = 0; i < n; i++) set_state(idx[i], XS_FAIL, TR("无法连接"));
                xp_log(TR("连接 %s 失败"), arg->ip);
                g_busy = 0;
                xp_free(arg);
                return 0;
            }
            ok = http_call(&conn, "POST", ppath, "application/json", body.p, body.len,
                           resp, sizeof(resp), &code);
            http_conn_close(&conn);

            /* 对端其实是 v1 服务（或版本报错了）：prapare 端点 404 就退回老协议重试一次 */
            if (ok && code == 404 && !legacy && attempt == 0) {
                legacy = 1;
                xp_log(TR("对端不支持 v2 端点，改用 v1 老协议重试"));
                continue;
            }
            if (ok && code == 401 && attempt == 0) {
                char in[16];
                xp_log(TR("对端要求 PIN 配对（401）"));
                if (g_hwnd && ui_ask_pin(in, sizeof(in))) {
                    xp_strncpy(pincode, in, sizeof(pincode) - 1);
                    continue;
                }
                break;
            }
            break;
        }
    }
    xb_free(&body);

    if (!ok || (code != 200 && code != 204)) {
        if (code == 401) {
            for (i = 0; i < n; i++) set_state(idx[i], XS_FAIL, TR("PIN 错误/未提供"));
            xp_log(TR("PIN 不正确，传输取消"));
        } else if (code == 403) {
            for (i = 0; i < n; i++) set_state(idx[i], XS_FAIL, TR("对方拒绝"));
            xp_log(TR("对方拒绝接收 (403)"));
        } else {
            for (i = 0; i < n; i++) set_state(idx[i], XS_FAIL, TR("协商失败"));
            xp_log(TR("%s 失败 code=%d"), legacy ? "send-request" : "prepare-upload", code);
        }
        http_conn_close(&conn);
        g_busy = 0;
        xp_free(arg);
        return 0;
    }

    sessionId[0] = 0;
    {
        JNODE *root = json_parse(resp, (int)xp_strlen(resp));
        if (root) {
            if (legacy) {
                /* v1：响应体就是 {fileId: token}，没有 sessionId */
                for (i = 0; i < n; i++) {
                    JNODE *t = json_get(root, ids[i]);
                    if (t && t->str) xp_strncpy(tokens[i], t->str, sizeof(tokens[i]) - 1);
                }
            } else {
                const char *sid = json_str(root, "sessionId", "");
                xp_strncpy(sessionId, sid, sizeof(sessionId) - 1);
                {
                    JNODE *files = json_get(root, "files");
                    if (files) {
                        for (i = 0; i < n; i++) {
                            JNODE *t = json_get(files, ids[i]);
                            if (t && t->str) xp_strncpy(tokens[i], t->str, sizeof(tokens[i]) - 1);
                        }
                    }
                }
            }
            json_free(root);
        }
    }

    if (!legacy && !sessionId[0]) {
        for (i = 0; i < n; i++) set_state(idx[i], XS_FAIL, TR("会话无效"));
        http_conn_close(&conn);
        g_busy = 0;
        xp_free(arg);
        return 0;
    }

    /* 逐文件上传 */
    for (i = 0; i < n && !g_cancel; i++) {
        XP_U64  sz = 0;
        char    path[XP_MAX_PATH];
        int     success;

        xfer_lock();
        {
            XP_XFER *x = xfer_ref(idx[i]);
            if (x) { sz = x->size; xp_strncpy(path, x->path, sizeof(path) - 1); }
            else path[0] = 0;
        }
        xfer_unlock();

        if (!path[0]) continue;

        set_state(idx[i], XS_ACTIVE, TR("发送中"));

        xb_init(&qs, 256);
        if (legacy) xb_addf(&qs, "?fileId=%s&token=%s", ids[i], tokens[i]);
        else        xb_addf(&qs, "?sessionId=%s&fileId=%s&token=%s", sessionId, ids[i], tokens[i]);

        http_conn_close(&conn);
        if (!http_conn_open(&conn, arg->ip, arg->port, use_tls(arg->proto))) {
            xb_free(&qs);
            set_state(idx[i], XS_FAIL, TR("连接中断"));
            continue;
        }
        success = http_put_file(&conn, legacy ? "/api/localsend/v1/send"
                                             : "/api/localsend/v2/upload",
                                qs.p, path, sz, idx[i], &g_cancel);
        xb_free(&qs);

        if (success) {
            char nm[128];
            base_name(path, nm, sizeof(nm));
            set_state(idx[i], XS_DONE, TR("已完成"));
            xp_log(TR("已发送: %s"), path);
            hist_add(TR("发"), arg->ip, nm, sz, TR("成功"));
        } else if (g_cancel) {
            set_state(idx[i], XS_CANCEL, TR("已取消"));
        } else {
            char nm[128];
            base_name(path, nm, sizeof(nm));
            set_state(idx[i], XS_FAIL, TR("发送失败"));
            xp_log(TR("发送失败: %s"), path);
            hist_add(TR("发"), arg->ip, nm, sz, TR("失败"));
        }
    }

    if (g_cancel) {
        /* 通知对端终止会话 */
        char cpath[128];
        if (legacy) xp_strcpy(cpath, "/api/localsend/v1/cancel");
        else xp_sprintf(cpath, sizeof(cpath), "/api/localsend/v2/cancel?sessionId=%s", sessionId);
        http_conn_close(&conn);
        if (http_conn_open(&conn, arg->ip, arg->port, use_tls(arg->proto))) {
            http_call(&conn, "POST", cpath, NULL, NULL, 0, resp, sizeof(resp), &code);
        }
        for (i = 0; i < n; i++) {
            xfer_lock();
            {
                XP_XFER *x = xfer_ref(idx[i]);
                if (x && x->state == XS_QUEUED) {
                    x->state = XS_CANCEL;
                    xp_strcpy(x->status, TR("已取消"));
                }
            }
            xfer_unlock();
        }
        if (g_hwnd) PostMessage(g_hwnd, WM_XP_XFER, 0, 0);
    }

    http_conn_close(&conn);
    xp_log(TR("发送任务结束"));
    if (g_cfg.sound) MessageBeep(0xFFFFFFFFu);
    g_busy = 0;
    g_cancel = 0;
    xp_free(arg);
    return 0;
}

int xfer_send_busy(void) { return g_busy; }

int xfer_send_start(const char *ip, int port, const char *proto, const char *ver)
{
    SENDARG *arg;
    DWORD tid;

    if (g_busy) return 0;

    arg = (SENDARG *)xp_alloc(sizeof(SENDARG));
    if (!arg) return 0;
    memset(arg, 0, sizeof(*arg));
    xp_strncpy(arg->ip, ip, sizeof(arg->ip) - 1);
    arg->port = port;
    xp_strncpy(arg->proto, proto ? proto : "http", sizeof(arg->proto) - 1);
    xp_strncpy(arg->ver, ver ? ver : XP_PROTO_VER, sizeof(arg->ver) - 1);

    g_cancel = 0;
    g_busy = 1;
    g_send_th = CreateThread(NULL, 0, send_thread, arg, 0, &tid);
    if (!g_send_th) { g_busy = 0; xp_free(arg); return 0; }
    return 1;
}

void xfer_send_cancel(void)
{
    if (g_busy) g_cancel = 1;
}

void xfer_reset_ui(void)
{
    if (g_hwnd) PostMessage(g_hwnd, WM_XP_XFER, 0, 0);
}

/* ================================================================ CLI === */
/* 无界面的命令行发送，供批处理 / 计划任务使用：
 *   xpsend.exe --send 192.168.1.7[:53317] "C:\a.txt" "C:\b.bin"
 * 返回成功发送的文件数。
 */
int xfer_cli_send(const char *target, char **files, int n)
{
    char   ip[64];
    int    port = XP_PORT_DEFAULT;
    char  *colon;
    XP_CONN conn;
    XPBUF  body, qs;
    char   resp[4096];
    int    code = 0, i, ok, sent = 0;
    char   sessionId[64];
    char   tokens[XP_MAX_FILES][40];
    char   ids[XP_MAX_FILES][40];
    int    legacy = 0;          /* 对端是 v1 老协议时置 1 */

    if (!target || !files || n <= 0) return 0;
    if (n > XP_MAX_FILES) n = XP_MAX_FILES;

    xp_strncpy(ip, target, sizeof(ip) - 1);
    ip[sizeof(ip) - 1] = 0;
    colon = xp_strrchr(ip, ':');
    if (colon) {
        port = xp_atoi(colon + 1);
        *colon = 0;
    }
    if (port <= 0 || port > 65535) port = XP_PORT_DEFAULT;

    xp_log(TR("目标 %s:%d，共 %d 个文件"), ip, port, n);

    if (!http_conn_open(&conn, ip, port, -1)) {
        xp_log(TR("连接失败"));
        return 0;
    }

    memset(tokens, 0, sizeof(tokens));
    for (i = 0; i < n; i++) make_uuid(ids[i], sizeof(ids[i]));
    xb_init(&body, 1024);
    xb_add(&body, "{\"info\":{");
    peer_build_info(&body);
    xb_add(&body, "},\"files\":{");
    for (i = 0; i < n; i++) {
        char  num[32];
        char  name[128];
        char  name8[384];
        char  sha[68];
        XP_U64 sz = file_size_win32(files[i]);
        base_name(files[i], name, sizeof(name));
        if (i) xb_addc(&body, ',');
        xb_addf(&body, "\"%s\":{\"id\":\"%s\",\"fileName\":", ids[i], ids[i]);
        xp_a2u(name, name8, sizeof(name8));                 /* 协议要求 UTF-8 */
        xb_js(&body, name8);
        xb_add(&body, ",\"size\":");
        xp_u64toa(sz, num);
        xb_add(&body, num);
        xb_add(&body, ",\"fileType\":");
        xb_js(&body, mime_type(name));
        if (sha256_file(files[i], sha, sizeof(sha))) {
            xb_add(&body, ",\"sha256\":");
            xb_js(&body, sha);
        }
        xb_add(&body, "}");
        xp_log("  [%d] %s (%s)", i + 1, name, num);
    }
    xb_add(&body, "}}");

    {
        int attempt;
        for (attempt = 0; attempt < 2; attempt++) {
            char ppath[96];
            const char *base = legacy ? "/api/localsend/v1/send-request"
                                      : "/api/localsend/v2/prepare-upload";
            if (g_cli_pin[0]) xp_sprintf(ppath, sizeof(ppath), "%s?pin=%s", base, g_cli_pin);
            else              xp_strcpy(ppath, base);
            ok = http_call(&conn, "POST", ppath, "application/json", body.p, body.len,
                           resp, sizeof(resp), &code);
            /* 老服务没有 v2 端点：404 就按 v1 重来一遍（请求体两边通用） */
            if (ok && code == 404 && !legacy) { legacy = 1; continue; }
            break;
        }
    }
    xb_free(&body);

    if (!ok || code != 200) {
        if (code == 401) xp_log(TR("对方要求 PIN 配对：请在命令后加 --pin <PIN>"));
        else if (code == 403) xp_log(TR("对方拒绝接收"));
        else xp_log(TR("%s 失败，HTTP 状态 %d"), legacy ? "send-request" : "prepare-upload", code);
        http_conn_close(&conn);
        return 0;
    }

    sessionId[0] = 0;
    {
        JNODE *root = json_parse(resp, (int)xp_strlen(resp));
        if (root) {
            if (!legacy) xp_strncpy(sessionId, json_str(root, "sessionId", ""), sizeof(sessionId) - 1);
            {
                JNODE *jf = legacy ? root : json_get(root, "files");
                if (jf) {
                    for (i = 0; i < n; i++) {
                        JNODE *t = json_get(jf, ids[i]);
                        if (t && t->str) xp_strncpy(tokens[i], t->str, sizeof(tokens[i]) - 1);
                    }
                }
            }
            json_free(root);
        }
    }
    if (!legacy && !sessionId[0]) {
        xp_log(TR("对方未返回会话号"));
        http_conn_close(&conn);
        return 0;
    }

    for (i = 0; i < n; i++) {
        XP_U64 sz = file_size_win32(files[i]);
        http_conn_close(&conn);
        if (!http_conn_open(&conn, ip, port, -1)) {
            xp_log(TR("上传 %s 时连接中断"), files[i]);
            continue;
        }
        xb_init(&qs, 256);
        if (legacy) xb_addf(&qs, "?fileId=%s&token=%s", ids[i], tokens[i]);
        else        xb_addf(&qs, "?sessionId=%s&fileId=%s&token=%s", sessionId, ids[i], tokens[i]);
        ok = http_put_file(&conn, legacy ? "/api/localsend/v1/send" : "/api/localsend/v2/upload",
                           qs.p, files[i], sz, -1, NULL);
        xb_free(&qs);
        if (ok) {
            char nm[128];
            base_name(files[i], nm, sizeof(nm));
            sent++;
            xp_log(TR("已发送 %s"), files[i]);
            hist_add(TR("发"), ip, nm, sz, TR("成功"));
        } else {
            char nm[128];
            base_name(files[i], nm, sizeof(nm));
            xp_log(TR("发送失败 %s"), files[i]);
            hist_add(TR("发"), ip, nm, sz, TR("失败"));
        }
    }
    http_conn_close(&conn);
    xp_log(TR("完成：%d/%d"), sent, n);
    return sent;
}
