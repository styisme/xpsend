/* ============================================================================
 *  XPSend - LocalSend compatible file transfer for Windows 95 .. Windows 11
 *  ---------------------------------------------------------------------------
 *  共享头文件。所有模块只依赖 Win32 ANSI API 与 Winsock 1.1，
 *  不使用 C 运行库（CRT），因此可在 Windows 95 RTM 上启动。
 * ==========================================================================*/
#ifndef XPSEND_H
#define XPSEND_H

#define WINVER        0x0400
#define _WIN32_WINNT  0x0400
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <winsock.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <stdarg.h>

#include "version.h"

#define XP_APP            "XPSend"
#define XP_PORT_DEFAULT   53317
#define XP_PROTO_VER      "2.2"
#define XP_MCAST_GROUP    "224.0.0.167"
#define XP_MAX_PEERS      64
#define XP_MAX_XFER       512
#define XP_MAX_PATH       260
#define XP_MAX_FILES      64

#ifndef INVALID_SOCKET
#define INVALID_SOCKET    ((SOCKET)(~0))
#endif
#ifndef SOCKET_ERROR
#define SOCKET_ERROR      (-1)
#endif

/* 自定义窗口消息 ---------------------------------------------------------- */
#define WM_XP_REFRESH   (WM_APP + 1)   /* 设备表变化 */
#define WM_XP_LOG       (WM_APP + 2)   /* 有新日志 */
#define WM_XP_XFER      (WM_APP + 3)   /* 传输进度变化 */
#define WM_XP_ASK       (WM_APP + 4)   /* 接收确认（跨线程） */
#define WM_XP_STATE     (WM_APP + 5)   /* 服务状态变化 */
#define WM_XP_TRAY      (WM_APP + 6)   /* 托盘消息 */
#define WM_XP_SHOW      (WM_APP + 7)   /* 对端请求把窗口叫到前面（/show 端点） */

typedef unsigned long long XP_U64;

/* 传输条目 ---------------------------------------------------------------- */
#define XF_SEND 1
#define XF_RECV 2

#define XS_QUEUED 0
#define XS_ACTIVE 1
#define XS_DONE   2
#define XS_FAIL   3
#define XS_CANCEL 4

typedef struct {
    int     used;
    int     dir;
    int     state;
    char    name[128];
    char    path[XP_MAX_PATH];
    XP_U64  size;
    XP_U64  done;
    char    status[64];
    int     row;                /* 在 listview 中的行号 */
    int     id;
    /* 速率统计：UI 每 250ms 采样一次，用差值算瞬时速度 */
    DWORD   tick;               /* 上次采样时刻 */
    XP_U64  lastDone;           /* 上次采样时的已完成字节 */
    DWORD   speed;              /* 字节/秒 */
} XP_XFER;

/* 设备(对端) -------------------------------------------------------------- */
typedef struct {
    int   used;
    char  alias[64];
    char  ip[32];
    int   port;
    char  proto[8];
    char  fingerprint[72];
    char  model[64];
    char  dtype[24];
    char  ver[8];               /* 对端报的协议版本，"1.0" 走 v1 老端点 */
    DWORD lastSeen;
} XP_PEER;

/* 配置 -------------------------------------------------------------------- */
typedef struct {
    char alias[64];
    char fingerprint[72];       /* HTTPS 下为证书 SHA-256(64 位十六进制) */
    int  port;
    int  tls;
    int  autoAccept;
    char saveDir[XP_MAX_PATH];
    char pin[8];                /* 非空则接收需 PIN 配对 */
    int  tray;                  /* 最小化到托盘 */
    int  autostart;             /* 开机自启（HKCU\...\Run） */
    int  sound;                 /* 完成时提示音 */
    char trusted[512];          /* 信任设备指纹，逗号分隔，自动接收 */
    char lang[8];               /* 界面语言：auto（按系统）/ zh / en */
    int  simpleUi;              /* 简易模式：0=古典分组框布局 1=仿 LocalSend 分页布局 */
} XP_CFG;

extern XP_CFG     g_cfg;
extern HWND       g_hwnd;
extern HINSTANCE  g_inst;
extern char       g_inipath[XP_MAX_PATH];

/* ---------------------------------------------------------------- xpcrt --- */
void *xp_alloc(unsigned int n);
void *xp_calloc(unsigned int n, unsigned int sz);
void *xp_realloc(void *p, unsigned int n);
void  xp_free(void *p);

unsigned int xp_strlen(const char *s);
char *xp_strcpy(char *d, const char *s);
char *xp_strncpy(char *d, const char *s, unsigned int n);
char *xp_strcat(char *d, const char *s);
char *xp_strcat2(char *d, const char *a, const char *b);
int   xp_strcmp(const char *a, const char *b);
int   xp_strncmp(const char *a, const char *b, unsigned int n);
int   xp_stricmp(const char *a, const char *b);
char *xp_strstr(const char *h, const char *n);
char *xp_strchr(const char *s, int c);
char *xp_strrchr(const char *s, int c);
int   xp_atoi(const char *s);

/* 编码转换：Win95 只有 ANSI 代码页，LocalSend 协议要求 UTF-8 */
int   xp_a2u(const char *ansi, char *utf8, int cap);
int   xp_u2a(const char *utf8, char *ansi, int cap);

int   xp_sprintf(char *buf, unsigned int cap, const char *fmt, ...);
int   xp_snprintf(char *buf, unsigned int cap, const char *fmt, ...);
int   xp_vsnprintf(char *buf, unsigned int cap, const char *fmt, va_list ap);

void  xp_itoa(int v, char *buf);
void  xp_u64toa(XP_U64 v, char *buf);
void  xp_hex(char *buf, unsigned int v, int digits);
void  xp_size_str(XP_U64 v, char *buf);
void  xp_trim(char *s);
void  xp_lower(char *s);
void  xp_random_bytes(void *buf, int n);
void  xp_make_fingerprint(char *out, int cap);

/* --------------------------------------------------------------- xpjson --- */
#define JNULL 0
#define JOBJ  1
#define JARR  2
#define JSTR  3
#define JNUM  4
#define JBOOL 5

typedef struct JNODE {
    int             type;
    char           *key;        /* 所属对象中的键名（对象成员才有） */
    char           *str;
    XP_U64          num;
    struct JNODE   *child;
    struct JNODE   *next;
} JNODE;

JNODE      *json_parse(const char *txt, int len);
void        json_free(JNODE *n);
JNODE      *json_get(JNODE *obj, const char *key);
const char *json_str(JNODE *obj, const char *key, const char *def);
int         json_int(JNODE *obj, const char *key, int def);
int         json_bool(JNODE *obj, const char *key, int def);
JNODE      *json_child(JNODE *n);
JNODE      *json_next(JNODE *n);
const char *json_key(JNODE *n);
const char *json_val(JNODE *n);
int         json_type(JNODE *n);

/* 可增长字符串缓冲 */
typedef struct {
    char *p;
    int   len;
    int   cap;
} XPBUF;

void xb_init(XPBUF *b, int cap);
void xb_free(XPBUF *b);
void xb_add(XPBUF *b, const char *s);
void xb_addc(XPBUF *b, char c);
void xb_addf(XPBUF *b, const char *fmt, ...);
void xb_js(XPBUF *b, const char *s);      /* 写入 JSON 字符串(含引号,转义) */

void  xp_exe_dir(char *out, int cap);      /* EXE 所在目录 */

/* ---------------------------------------------------------------- xpnet --- */
int   net_init(void);
void  net_shutdown(void);
const char *net_local_ip(void);
char *net_local_ip_list(char *buf, int cap);

int   udp_start(HWND hwnd);
void  udp_stop(void);
void  udp_announce(void);

void  peer_clear(void);
int   peer_count(void);
XP_PEER *peer_ref(int i);          /* 直接引用，调用方需持锁 */
void  peer_lock(void);
void  peer_unlock(void);
void  peer_seen(const char *ip, int port, const char *proto, const char *alias,
                const char *fp, const char *model, const char *dtype,
                const char *ver);
void  peer_build_info(XPBUF *b);   /* 生成注册用的 device info JSON */

int   http_srv_start(HWND hwnd);
void  http_srv_stop(void);
int   http_srv_running(void);

/* 主动向指定 IP 注册自己（用于手动添加设备） */
void  peer_probe(const char *ip, int port);

/* ----------------------------------------------------------------- xptls --- */
/* 一条连接的传输层：明文 TCP 或 TLS 之上 */
typedef struct {
    SOCKET s;
    void  *tls;        /* 非 NULL = 走 TLS，实际类型由 xptls.c 私有 */
} XIO;

int   tls_init(void);                       /* 一次性初始化，返回 0 表示不可用 */
int   tls_ready(void);
const char *tls_cert_source(void);          /* "内嵌证书" / "用户证书" */
int   tls_srv_attach(XIO *io);              /* 服务端握手 */
int   tls_cli_attach(XIO *io, const char *ip, int port);
int   tls_peek_is_tls(SOCKET s);            /* 首字节 0x16 即 TLS */
int   tls_cert_fingerprint(char *out, int cap);  /* 服务证书 SHA-256(大写十六进制) */
int   sha256_file(const char *path, char *hexout, int cap); /* 文件 SHA-256，失败返回 0 */
int   xio_recv(XIO *io, char *buf, int len);   /* >0 字节数 / 0 对端关闭 / -1 出错 */
int   xio_send(XIO *io, const char *buf, int len);
void  xio_close(XIO *io);

/* --------------------------------------------------------------- xphttp --- */
typedef struct {
    XIO    io;
    char   ip[32];
    int    port;
} XP_CONN;

/* tlsmode: 0=明文 1=必须 TLS -1=先试 TLS 失败退回明文 */
int   http_conn_open(XP_CONN *c, const char *ip, int port, int tlsmode);
void  http_conn_close(XP_CONN *c);

/* 简单请求：body 可为 NULL。resp 为响应正文，code 返回状态码 */
int   http_call(XP_CONN *c, const char *method, const char *path,
                const char *ctype, const char *body, int blen,
                char *resp, int rcap, int *code);

/* 流式上传文件（发送端）：qs 为 ?sessionId=..&fileId=..&token=.. */
int   http_put_file(XP_CONN *c, const char *route, const char *qs,
                    const char *path, XP_U64 size,
                    int xfer_index, int *cancelled);

/* --------------------------------------------------------------- xpxfer --- */
int   xfer_add_file(const char *path, int dir);
int   xfer_add_dir(const char *path);
void  xfer_clear(void);
int   xfer_count(void);
XP_XFER *xfer_ref(int i);
void  xfer_lock(void);
void  xfer_unlock(void);
void  xfer_reset_ui(void);

int   xfer_send_start(const char *ip, int port, const char *proto, const char *ver);
void  xfer_send_cancel(void);
int   xfer_send_busy(void);
extern char g_cli_pin[16];          /* --pin 参数（CLI 与 UI 共用） */

/* --------------------------------------------------------------- 下载分享 --- */
/* LocalSend 的“分享链接”能力：把队列里的文件挂到一个只读会话上，
 * 对端（或浏览器）用 prepare-download + download 拉取。 */
int   share_count(void);
int   share_begin_from_queue(void);     /* 用发送队列里的文件建立分享，返回文件数 */
void  share_end(void);                  /* 结束分享 */
const char *share_session(void);        /* 当前分享会话 ID，空串表示未分享 */
int   share_info(int i, char *name, int ncap, XP_U64 *size,
                 char *id, int idcap, char *type, int tcap);
int   share_lookup(const char *id, char *path, int cap, XP_U64 *size);

/* ---------------------------------------------------------------- xpui --- */
int   ui_run(HINSTANCE inst, int ncmdshow);
void  ui_log_line(const char *s);
void  ui_refresh_peers(void);
void  ui_refresh_xfers(void);
void  ui_set_status(const char *s);
int   ui_ask_accept(const char *peer, char **names, int count, XP_U64 total);
int   ui_ask_pin(char *out, int cap);   /* 对方要求 PIN 时弹窗，返回 1 表示已输入 */
int   ui_show_qr(void);                 /* 显示本机地址二维码 */

/* ----------------------------------------------------------- 命令行模式 --- */
extern HANDLE g_clilog;                 /* 非 NULL 时日志写入该文件（CLI 模式） */
void cli_log_open(const char *path);
int  xfer_cli_send(const char *target, char **files, int n);

/* --------------------------------------------------------------- xpsend --- */
void  cfg_load(void);
void  cfg_save(void);
void  cfg_defaults(void);
void  xp_log(const char *fmt, ...);
const char *xp_save_dir(void);
void xp_ensure_dir(const char *path);

/* 杂项工具（xpcrt.c / xpmain.c） */
const char *mime_type(const char *name);   /* 扩展名 -> MIME，未知返回 octet-stream */
void  hist_add(const char *dir, const char *peer, const char *name,
               XP_U64 size, const char *result);
int   autostart_get(void);
void  autostart_set(int on);

#endif /* XPSEND_H */
