/* ============================================================================
 *  XPSend - xpnet.c
 *  Winsock 1.1 网络层：本机地址探测、UDP 组播/广播发现、设备表。
 *  Winsock 1.1 是 Windows 95 自带的，Windows 11 亦保留 wsock32.dll，
 *  因此同一份代码在两端都能跑。
 * ==========================================================================*/
#include "xpsend.h"
#include "xplang.h"

#ifndef IP_MULTICAST_TTL
#define IP_MULTICAST_TTL 3
#endif
#ifndef IP_ADD_MEMBERSHIP
#define IP_ADD_MEMBERSHIP 5
#endif

typedef struct { struct in_addr multi; struct in_addr iface; } XP_MREQ;

static SOCKET          g_udp = INVALID_SOCKET;
static HANDLE          g_udp_th = NULL;
static volatile int    g_udp_run = 0;
static HWND            g_udp_hwnd = NULL;
static char            g_local_ip[32] = "127.0.0.1";

static XP_PEER         g_peers[XP_MAX_PEERS];
static CRITICAL_SECTION g_peer_cs;
static int             g_peer_cs_init = 0;

/* ------------------------------------------------------------------ 初始化 --- */

int net_init(void)
{
    WSADATA wsa;
    int rc;

    if (!g_peer_cs_init) {
        InitializeCriticalSection(&g_peer_cs);
        g_peer_cs_init = 1;
    }
    rc = WSAStartup(MAKEWORD(1, 1), &wsa);
    if (rc != 0) {
        /* 部分系统要求至少 2.0 声明，退一步再试 */
        rc = WSAStartup(MAKEWORD(2, 0), &wsa);
        if (rc != 0) return 0;
    }
    return 1;
}

void net_shutdown(void)
{
    WSACleanup();
}

const char *net_local_ip(void)
{
    SOCKET s;
    struct sockaddr_in to, me;
    int len = sizeof(me);

    xp_strcpy(g_local_ip, "127.0.0.1");
    s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s != INVALID_SOCKET) {
        memset(&to, 0, sizeof(to));
        to.sin_family = AF_INET;
        to.sin_port = htons(53);
        to.sin_addr.s_addr = inet_addr("10.255.255.255");
        /* UDP connect 不会真正发包，只用于让协议栈选出出口网卡 */
        if (connect(s, (struct sockaddr *)&to, sizeof(to)) == 0) {
            if (getsockname(s, (struct sockaddr *)&me, &len) == 0) {
                char *ip = inet_ntoa(me.sin_addr);
                if (ip && xp_strcmp(ip, "0.0.0.0") != 0) {
                    xp_strncpy(g_local_ip, ip, sizeof(g_local_ip) - 1);
                    g_local_ip[sizeof(g_local_ip) - 1] = 0;
                }
            }
        }
        closesocket(s);
    }
    return g_local_ip;
}

char *net_local_ip_list(char *buf, int cap)
{
    char host[128];
    int i = 0;
    buf[0] = 0;
    xp_strcpy(buf, net_local_ip());
    if (gethostname(host, sizeof(host) - 1) == 0) {
        struct hostent *he = gethostbyname(host);
        if (he && he->h_addr_list) {
            for (i = 0; he->h_addr_list[i]; i++) {
                struct in_addr *a = (struct in_addr *)he->h_addr_list[i];
                char *ip = inet_ntoa(*a);
                if (!ip) continue;
                if (xp_strcmp(ip, "127.0.0.1") == 0) continue;
                if (xp_strstr(buf, ip)) continue;
                if (xp_strlen(buf) + xp_strlen(ip) + 2 >= (unsigned)cap) break;
                if (buf[0]) xp_strcat(buf, ", ");
                xp_strcat(buf, ip);
            }
        }
    }
    return buf;
}

/* ------------------------------------------------------------- 设备表 --- */

void peer_lock(void)   { EnterCriticalSection(&g_peer_cs); }
void peer_unlock(void) { LeaveCriticalSection(&g_peer_cs); }

XP_PEER *peer_ref(int i)
{
    if (i < 0 || i >= XP_MAX_PEERS) return NULL;
    return &g_peers[i];
}

int peer_count(void)
{
    int i, n = 0;
    for (i = 0; i < XP_MAX_PEERS; i++) if (g_peers[i].used) n++;
    return n;
}

void peer_clear(void)
{
    peer_lock();
    memset(g_peers, 0, sizeof(g_peers));
    peer_unlock();
}

void peer_seen(const char *ip, int port, const char *proto, const char *alias,
               const char *fp, const char *model, const char *dtype,
               const char *ver)
{
    int i, slot = -1;
    XP_PEER *p;
    char ansi[384];

    if (!ip || !ip[0]) return;
    /* 过滤自己：指纹相同即本机 */
    if (fp && fp[0] && g_cfg.fingerprint[0]
        && xp_stricmp(fp, g_cfg.fingerprint) == 0) return;
    if (alias && alias[0]) { xp_u2a(alias, ansi, sizeof(ansi)); alias = ansi; }

    peer_lock();
    for (i = 0; i < XP_MAX_PEERS; i++) {
        if (g_peers[i].used && xp_strcmp(g_peers[i].ip, ip) == 0) { slot = i; break; }
    }
    if (slot < 0 && fp && fp[0]) {
        for (i = 0; i < XP_MAX_PEERS; i++) {
            if (g_peers[i].used && g_peers[i].fingerprint[0]
                && xp_stricmp(g_peers[i].fingerprint, fp) == 0) { slot = i; break; }
        }
    }
    if (slot < 0) {
        for (i = 0; i < XP_MAX_PEERS; i++) if (!g_peers[i].used) { slot = i; break; }
    }
    if (slot >= 0) {
        int isnew = 0;
        p = &g_peers[slot];
        if (!p->used) { memset(p, 0, sizeof(*p)); p->used = 1; isnew = 1; }
        xp_strncpy(p->ip, ip, sizeof(p->ip) - 1);
        if (alias && alias[0]) xp_strncpy(p->alias, alias, sizeof(p->alias) - 1);
        if (proto && proto[0]) xp_strncpy(p->proto, proto, sizeof(p->proto) - 1);
        if (fp && fp[0]) xp_strncpy(p->fingerprint, fp, sizeof(p->fingerprint) - 1);
        if (model && model[0]) xp_strncpy(p->model, model, sizeof(p->model) - 1);
        if (dtype && dtype[0]) xp_strncpy(p->dtype, dtype, sizeof(p->dtype) - 1);
        /* 记下对端报的协议版本："1.0" 表示老客户端，只能用 v1 老端点 */
        if (ver && ver[0]) xp_strncpy(p->ver, ver, sizeof(p->ver) - 1);
        if (port > 0) p->port = port;
        if (!p->port) p->port = XP_PORT_DEFAULT;
        if (!p->proto[0]) xp_strcpy(p->proto, "http");
        if (!p->ver[0]) xp_strcpy(p->ver, XP_PROTO_VER);
        p->lastSeen = GetTickCount();
        if (isnew) {
            xp_log(TR("发现设备 %s (%s:%d, %s)"), p->alias, p->ip, p->port, p->proto);
        }
    }
    peer_unlock();
}

/* 生成本机设备信息 JSON 片段（不含外层花括号） */
void peer_build_info(XPBUF *b)
{
    char num[16];
    char a8[384];
    xb_add(b, "\"alias\":");
    xp_a2u(g_cfg.alias, a8, sizeof(a8));                    /* 协议要求 UTF-8 */
    xb_js(b, a8);
    xb_add(b, ",\"version\":");
    xb_js(b, XP_PROTO_VER);
    xb_add(b, ",\"deviceModel\":\"XPSend " XP_VERSION_STRING "\",");
    xb_add(b, "\"deviceType\":\"desktop\",");
    xb_add(b, "\"fingerprint\":");
    xb_js(b, g_cfg.fingerprint);
    xb_add(b, ",\"port\":");
    xp_itoa(g_cfg.port, num);
    xb_add(b, num);
    xb_add(b, ",\"protocol\":");
    xb_js(b, g_cfg.tls ? "https" : "http");
    /* download:true = 本机正挂着分享会话，对端可走反向下载 API 拉文件 */
    xb_addf(b, ",\"download\":%s", share_count() > 0 ? "true" : "false");
}

/* ------------------------------------------------------------- UDP 收发 --- */

static void udp_send_msg(const char *msg, int len, const char *dst)
{
    struct sockaddr_in to;
    if (g_udp == INVALID_SOCKET) return;
    memset(&to, 0, sizeof(to));
    to.sin_family = AF_INET;
    to.sin_port = htons((unsigned short)g_cfg.port);
    to.sin_addr.s_addr = inet_addr(dst);
    sendto(g_udp, msg, len, 0, (struct sockaddr *)&to, sizeof(to));
}


/* 取本机所有 IPv4（网络序）。95/98/NT/2000/XP/7/10/11 上 gethostbyname 都可用，
 * 不依赖 GetAdaptersAddresses（那是 2000 以后才有的）。 */
static int local_ip4_list(struct in_addr *ips, int cap)
{
    char host[128];
    struct hostent *he;
    int i, n = 0;

    if (gethostname(host, sizeof(host) - 1) != 0) return 0;
    he = gethostbyname(host);
    if (!he || !he->h_addr_list) return 0;
    for (i = 0; he->h_addr_list[i] && n < cap; i++) {
        struct in_addr a;
        memcpy(&a, he->h_addr_list[i], 4);
        if (a.s_addr == 0 || a.s_addr == htonl(0x7F000001u)) continue;
        ips[n++] = a;
    }
    return n;
}

void udp_announce(void)
{
    XPBUF b;
    char body[512];

    if (g_udp == INVALID_SOCKET) return;
    xb_init(&b, 512);
    xb_add(&b, "{");
    peer_build_info(&b);
    xb_add(&b, ",\"announce\":true}");
    if (b.len < (int)sizeof(body)) {
        memcpy(body, b.p, (unsigned int)b.len);
        body[b.len] = 0;
        struct in_addr ips[16];
        struct in_addr oldif;
        int oldlen = sizeof(oldif), have_old = 0;

        udp_send_msg(body, b.len, "255.255.255.255");

        /* 组播按网卡逐个发。一个 socket 只用默认出口，多网卡机器
         * （Hyper-V / VMware / VPN / 虚拟网卡一堆）常把包发到错的口上，
         * 对端就永远看不到我们 —— 必须显式 IP_MULTICAST_IF 轮一遍。 */
        have_old = (getsockopt(g_udp, IPPROTO_IP, IP_MULTICAST_IF,
                               (char *)&oldif, &oldlen) == 0);
        {
            int n = local_ip4_list(ips, 16), i;
            for (i = 0; i < n; i++) {
                unsigned char *o = (unsigned char *)&ips[i].s_addr;
                char bcast[32];
                setsockopt(g_udp, IPPROTO_IP, IP_MULTICAST_IF,
                           (char *)&ips[i], sizeof(ips[i]));
                udp_send_msg(body, b.len, XP_MCAST_GROUP);
                /* 顺手给该网段来一份定向广播（组播被交换机挡掉时的兜底） */
                wsprintfA(bcast, "%u.%u.%u.255", o[0], o[1], o[2]);
                udp_send_msg(body, b.len, bcast);
            }
        }
        if (have_old)
            setsockopt(g_udp, IPPROTO_IP, IP_MULTICAST_IF, (char *)&oldif, sizeof(oldif));
    }
    xb_free(&b);
}

/* ---------------------------------------------------------------- 广播回敬
 * 官方协议：听到别人的 announce 后，应主动向对方 register 一次，对方才能
 * 立即把我们加进它的设备列表（LocalSend 的"刷新"就是发一轮 announce 然后
 * 等各设备注册回来）。这里按来源 IP 做 5 秒冷却，防止多网卡/重复广播风暴。
 */
#define ANNOUNCE_ANSWER_SLOTS 8
static struct { char ip[32]; DWORD tick; } g_ans[ANNOUNCE_ANSWER_SLOTS];

static int announce_answer_due(const char *ip)
{
    int i, lru = 0;
    DWORD now = GetTickCount();

    for (i = 0; i < ANNOUNCE_ANSWER_SLOTS; i++) {
        if (g_ans[i].ip[0] && xp_stricmp(g_ans[i].ip, ip) == 0) {
            if (now - g_ans[i].tick < 5000) return 0;
            g_ans[i].tick = now;
            return 1;
        }
        if (g_ans[i].tick < g_ans[lru].tick) lru = i;
    }
    xp_strncpy(g_ans[lru].ip, ip, sizeof(g_ans[lru].ip) - 1);
    g_ans[lru].tick = now;
    return 1;
}

static void handle_announce(const char *buf, int len, const char *from_ip)
{
    JNODE *root = json_parse(buf, len);
    if (root) {
        const char *alias = json_str(root, "alias", "?");
        const char *fp = json_str(root, "fingerprint", "");
        const char *proto = json_str(root, "protocol", "http");
        const char *model = json_str(root, "deviceModel", "");
        const char *dtype = json_str(root, "deviceType", "");
        int port = json_int(root, "port", XP_PORT_DEFAULT);
        int announce = json_bool(root, "announce", 1);
        const char *ver = json_str(root, "version", XP_PROTO_VER);

        if (announce && fp && fp[0]
            && xp_stricmp(fp, g_cfg.fingerprint) != 0) {
            peer_seen(from_ip, port, proto, alias, fp, model, dtype, ver);
            /* 回敬注册：让对方（LocalSend 客户端）立刻看到我们 */
            if (announce_answer_due(from_ip)) peer_probe(from_ip, port);
            if (g_udp_hwnd) PostMessage(g_udp_hwnd, WM_XP_REFRESH, 0, 0);
        }
        json_free(root);
    }
}

static DWORD WINAPI udp_thread(LPVOID param)
{
    char buf[2048];
    DWORD last_announce = 0;
    DWORD last_prune = 0;
    DWORD t0 = GetTickCount();
    int i;

    (void)param;
    last_announce = t0 - 60000;   /* 启动立即广播一次 */
    while (g_udp_run) {
        fd_set rd;
        struct timeval tv;
        int rc;

        FD_ZERO(&rd);
        FD_SET(g_udp, &rd);
        tv.tv_sec = 1;
        tv.tv_usec = 0;
        rc = select(0, &rd, NULL, NULL, &tv);
        if (rc > 0 && g_udp != INVALID_SOCKET) {
            struct sockaddr_in from;
            int flen = sizeof(from);
            int n = recvfrom(g_udp, buf, sizeof(buf) - 1, 0,
                             (struct sockaddr *)&from, &flen);
            if (n > 0) {
                buf[n] = 0;
                handle_announce(buf, n, inet_ntoa(from.sin_addr));
            }
        }
        if (!g_udp_run) break;

        /* 启动 30 秒内 2 秒一次（对端扫描窗口通常只有几秒），之后 5 秒一次 */
        if (GetTickCount() - last_announce >
            (DWORD)((GetTickCount() - t0 < 30000) ? 2000 : 5000)) {
            last_announce = GetTickCount();
            udp_announce();
        }
        /* 清理 90 秒未见的设备 */
        if (GetTickCount() - last_prune > 15000) {
            DWORD now = GetTickCount();
            int changed = 0;
            last_prune = now;
            peer_lock();
            for (i = 0; i < XP_MAX_PEERS; i++) {
                if (g_peers[i].used && (now - g_peers[i].lastSeen) > 90000) {
                    memset(&g_peers[i], 0, sizeof(g_peers[i]));
                    changed = 1;
                }
            }
            peer_unlock();
            if (changed && g_udp_hwnd) PostMessage(g_udp_hwnd, WM_XP_REFRESH, 0, 0);
        }
    }
    return 0;
}

int udp_start(HWND hwnd)
{
    struct sockaddr_in addr;
    BOOL bcast = TRUE;
    XP_MREQ mreq;
    DWORD tid;

    g_udp_hwnd = hwnd;
    g_udp = socket(AF_INET, SOCK_DGRAM, 0);
    if (g_udp == INVALID_SOCKET) return 0;

    setsockopt(g_udp, SOL_SOCKET, SO_REUSEADDR, (const char *)&bcast, sizeof(bcast));
    setsockopt(g_udp, SOL_SOCKET, SO_BROADCAST, (const char *)&bcast, sizeof(bcast));

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)g_cfg.port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(g_udp, (struct sockaddr *)&addr, sizeof(addr)) == SOCKET_ERROR) {
        closesocket(g_udp);
        g_udp = INVALID_SOCKET;
        return 0;
    }

    /* 组播加入失败不算错（Win95 原版栈可能不支持），广播仍然可用。
     * 每个网卡都 join：官方客户端是按网卡发组播的，只 join 默认口会漏。 */
    mreq.multi.s_addr = inet_addr(XP_MCAST_GROUP);
    mreq.iface.s_addr = htonl(INADDR_ANY);
    setsockopt(g_udp, IPPROTO_IP, IP_ADD_MEMBERSHIP, (const char *)&mreq, sizeof(mreq));
    {
        struct in_addr ips[16];
        int n = local_ip4_list(ips, 16), i;
        for (i = 0; i < n; i++) {
            mreq.iface = ips[i];
            setsockopt(g_udp, IPPROTO_IP, IP_ADD_MEMBERSHIP, (const char *)&mreq, sizeof(mreq));
        }
    }

    g_udp_run = 1;
    g_udp_th = CreateThread(NULL, 0, udp_thread, NULL, 0, &tid);
    if (!g_udp_th) {
        g_udp_run = 0;
        return 0;
    }
    SetThreadPriority(g_udp_th, THREAD_PRIORITY_BELOW_NORMAL);
    udp_announce();
    return 1;
}

void udp_stop(void)
{
    if (g_udp_run) {
        g_udp_run = 0;
        if (g_udp_th) {
            WaitForSingleObject(g_udp_th, 3000);
            CloseHandle(g_udp_th);
            g_udp_th = NULL;
        }
        if (g_udp != INVALID_SOCKET) {
            closesocket(g_udp);
            g_udp = INVALID_SOCKET;
        }
    }
}
