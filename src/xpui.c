/* ============================================================================
 *  XPSend - xpui.c
 *  纯 Win32 古典风格界面（无主题、无 GDI+、不依赖 Common Controls v6）。
 *  控件：BUTTON / EDIT / STATIC / LISTVIEW / STATUSBAR —— Windows 95 起全部可用。
 *  界面文字按 GBK 编译（中文版 95~11 均正常显示）。
 * ==========================================================================*/
#include "xpsend.h"
#include "xplang.h"
#include "xpqr.h"

#define ID_ALIAS      1001
#define ID_PORT       1002
#define ID_SAVEDIR    1003
#define ID_BROWSE     1004
#define ID_AUTOACC    1005
#define ID_START      1006
#define ID_PIN        1007
#define ID_AUTOBOOT   1008
#define ID_TRAYCHK    1009
#define ID_CHK_SIMPLE 1010

#define ID_PEERS      1100
#define ID_XFERS      1101

#define ID_ADDFILE    1200
#define ID_ADDDIR     1201
#define ID_CLEAR      1202
#define ID_SEND       1203
#define ID_CANCEL     1204
#define ID_REFRESH    1205
#define ID_ADDIP      1206
#define ID_BTN_REFRESH 1207
#define ID_BTN_ADDIP  1208
#define ID_BTN_OPENDIR 1209
#define ID_BTN_ABOUT  1210
#define ID_BTN_INI    1211
#define ID_BTN_QR     1212

#define ID_LOG        1300
#define ID_STATUS     1301
#define ID_PROG       1302

#define ID_GRP_LOCAL  1400
#define ID_GRP_PEERS  1401
#define ID_GRP_XFER   1402
#define ID_GRP_LOG    1403

#define ID_TABS       1500

#define IDM_ADDFILE   2001
#define IDM_ADDDIR    2002
#define IDM_EXIT      2003
#define IDM_REFRESH   2010
#define IDM_ADDIP     2011
#define IDM_TRUST     2012
#define IDM_UNTRUST   2013
#define IDM_QR        2014
#define IDM_SEND      2020
#define IDM_CANCEL    2021
#define IDM_SHARE     2022
#define IDM_UNSHARE   2023
#define IDM_ABOUT     2030
#define IDM_OPENLOG   2031
#define IDM_HISTORY   2032
#define IDM_SHOW      2040
#define IDM_TOGGLESRV 2041
#define IDM_LANG_ZH   2050
#define IDM_LANG_EN   2051
#define IDM_SIMPLEUI  2060
#define IDM_PAGE1     2100
#define IDM_PAGE2     2101
#define IDM_PAGE3     2102

#define CLS_MAIN      "XPSendMainWnd"
#define CLS_IPDLG     "XPSendIpDlg"
#define CLS_PINDLG    "XPSendPinDlg"

static HWND  g_hAlias, g_hPort, g_hSaveDir, g_hBrowse, g_hAutoAcc, g_hStart;
static HWND  g_hPin, g_hAutoBoot, g_hTrayChk, g_hLblPin;
static HICON g_icon = NULL;
static int   g_in_tray = 0;
static HWND  g_hPeers, g_hXfers, g_hLog, g_hStatus;
static HWND  g_hBtnAddFile, g_hBtnAddDir, g_hBtnClear, g_hBtnSend, g_hBtnCancel;
static HWND  g_hLblAlias, g_hLblPort, g_hLblSave;
static HFONT g_font = NULL;

/* ---- 简易模式（仿 LocalSend 三页签）专用句柄 ---- */
static HWND  g_hTabs, g_hBig, g_hInfo, g_hProg, g_hCap1, g_hCap2, g_hHint;
static HWND  g_hBtnRefresh, g_hBtnAddIp, g_hBtnOpenDir;
static HWND  g_hBtnAbout, g_hBtnIni, g_hBtnQr, g_hChkSimple, g_hSetTip;
static HFONT g_fontB = NULL;
static int   g_page = 0;              /* 0=接收 1=发送 2=设置 */
static HACCEL g_hAccel = NULL;         /* 简易模式切页加速键表 */

static int   g_rowmap[XP_MAX_XFER];   /* 传输索引 -> listview 行，-1 表示未插入 */

/* 日志缓冲（可跨线程写入） */
static char  *g_logbuf = NULL;
static int    g_loglen = 0;
static int    g_logcap = 0;
static CRITICAL_SECTION g_logcs;
static int    g_logcs_init = 0;

/* ============================================================== 小工具 === */

static void set_font(HWND h)
{
    if (h && g_font) SendMessage(h, WM_SETFONT, (WPARAM)g_font, TRUE);
}

static HWND mk(const char *cls, const char *txt, DWORD style, int x, int y, int w, int h,
               HWND parent, int id)
{
    HWND hw = CreateWindowExA(0, cls, txt, style, x, y, w, h,
                              parent, (HMENU)(UINT_PTR)id, g_inst, NULL);
    set_font(hw);
    return hw;
}

static void lv_col(HWND lv, int i, const char *txt, int w)
{
    LVCOLUMNA col;
    memset(&col, 0, sizeof(col));
    col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
    col.pszText = (char *)txt;
    col.cx = w;
    col.iSubItem = i;
    SendMessage(lv, LVM_INSERTCOLUMNA, (WPARAM)i, (LPARAM)&col);
}

static void lv_set(HWND lv, int item, int sub, const char *txt)
{
    LVITEMA it;
    memset(&it, 0, sizeof(it));
    it.mask = LVIF_TEXT;
    it.iItem = item;
    it.iSubItem = sub;
    it.pszText = (char *)(txt ? txt : "");
    SendMessageA(lv, LVM_SETITEMTEXTA, (WPARAM)item, (LPARAM)&it);
}

/* ============================================================== 日志 === */

void ui_log_line(const char *s)
{
    int n;
    if (!s) return;
    if (!g_logcs_init) { InitializeCriticalSection(&g_logcs); g_logcs_init = 1; }

    n = (int)xp_strlen(s);
    EnterCriticalSection(&g_logcs);
    if (g_logcap == 0) {
        g_logcap = 65536;
        g_logbuf = (char *)xp_alloc((unsigned int)g_logcap);
        if (g_logbuf) g_logbuf[0] = 0;
    }
    if (g_logbuf) {
        if (g_loglen + n + 2 >= g_logcap) {
            int keep = g_logcap / 2;
            memmove(g_logbuf, g_logbuf + (g_loglen - keep), (unsigned int)keep);
            g_loglen = keep;
            g_logbuf[g_loglen] = 0;
        }
        memcpy(g_logbuf + g_loglen, s, (unsigned int)n);
        g_loglen += n;
        g_logbuf[g_loglen++] = '\r';
        g_logbuf[g_loglen++] = '\n';
        g_logbuf[g_loglen] = 0;
    }
    LeaveCriticalSection(&g_logcs);

    if (g_hwnd) PostMessage(g_hwnd, WM_XP_LOG, 0, 0);
}

static void flush_log(void)
{
    char *copy = NULL;
    if (!g_hLog || !g_logcs_init) return;

    EnterCriticalSection(&g_logcs);
    if (g_loglen > 0) {
        copy = (char *)xp_alloc((unsigned int)g_loglen + 1);
        if (copy) {
            memcpy(copy, g_logbuf, (unsigned int)g_loglen);
            copy[g_loglen] = 0;
        }
        g_loglen = 0;
        if (g_logbuf) g_logbuf[0] = 0;
    }
    LeaveCriticalSection(&g_logcs);

    if (copy) {
        int len = GetWindowTextLengthA(g_hLog);
        if (len > 60000) {
            SetWindowTextA(g_hLog, "");
        }
        SendMessageA(g_hLog, EM_SETSEL, (WPARAM)-1, (LPARAM)-1);
        SendMessageA(g_hLog, EM_REPLACESEL, FALSE, (LPARAM)copy);
        SendMessageA(g_hLog, EM_SCROLLCARET, 0, 0);
        xp_free(copy);
    }
}

/* ============================================================ 状态栏 === */

void ui_set_status(const char *s)
{
    if (g_hStatus) SendMessageA(g_hStatus, SB_SETTEXTA, 0, (LPARAM)(s ? s : ""));
}

/* ======================================================== 设备列表 === */

void ui_refresh_peers(void)
{
    int i, n = 0;
    if (!g_hPeers) return;

    SendMessage(g_hPeers, WM_SETREDRAW, FALSE, 0);
    SendMessage(g_hPeers, LVM_DELETEALLITEMS, 0, 0);

    peer_lock();
    for (i = 0; i < XP_MAX_PEERS; i++) {
        XP_PEER *p = peer_ref(i);
        LVITEMA it;
        char addr[80];
        if (!p || !p->used) continue;

        memset(&it, 0, sizeof(it));
        it.mask = LVIF_TEXT | LVIF_PARAM;
        it.iItem = n;
        it.pszText = (char *)(p->alias[0] ? p->alias : TR("(未命名)"));
        it.lParam = i;
        SendMessageA(g_hPeers, LVM_INSERTITEMA, 0, (LPARAM)&it);

        xp_sprintf(addr, sizeof(addr), "%s:%d", p->ip, p->port);
        lv_set(g_hPeers, n, 1, addr);
        lv_set(g_hPeers, n, 2, p->proto[0] ? p->proto : "http");
        lv_set(g_hPeers, n, 3, p->model[0] ? p->model : "-");
        n++;
    }
    peer_unlock();

    SendMessage(g_hPeers, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_hPeers, NULL, TRUE);

    if (g_hStatus) {
        char tmp[64];
        xp_sprintf(tmp, sizeof(tmp), TR("设备：%d"), n);
        SendMessageA(g_hStatus, SB_SETTEXTA, 1, (LPARAM)tmp);
    }
}

/* ================================================ 简易模式状态显示 === */
/* 简易模式的"接收"页只有一块大字状态 + 一条进度条，这里从传输表里挑
 * 最值得显示的那一条：优先正在接收的，其次最近一个收完的。 */
static void simple_update_state(void)
{
    int i, act = -1, lastDone = -1, p = 0;
    char buf[360], ips[128];

    if (!g_cfg.simpleUi || !g_hBig) return;

    xfer_lock();
    for (i = 0; i < XP_MAX_XFER; i++) {
        XP_XFER *x = xfer_ref(i);
        if (!x || !x->used || x->dir != XF_RECV) continue;
        if (x->state == XS_ACTIVE) act = i;
        else if (x->state == XS_DONE) lastDone = i;
    }
    if (act >= 0) {
        XP_XFER *x = xfer_ref(act);
        if (x->size > 0) p = (int)((x->done * 100) / x->size);
        xp_snprintf(buf, sizeof(buf), TR("正在接收：%s"), x->name);
    } else if (lastDone >= 0) {
        XP_XFER *x = xfer_ref(lastDone);
        p = 100;
        xp_snprintf(buf, sizeof(buf), TR("接收完成：%s"), x->name);
    } else {
        xp_strcpy(buf, http_srv_running() ? TR("未在接收")
                                         : TR("服务已停止，点“启动服务”开始接收"));
    }
    xfer_unlock();

    SetWindowTextA(g_hBig, buf);
    SendMessage(g_hProg, PBM_SETPOS, (WPARAM)p, 0);

    net_local_ip_list(ips, sizeof(ips));
    xp_snprintf(buf, sizeof(buf), TR("%s  ·  端口 %d\r\n保存到 %s"),
                ips, g_cfg.port, xp_save_dir());
    SetWindowTextA(g_hInfo, buf);
}

/* ======================================================== 传输列表 === */

/* 剩余时间：用当前速率估。速率还没算出来（刚起步）就先不给数字。 */
static void eta_str(XP_XFER *x, char *out, int cap)
{
    XP_U64 left;
    DWORD  secs;

    if (x->state != XS_ACTIVE || x->speed == 0 || x->done >= x->size) {
        xp_strcpy(out, "-");
        return;
    }
    left = x->size - x->done;
    secs = (DWORD)(left / x->speed);
    if (secs < 60) xp_sprintf(out, cap, TR("%u秒"), secs);
    else if (secs < 3600) xp_sprintf(out, cap, TR("%u分%u秒"), secs / 60, secs % 60);
    else xp_sprintf(out, cap, TR("%u时%u分"), secs / 3600, (secs % 3600) / 60);
}

void ui_refresh_xfers(void)
{
    int i;
    if (!g_hXfers) return;

    SendMessage(g_hXfers, WM_SETREDRAW, FALSE, 0);
    xfer_lock();
    for (i = 0; i < XP_MAX_XFER; i++) {
        XP_XFER *x = xfer_ref(i);
        char buf[64];
        char pct[16];
        char spd[32];
        char eta[32];
        int  p;

        if (!x || !x->used) {
            if (g_rowmap[i] >= 0) {
                SendMessage(g_hXfers, LVM_DELETEITEM, (WPARAM)g_rowmap[i], 0);
                g_rowmap[i] = -1;
            }
            continue;
        }

        if (g_rowmap[i] < 0) {
            LVITEMA it;
            memset(&it, 0, sizeof(it));
            it.mask = LVIF_TEXT | LVIF_PARAM;
            it.iItem = 0x7FFFFFFF;
            it.pszText = (char *)(x->name[0] ? x->name : TR("(文件)"));
            it.lParam = i;
            g_rowmap[i] = (int)SendMessageA(g_hXfers, LVM_INSERTITEMA, 0, (LPARAM)&it);
            x->tick = 0;
            x->lastDone = 0;
            x->speed = 0;
        }

        /* 进度：0 字节的文件按 0 做除数会算不出来，这里对"已完成"直接给 100%，
         * 否则 0 字节的传输在列表里永远显示 0%，看着像卡住了（实际早就收完）。*/
        p = 0;
        if (x->size > 0) p = (int)((x->done * 100) / x->size);
        else if (x->state == XS_DONE) p = 100;
        if (p > 100) p = 100;
        xp_sprintf(pct, sizeof(pct), "%d%%", p);

        /* 0 字节是确定的"0 字节"，不是"大小未知"，所以照样显示 0 B */
        xp_size_str(x->size, buf);

        /* 速率：相邻两次采样的字节差 / 时间差 */
        {
            DWORD now = GetTickCount();
            if (x->state != XS_ACTIVE) {
                x->speed = 0;
                x->tick = 0;
            } else if (x->tick == 0) {
                x->tick = now ? now : 1;
                x->lastDone = x->done;
            } else {
                DWORD dt = now - x->tick;
                if (dt >= 200) {
                    XP_U64 d = (x->done >= x->lastDone) ? (x->done - x->lastDone) : 0;
                    x->speed = (DWORD)(d * 1000 / dt);
                    x->tick = now;
                    x->lastDone = x->done;
                }
            }
        }
        if (x->speed > 0) {
            xp_size_str((XP_U64)x->speed, spd);
            xp_strcat(spd, "/s");
        } else {
            xp_strcpy(spd, "-");
        }
        eta_str(x, eta, sizeof(eta));

        lv_set(g_hXfers, g_rowmap[i], 0, x->dir == XF_SEND ? TR("→ 发") : TR("← 收"));
        lv_set(g_hXfers, g_rowmap[i], 1, x->name);
        lv_set(g_hXfers, g_rowmap[i], 2, buf);
        lv_set(g_hXfers, g_rowmap[i], 3, pct);
        lv_set(g_hXfers, g_rowmap[i], 4, spd);
        lv_set(g_hXfers, g_rowmap[i], 5, eta);
        lv_set(g_hXfers, g_rowmap[i], 6, x->status);
    }
    xfer_unlock();
    SendMessage(g_hXfers, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_hXfers, NULL, FALSE);
    simple_update_state();
}

/* ====================================================== 接收确认 === */

typedef struct {
    char *peer;
    char **names;
    int   count;
    XP_U64 total;
    int   result;
} ASKREQ;

int ui_ask_accept(const char *peer, char **names, int count, XP_U64 total)
{
    ASKREQ req;
    req.peer = (char *)peer;
    req.names = names;
    req.count = count;
    req.total = total;
    req.result = 0;

    if (!g_hwnd) return 1;
    SendMessage(g_hwnd, WM_XP_ASK, 0, (LPARAM)&req);
    return req.result;
}

static void do_ask(ASKREQ *req)
{
    char *msg;
    int   cap, i;
    char  sz[48];

    cap = 768 + req->count * 320;
    msg = (char *)xp_alloc((unsigned int)cap);
    if (!msg) { req->result = 1; return; }

    xp_strcpy(msg, TR("来自 "));
    xp_strcat(msg, req->peer);
    xp_strcat(msg, TR(" 的传输请求：\r\n\r\n"));
    for (i = 0; i < req->count && i < 12; i++) {
        xp_strcat(msg, TR("  · "));
        xp_strcat(msg, req->names[i]);
        xp_strcat(msg, "\r\n");
    }
    if (req->count > 12) {
        xp_sprintf(sz, sizeof(sz), TR("  ... 共 %d 个文件\r\n"), req->count);
        xp_strcat(msg, sz);
    }
    xp_size_str(req->total, sz);
    xp_strcat(msg, TR("\r\n总计："));
    xp_strcat(msg, sz);
    xp_strcat(msg, TR("\r\n\r\n是否接收？"));

    req->result = (MessageBoxA(g_hwnd, msg, xp_caption(" - 接收确认"),
                               MB_YESNO | MB_DEFBUTTON1) == IDYES);
    xp_free(msg);
}

/* ======================================================== 服务开关 === */

static void update_service_ui(void)
{
    char buf[160], ips[256];
    int running = http_srv_running();

    if (g_hStart) {
        SetWindowTextA(g_hStart, running ? TR("停止服务") : TR("启动服务"));
    }
    net_local_ip_list(ips, sizeof(ips));
    xp_sprintf(buf, sizeof(buf), running ? TR("服务运行中 - %s:%d") : TR("服务已停止"),
               ips, g_cfg.port);
    ui_set_status(buf);

    if (g_hwnd) {
        EnableWindow(GetDlgItem(g_hwnd, ID_PORT), !running);
        EnableWindow(GetDlgItem(g_hwnd, ID_ALIAS), !running);
    }
    simple_update_state();
}

static void toggle_service(void)
{
    char buf[64];

    if (http_srv_running()) {
        http_srv_stop();
        udp_stop();
        xp_log(TR("服务已停止"));
    } else {
        GetWindowTextA(g_hAlias, buf, sizeof(buf));
        xp_trim(buf);
        if (!buf[0]) {
            MessageBoxA(g_hwnd, TR("请先填写本机名称。"), XP_APP, MB_OK);
            return;
        }
        xp_strncpy(g_cfg.alias, buf, sizeof(g_cfg.alias) - 1);

        GetWindowTextA(g_hPort, buf, sizeof(buf));
        {
            int p = xp_atoi(buf);
            if (p > 0 && p < 65536) g_cfg.port = p;
        }

        if (!http_srv_start(g_hwnd)) {
            MessageBoxA(g_hwnd, TR("端口被占用或网络初始化失败。"), XP_APP, MB_OK);
            update_service_ui();
            return;
        }
        udp_start(g_hwnd);
        cfg_save();
        xp_log(TR("服务已启动，端口 %d"), g_cfg.port);
    }
    update_service_ui();
}

/* ============================================================ 操作 === */

static void add_files_dialog(void)
{
    char  buf[8192];
    OPENFILENAMEA ofn;
    char *p;

    memset(buf, 0, sizeof(buf));
    memset(&ofn, 0, sizeof(ofn));
    /* Win95 的 comdlg32 只认 76 字节的 OPENFILENAME（没有 pvReserved /
     * dwReserved / FlagsEx 三个字段）。用 sizeof(ofn)（新版头文件是 88）
     * Win95 会直接返回 FALSE 且不报错，表现就是"点了没反应"。
     * 76 是 Win95/98/NT/2000 全都接受的最小公共尺寸。 */
    ofn.lStructSize = 76;
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFilter = "所有文件 (*.*)\0*.*\0\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = sizeof(buf);
    ofn.Flags = OFN_EXPLORER | OFN_ALLOWMULTISELECT | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;

    if (!GetOpenFileNameA(&ofn)) return;

    p = buf;
    {
        char dir[XP_MAX_PATH];
        int added = 0;
        xp_strcpy(dir, p);
        p += xp_strlen(p) + 1;
        if (*p == 0) {
            if (xfer_add_file(dir, XF_SEND) >= 0) added = 1;
        } else {
            while (*p) {
                char full[XP_MAX_PATH];
                xp_strcpy(full, dir);
                xp_strcat(full, "\\");
                xp_strcat(full, p);
                if (xfer_add_file(full, XF_SEND) >= 0) added++;
                p += xp_strlen(p) + 1;
            }
        }
        if (added) xp_log(TR("加入队列 %d 个文件"), added);
    }
    ui_refresh_xfers();
}

static void add_dir_dialog(void)
{
    BROWSEINFOA bi;
    LPITEMIDLIST pidl;
    char path[XP_MAX_PATH];
    int n;

    memset(&bi, 0, sizeof(bi));
    bi.hwndOwner = g_hwnd;
    bi.lpszTitle = TR("选择要发送的文件夹");
    bi.ulFlags = BIF_RETURNONLYFSDIRS;

    pidl = SHBrowseForFolderA(&bi);
    if (!pidl) return;
    path[0] = 0;
    if (SHGetPathFromIDListA(pidl, path)) {
        n = xfer_add_dir(path);
        xp_log(TR("已加入目录下 %d 个文件"), n);
        ui_refresh_xfers();
    }
}

static XP_PEER *selected_peer(void)
{
    int sel = (int)SendMessage(g_hPeers, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED);
    LVITEMA it;
    XP_PEER *p = NULL;

    if (sel < 0 && SendMessage(g_hPeers, LVM_GETITEMCOUNT, 0, 0) == 1) sel = 0;
    if (sel < 0) return NULL;

    memset(&it, 0, sizeof(it));
    it.mask = LVIF_PARAM;
    it.iItem = sel;
    if (!SendMessageA(g_hPeers, LVM_GETITEMA, 0, (LPARAM)&it)) return NULL;
    p = peer_ref((int)it.lParam);
    if (p && !p->used) p = NULL;
    return p;
}

/* ------------------------------------------------------------- 重启 --- */

/* 切换界面语言后自己重启：把 ini 存盘，再拉起同一个 exe。
 * 走 WinExec（95 就有）；随后正常关闭本窗口，托盘/服务端/UDP 都会正确回收。 */
static void ui_restart(void)
{
    char exe[XP_MAX_PATH];
    char cmd[XP_MAX_PATH + 16];

    GetModuleFileNameA(NULL, exe, sizeof(exe));
    xp_snprintf(cmd, sizeof(cmd), "\"%s\"%s", exe,
                (xp_strstr(GetCommandLineA(), "--min") ? " --min" : ""));
    WinExec(cmd, SW_SHOWNORMAL);
    PostMessage(g_hwnd, WM_CLOSE, 0, 0);
}

static void do_send(void)
{
    XP_PEER *p;
    int queued = 0, i;

    if (xfer_send_busy()) {
        MessageBoxA(g_hwnd, TR("已有传输任务在运行。"), XP_APP, MB_OK);
        return;
    }

    xfer_lock();
    for (i = 0; i < XP_MAX_XFER; i++) {
        XP_XFER *x = xfer_ref(i);
        if (x && x->used && x->dir == XF_SEND && x->state == XS_QUEUED) queued++;
    }
    xfer_unlock();

    if (queued == 0) {
        MessageBoxA(g_hwnd, TR("队列里没有待发送的文件。"), XP_APP, MB_OK);
        return;
    }

    p = selected_peer();
    if (!p) {
        MessageBoxA(g_hwnd, TR("请先在设备列表里选中接收方。"), XP_APP, MB_OK);
        return;
    }

    if (xfer_send_start(p->ip, p->port ? p->port : XP_PORT_DEFAULT, p->proto, p->ver)) {
        ui_set_status(TR("正在发送..."));
    } else {
        MessageBoxA(g_hwnd, TR("无法启动发送线程。"), XP_APP, MB_OK);
    }
}

/* ==================================================== 手动添加 IP === */

static char g_ip_value[64];
static int  g_ip_ok;

static LRESULT CALLBACK ipdlg_proc(HWND hw, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        mk("STATIC", TR("对方 IP 地址："), WS_CHILD | WS_VISIBLE, 14, 14, 100, 18, hw, 0);
        mk("EDIT", g_ip_value, WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
           14, 34, 240, 21, hw, 100);
        mk("BUTTON", TR("确定"), WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
           128, 70, 60, 24, hw, IDOK);
        mk("BUTTON", TR("取消"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
           194, 70, 60, 24, hw, IDCANCEL);
        return 0;
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) {
            GetDlgItemTextA(hw, 100, g_ip_value, sizeof(g_ip_value) - 1);
            g_ip_ok = 1;
            DestroyWindow(hw);
            return 0;
        }
        if (LOWORD(wp) == IDCANCEL) {
            g_ip_ok = 0;
            DestroyWindow(hw);
            return 0;
        }
        break;
    case WM_CLOSE:
        g_ip_ok = 0;
        DestroyWindow(hw);
        return 0;
    }
    return DefWindowProcA(hw, msg, wp, lp);
}

static int ip_dialog(HWND owner)
{
    WNDCLASSA wc;
    HWND hw;
    MSG msg;
    int done = 0;

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = ipdlg_proc;
    wc.hInstance = g_inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = CLS_IPDLG;
    RegisterClassA(&wc);

    g_ip_ok = 0;
    hw = CreateWindowExA(WS_EX_DLGMODALFRAME, CLS_IPDLG, TR("手动添加设备"),
                         WS_POPUP | WS_CAPTION | WS_SYSMENU,
                         0, 0, 292, 136, owner, NULL, g_inst, NULL);
    if (!hw) return 0;

    /* 居中 */
    {
        RECT ro, rd;
        GetWindowRect(owner, &ro);
        GetWindowRect(hw, &rd);
        SetWindowPos(hw, NULL,
                     ro.left + (ro.right - ro.left - (rd.right - rd.left)) / 2,
                     ro.top + (ro.bottom - ro.top - (rd.bottom - rd.top)) / 2,
                     0, 0, SWP_NOSIZE | SWP_NOZORDER);
    }

    EnableWindow(owner, FALSE);
    ShowWindow(hw, SW_SHOW);
    SetFocus(GetDlgItem(hw, 100));

    while (!done && GetMessageA(&msg, NULL, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            PostMessage(hw, WM_CLOSE, 0, 0);
            continue;
        }
        if (!IsDialogMessageA(hw, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        if (!IsWindow(hw)) done = 1;
    }
    EnableWindow(owner, TRUE);
    SetActiveWindow(owner);
    return g_ip_ok;
}

static void add_ip_dialog(void)
{
    if (ip_dialog(g_hwnd) && g_ip_value[0]) {
        xp_trim(g_ip_value);
        xp_log(TR("手动探测 %s:%d"), g_ip_value, g_cfg.port);
        peer_probe(g_ip_value, g_cfg.port);
        ui_set_status(TR("正在探测对方..."));
    }
}

/* ============================================================ 关于 === */

static void do_about(void)
{
    char head[128];
    char body[1200];
    char msg[1400];
    char *arch = "x86 (Win32)";

    /* 版本行只有 ASCII，单独拼；正文按当前语言取整块译文 */
    xp_snprintf(head, sizeof(head), "%s %s\r\n", XP_APP, XP_VERSION_STRING);
    xp_sprintf(body, sizeof(body),
        TR("构建：%s\r\n"
           "架构：%s\r\n\r\n"
           "LocalSend v2.2 兼容的文件互传工具\r\n"
           "支持 Windows 95 / 98 / ME / NT4 / 2000 / XP / Vista / 7 / 8 / 10 / 11\r\n\r\n"
           "端口：%d    协议：%s\r\n"
           "TLS：%s\r\n"
           "PIN：%s\r\n"
           "保存目录：%s\r\n"
           "配置文件：%s\r\n"
           "设备指纹：%s"),
        XP_BUILD_STAMP, arch,
        g_cfg.port, g_cfg.tls ? "https" : "http",
        g_cfg.tls ? (tls_ready() ? tls_cert_source() : TR("不可用")) : TR("关闭"),
        g_cfg.pin[0] ? g_cfg.pin : TR("未设置"),
        xp_save_dir(), g_inipath, g_cfg.fingerprint);
    xp_snprintf(msg, sizeof(msg), "%s%s", head, body);
    MessageBoxA(g_hwnd, msg, xp_caption(" - 关于"), MB_OK);
}

/* ============================================================ 托盘 === */
/* Shell_NotifyIcon 从 Win95 就在 shell32 里，字段只用最老的那一套，
 * 所以 95 到 11 都能显示。托盘只是“最小化到哪”的区别，不影响功能。 */

static NOTIFYICONDATA g_nid;
static int            g_tray_on = 0;

static void tray_add(HWND hw)
{
    if (g_tray_on) return;
    memset(&g_nid, 0, sizeof(g_nid));
    g_nid.cbSize = sizeof(NOTIFYICONDATA);
    g_nid.hWnd = hw;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_XP_TRAY;
    g_nid.hIcon = g_icon ? g_icon : LoadIconA(NULL, IDI_APPLICATION);
    xp_snprintf(g_nid.szTip, sizeof(g_nid.szTip), "%s %s", XP_APP, XP_VERSION_STRING);
    g_tray_on = Shell_NotifyIconA(NIM_ADD, &g_nid) ? 1 : 0;
    if (!g_tray_on) xp_log(TR("托盘图标创建失败（不影响传输）"));
}

static void tray_del(void)
{
    if (g_tray_on) {
        Shell_NotifyIconA(NIM_DELETE, &g_nid);
        g_tray_on = 0;
    }
}

static void tray_restore(HWND hw)
{
    g_in_tray = 0;
    ShowWindow(hw, SW_RESTORE);
    ShowWindow(hw, SW_SHOW);
    SetForegroundWindow(hw);
}

static void tray_menu(HWND hw)
{
    HMENU m = CreatePopupMenu();
    POINT pt;
    int   running = http_srv_running();

    AppendMenuA(m, MF_STRING, IDM_SHOW, TR("显示主窗口"));
    AppendMenuA(m, MF_STRING | MF_GRAYED, 0, XP_APP " " XP_VERSION_STRING);
    AppendMenuA(m, MF_SEPARATOR, 0, NULL);
    AppendMenuA(m, MF_STRING, IDM_TOGGLESRV, running ? TR("停止服务") : TR("启动服务"));
    AppendMenuA(m, MF_SEPARATOR, 0, NULL);
    AppendMenuA(m, MF_STRING, IDM_EXIT, TR("退出"));

    GetCursorPos(&pt);
    SetForegroundWindow(hw);        /* 不设前台，点外面菜单不会消失 */
    TrackPopupMenu(m, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hw, NULL);
    PostMessage(hw, WM_NULL, 0, 0);
    DestroyMenu(m);
}

/* ======================================================== 下载分享 === */

static void copy_clip(const char *s)
{
    HGLOBAL g;
    char   *p;

    if (!OpenClipboard(g_hwnd)) return;
    EmptyClipboard();
    g = GlobalAlloc(GMEM_MOVEABLE, xp_strlen(s) + 1);
    if (g) {
        p = (char *)GlobalLock(g);
        if (p) {
            xp_strcpy(p, s);
            GlobalUnlock(g);
            SetClipboardData(CF_TEXT, g);
        }
    }
    CloseClipboard();
}

static void do_share(void)
{
    char ips[256], url[320], msg[900];
    int  n = share_begin_from_queue();

    if (n == 0) {
        MessageBoxA(g_hwnd,
            TR("发送队列里没有可共享的文件。\r\n\r\n" "先“添加文件/文件夹”，再共享；对方用浏览器打开链接就能下载。"),
            XP_APP, MB_OK);
        return;
    }

    net_local_ip_list(ips, sizeof(ips));
    /* 浏览器只会走明文 HTTP，而服务端同端口做了协议嗅探，因此这里写 http:// 也有用 */
    xp_strcpy(url, "http://");
    {
        char *sp = xp_strchr(ips, ' ');
        if (sp) *sp = 0;
    }
    xp_strcat(url, ips);
    {
        char port[16];
        xp_strcat(url, ":");
        xp_itoa(g_cfg.port, port);
        xp_strcat(url, port);
        xp_strcat(url, "/");
    }

    xp_snprintf(msg, sizeof(msg),
        TR("已共享 %d 个文件。\r\n\r\n" "让对方用浏览器打开：\r\n%s\r\n\r\n" "%s" "链接已复制到剪贴板。\r\n" "结束后用“文件 - 停止共享”关掉。"),
        n, url,
        g_cfg.pin[0] ? TR("（对方会先被要求输入本机 PIN）\r\n\r\n") : "");
    copy_clip(url);
    xp_log(TR("开始共享 %d 个文件：%s"), n, url);
    MessageBoxA(g_hwnd, msg, xp_caption(" - 共享下载"), MB_OK);
}

static void do_unshare(void)
{
    if (share_count() == 0) {
        MessageBoxA(g_hwnd, TR("当前没有共享中的文件。"), XP_APP, MB_OK);
        return;
    }
    share_end();
    xp_log(TR("已停止共享"));
    MessageBoxA(g_hwnd, TR("共享已停止。"), XP_APP, MB_OK);
}

/* ======================================================== 传输历史 === */

static void do_history(void)
{
    char path[XP_MAX_PATH];
    xp_exe_dir(path, sizeof(path));
    xp_strcat(path, "\\history.txt");
    if (GetFileAttributesA(path) == 0xFFFFFFFF) {
        MessageBoxA(g_hwnd, TR("还没有传输记录。"), XP_APP, MB_OK);
        return;
    }
    ShellExecuteA(g_hwnd, "open", path, NULL, NULL, SW_SHOWNORMAL);
}

/* ====================================================== 信任设备 === */

static void trust_toggle(int add)
{
    XP_PEER *p = selected_peer();
    char     fp[80], buf[600];
    int      i, n;

    if (!p) {
        MessageBoxA(g_hwnd, TR("请先在设备列表里选中一个设备。"), XP_APP, MB_OK);
        return;
    }
    xp_strncpy(fp, p->fingerprint, sizeof(fp) - 1);
    if (!fp[0]) {
        MessageBoxA(g_hwnd, TR("该设备没有上报指纹（对方可能是老版本），无法加入信任列表。"),
                    XP_APP, MB_OK);
        return;
    }

    /* 先剔除已有项，再按需要追加，避免重复 */
    buf[0] = 0;
    {
        const char *s = g_cfg.trusted;
        char item[80];
        while (*s) {
            int k = 0;
            while (*s && *s != ',') { if (k < (int)sizeof(item) - 1) item[k++] = *s; s++; }
            item[k] = 0;
            while (*s == ',') s++;
            if (k > 0 && xp_stricmp(item, fp) != 0) {
                if (buf[0]) xp_strcat(buf, ",");
                xp_strcat(buf, item);
            }
        }
    }
    if (add) {
        if (buf[0]) xp_strcat(buf, ",");
        xp_strcat(buf, fp);
    }
    xp_strncpy(g_cfg.trusted, buf, sizeof(g_cfg.trusted) - 1);
    cfg_save();

    n = 0;
    for (i = 0; i < (int)xp_strlen(g_cfg.trusted); i++) if (g_cfg.trusted[i] == ',') n++;
    xp_log(TR("%s信任设备 %s（当前共 %d 台）"), add ? TR("已添加") : TR("已移除"), p->alias, n + 1);

    if (add) {
        char msg[400];
        xp_snprintf(msg, sizeof(msg),
            TR("已把 %s 加入信任列表。\r\n\r\n" "以后它发来的文件会直接接收，不再弹确认框。\r\n" "指纹：%s"), p->alias, fp);
        MessageBoxA(g_hwnd, msg, XP_APP, MB_OK);
    } else {
        MessageBoxA(g_hwnd, TR("已从信任列表移除。"), XP_APP, MB_OK);
    }
}

/* ======================================================== 二维码窗口 === */
/* 官方客户端用二维码显示本机地址，扫一下就能把链接/地址带走。
 * 这里只放“本机访问地址”，扫码得到 http://<ip>:<port>/ ——
 * 对方浏览器打开就是分享页（没在分享时显示状态页）。 */

#define CLS_QRDLG "XPSendQR"

static char          g_qr_text[192];
static unsigned char g_qr_mod[41 * 41];
static int           g_qr_size;

static LRESULT CALLBACK qrdlg_proc(HWND hw, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        mk("STATIC", g_qr_text, WS_CHILD | WS_VISIBLE | SS_CENTER,
           8, 8, 244, 20, hw, 0);
        mk("STATIC", TR("用手机扫一下，打开本机的分享页"), WS_CHILD | WS_VISIBLE | SS_CENTER,
           8, 30, 244, 18, hw, 0);
        mk("BUTTON", TR("关闭"), WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
           96, 46 + (g_qr_size + 8) * 4 + 8, 76, 24, hw, IDOK);
        return 0;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC     dc = BeginPaint(hw, &ps);
        HBRUSH  black = CreateSolidBrush(RGB(0, 0, 0));
        HBRUSH  white = CreateSolidBrush(RGB(255, 255, 255));
        RECT    area, cell;
        int     scale = 4, quiet = 4, x0 = 8, y0 = 50;
        int     px = (g_qr_size + quiet * 2) * scale;
        int     x, y;

        /* 静区（白边）必须留够 4 个模块，否则扫码器识别率会掉 */
        SetRect(&area, x0, y0, x0 + px, y0 + px);
        FillRect(dc, &area, white);

        for (y = 0; y < g_qr_size; y++) {
            for (x = 0; x < g_qr_size; x++) {
                if (!g_qr_mod[y * g_qr_size + x]) continue;
                SetRect(&cell, x0 + (x + quiet) * scale, y0 + (y + quiet) * scale,
                        x0 + (x + quiet + 1) * scale, y0 + (y + quiet + 1) * scale);
                FillRect(dc, &cell, black);
            }
        }
        /* 细边框，避免白底和窗口背景糊在一起 */
        FrameRect(dc, &area, (HBRUSH)GetStockObject(GRAY_BRUSH));

        DeleteObject(black);
        DeleteObject(white);
        EndPaint(hw, &ps);
        return 0;
    }

    case WM_COMMAND:
        if (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL) { DestroyWindow(hw); return 0; }
        break;

    case WM_CLOSE:
        DestroyWindow(hw);
        return 0;
    }
    return DefWindowProcA(hw, msg, wp, lp);
}

int ui_show_qr(void)
{
    WNDCLASSA wc;
    HWND hw, owner = g_hwnd;
    MSG  msg;
    int  wh;

    if (!owner) return 0;

    xp_sprintf(g_qr_text, sizeof(g_qr_text), "http://%s:%d/",
               net_local_ip(), g_cfg.port);
    if (!qr_encode(g_qr_text, g_qr_mod, (int)sizeof(g_qr_mod), &g_qr_size)) {
        /* 太长的地址（基本不会）退化为纯文本提示 */
        MessageBoxA(owner, g_qr_text, TR("本机地址"), MB_OK);
        return 0;
    }

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = qrdlg_proc;
    wc.hInstance = g_inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = CLS_QRDLG;
    RegisterClassA(&wc);

    wh = 46 + (g_qr_size + 8) * 4 + 8 + 34;
    hw = CreateWindowExA(WS_EX_DLGMODALFRAME, CLS_QRDLG, TR("本机地址二维码"),
                         WS_POPUP | WS_CAPTION | WS_SYSMENU,
                         0, 0, 270, wh, owner, NULL, g_inst, NULL);
    if (!hw) return 0;

    {
        RECT ro, rd;
        GetWindowRect(owner, &ro);
        GetWindowRect(hw, &rd);
        SetWindowPos(hw, NULL,
                     ro.left + (ro.right - ro.left - (rd.right - rd.left)) / 2,
                     ro.top + (ro.bottom - ro.top - (rd.bottom - rd.top)) / 2,
                     0, 0, SWP_NOSIZE | SWP_NOZORDER);
    }

    EnableWindow(owner, FALSE);
    ShowWindow(hw, SW_SHOW);
    while (GetMessageA(&msg, NULL, 0, 0)) {
        if (!IsDialogMessageA(hw, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        if (!IsWindow(hw)) break;
    }
    EnableWindow(owner, TRUE);
    SetActiveWindow(owner);
    return 1;
}

/* ====================================================== PIN 输入框 === */

static char g_pin_value[16];
static int  g_pin_ok;

static LRESULT CALLBACK pindlg_proc(HWND hw, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        mk("STATIC", TR("对方要求 PIN 配对，请输入："), WS_CHILD | WS_VISIBLE, 14, 14, 240, 18, hw, 0);
        mk("EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
           14, 34, 150, 21, hw, 100);
        mk("BUTTON", TR("确定"), WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
           172, 33, 60, 23, hw, IDOK);
        mk("BUTTON", TR("取消"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
           172, 62, 60, 23, hw, IDCANCEL);
        return 0;
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) {
            GetDlgItemTextA(hw, 100, g_pin_value, sizeof(g_pin_value) - 1);
            xp_trim(g_pin_value);
            g_pin_ok = (g_pin_value[0] != 0);
            DestroyWindow(hw);
            return 0;
        }
        if (LOWORD(wp) == IDCANCEL) { g_pin_ok = 0; DestroyWindow(hw); return 0; }
        break;
    case WM_CLOSE:
        g_pin_ok = 0;
        DestroyWindow(hw);
        return 0;
    }
    return DefWindowProcA(hw, msg, wp, lp);
}

/* 供发送线程调用：会切到 UI 线程弹模态小窗，用户取消就返回 0 */
int ui_ask_pin(char *out, int cap)
{
    WNDCLASSA wc;
    HWND hw, owner = g_hwnd;
    MSG  msg;
    int  done = 0;

    if (cap > 0) out[0] = 0;
    if (!owner) return 0;

    g_pin_value[0] = 0;
    g_pin_ok = 0;

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = pindlg_proc;
    wc.hInstance = g_inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = CLS_PINDLG;
    RegisterClassA(&wc);

    hw = CreateWindowExA(WS_EX_DLGMODALFRAME, CLS_PINDLG, TR("PIN 配对"),
                         WS_POPUP | WS_CAPTION | WS_SYSMENU,
                         0, 0, 254, 120, owner, NULL, g_inst, NULL);
    if (!hw) return 0;

    {
        RECT ro, rd;
        GetWindowRect(owner, &ro);
        GetWindowRect(hw, &rd);
        SetWindowPos(hw, NULL,
                     ro.left + (ro.right - ro.left - (rd.right - rd.left)) / 2,
                     ro.top + (ro.bottom - ro.top - (rd.bottom - rd.top)) / 2,
                     0, 0, SWP_NOSIZE | SWP_NOZORDER);
    }

    EnableWindow(owner, FALSE);
    ShowWindow(hw, SW_SHOW);
    SetFocus(GetDlgItem(hw, 100));

    while (!done && GetMessageA(&msg, NULL, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            PostMessage(hw, WM_CLOSE, 0, 0);
            continue;
        }
        if (!IsDialogMessageA(hw, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        if (!IsWindow(hw)) done = 1;
    }
    EnableWindow(owner, TRUE);
    SetActiveWindow(owner);

    if (g_pin_ok) xp_strncpy(out, g_pin_value, (unsigned int)cap - 1);
    return g_pin_ok;
}

/* ==================================================== 简易模式布局 === */
/* 官方 LocalSend 是三个页签（接收 / 发送 / 设置）。这里用原生 Tab 控件做
 * 同样的事：同一批控件按页重新摆位，切页签只改位置和显隐，不重建窗口，
 * 因此刷新逻辑与经典布局完全共用一份代码。 */

static void sw(HWND h, int show)
{
    if (h) ShowWindow(h, show ? SW_SHOW : SW_HIDE);
}

/* 经典布局下把所有"只在简易模式出现"的控件收起来 */
static void simple_controls_off(void)
{
    sw(g_hTabs, 0); sw(g_hBig, 0); sw(g_hInfo, 0); sw(g_hProg, 0);
    sw(g_hCap1, 0); sw(g_hCap2, 0); sw(g_hHint, 0);
    sw(g_hBtnRefresh, 0); sw(g_hBtnAddIp, 0); sw(g_hBtnOpenDir, 0);
    sw(g_hBtnAbout, 0); sw(g_hBtnIni, 0); sw(g_hBtnQr, 0);
    sw(g_hChkSimple, 0); sw(g_hSetTip, 0);
}

/* 列宽按当前宽度重算：窗口拉大后不留下右边一片空白 */
static void fit_peers_cols(int w)
{
    if (!g_hPeers || w < 200) return;
    SendMessageA(g_hPeers, LVM_SETCOLUMNWIDTH, 0, w * 28 / 100);
    SendMessageA(g_hPeers, LVM_SETCOLUMNWIDTH, 1, w * 30 / 100);
    SendMessageA(g_hPeers, LVM_SETCOLUMNWIDTH, 2, w * 12 / 100);
    SendMessageA(g_hPeers, LVM_SETCOLUMNWIDTH, 3, w - (w * 70 / 100) - 6);
}

static void fit_xfers_cols(int w)
{
    int name;
    if (!g_hXfers || w < 260) return;
    /* 进度列至少容得下 "100%"（40px 时被截成 "10…"），状态列 64 也够放"无法创建文件"之外的常见状态 */
    name = w - (38 + 54 + 48 + 56 + 52 + 64) - 6;
    if (name < 90) name = 90;
    SendMessageA(g_hXfers, LVM_SETCOLUMNWIDTH, 0, 38);
    SendMessageA(g_hXfers, LVM_SETCOLUMNWIDTH, 1, name);
    SendMessageA(g_hXfers, LVM_SETCOLUMNWIDTH, 2, 54);
    SendMessageA(g_hXfers, LVM_SETCOLUMNWIDTH, 3, 48);
    SendMessageA(g_hXfers, LVM_SETCOLUMNWIDTH, 4, 56);
    SendMessageA(g_hXfers, LVM_SETCOLUMNWIDTH, 5, 52);
    SendMessageA(g_hXfers, LVM_SETCOLUMNWIDTH, 6, 64);
}

static void layout_simple(HWND hw)
{
    RECT rc, tr, dr, sr;
    int W, H, sh = 20, x0, y0, x1, y1, pw, ph, i;
    int peersH, listH, ly, by, r;

    /* 简易模式不用分组框，改用页签 + 小标题行；日志页也收起来 */
    for (i = ID_GRP_LOCAL; i <= ID_GRP_LOG; i++) sw(GetDlgItem(hw, i), 0);
    sw(g_hLog, 0);

    GetClientRect(hw, &rc);
    W = rc.right;
    H = rc.bottom;
    SendMessage(g_hStatus, WM_SIZE, 0, 0);
    if (g_hStatus && GetWindowRect(g_hStatus, &sr)) sh = sr.bottom - sr.top;
    H -= sh;                       /* 状态栏占掉的底部高度 */

    MoveWindow(g_hTabs, 6, 4, W - 12, H - 8, TRUE);
    sw(g_hTabs, 1);                 /* 页签默认是隐藏的，进简易模式才露出来 */
    GetWindowRect(g_hTabs, &tr);
    MapWindowPoints(NULL, hw, (POINT *)&tr, 2);
    GetClientRect(g_hTabs, &dr);
    TabCtrl_AdjustRect(g_hTabs, FALSE, &dr);
    x0 = tr.left + dr.left + 6;
    y0 = tr.top + dr.top + 6;
    x1 = tr.left + dr.right - 6;
    y1 = tr.top + dr.bottom - 6;
    pw = x1 - x0;
    ph = y1 - y0;
    if (pw < 200) pw = 200;
    if (ph < 120) ph = 120;

    /* 先全收，再按当前页放出来 */
    sw(g_hBig, 0); sw(g_hInfo, 0); sw(g_hProg, 0); sw(g_hCap1, 0); sw(g_hCap2, 0);
    sw(g_hHint, 0); sw(g_hPeers, 0); sw(g_hXfers, 0); sw(g_hStart, 0);
    sw(g_hBtnAddFile, 0); sw(g_hBtnAddDir, 0); sw(g_hBtnClear, 0);
    sw(g_hBtnSend, 0); sw(g_hBtnCancel, 0);
    sw(g_hBtnRefresh, 0); sw(g_hBtnAddIp, 0); sw(g_hBtnOpenDir, 0);
    sw(g_hLblAlias, 0); sw(g_hAlias, 0); sw(g_hLblPort, 0); sw(g_hPort, 0);
    sw(g_hLblPin, 0); sw(g_hPin, 0); sw(g_hAutoAcc, 0); sw(g_hAutoBoot, 0);
    sw(g_hTrayChk, 0); sw(g_hLblSave, 0); sw(g_hSaveDir, 0); sw(g_hBrowse, 0);
    sw(g_hChkSimple, 0); sw(g_hBtnAbout, 0); sw(g_hBtnIni, 0); sw(g_hBtnQr, 0);
    sw(g_hSetTip, 0);

    if (g_page == 0) {
        /* ---------------- 接收：一块大字状态 + 进度 + 列表 ---------------- */
        listH = ph - 114 - 34;
        if (listH < 50) listH = 50;
        sw(g_hBig, 1); sw(g_hProg, 1); sw(g_hInfo, 1); sw(g_hXfers, 1);
        sw(g_hStart, 1); sw(g_hBtnOpenDir, 1); sw(g_hHint, 1);
        MoveWindow(g_hBig, x0, y0, pw, 44, TRUE);
        MoveWindow(g_hProg, x0, y0 + 50, pw, 16, TRUE);
        MoveWindow(g_hInfo, x0, y0 + 74, pw, 34, TRUE);
        MoveWindow(g_hXfers, x0, y0 + 114, pw, listH, TRUE);
        MoveWindow(g_hStart, x0, y1 - 26, 104, 24, TRUE);
        MoveWindow(g_hBtnOpenDir, x0 + 110, y1 - 26, 104, 24, TRUE);
        if (pw > 460) MoveWindow(g_hHint, x0 + 224, y1 - 22, pw - 224, 18, TRUE);
        else sw(g_hHint, 0);
        fit_xfers_cols(pw - 4);
    } else if (g_page == 1) {
        /* ---------------- 发送：设备在上，待发文件在下 ---------------- */
        peersH = ph * 34 / 100;
        if (peersH < 70) peersH = 70;
        if (peersH > 150) peersH = 150;
        ly = y0 + 22 + peersH + 34;
        listH = y1 - 34 - (ly + 18);
        if (listH < 50) listH = 50;

        sw(g_hCap1, 1); sw(g_hPeers, 1); sw(g_hBtnRefresh, 1); sw(g_hBtnAddIp, 1);
        sw(g_hCap2, 1); sw(g_hXfers, 1); sw(g_hHint, 1);
        sw(g_hBtnAddFile, 1); sw(g_hBtnAddDir, 1); sw(g_hBtnClear, 1);
        sw(g_hBtnSend, 1); sw(g_hBtnCancel, 1);

        MoveWindow(g_hCap1, x0, y0, pw, 16, TRUE);
        MoveWindow(g_hPeers, x0, y0 + 18, pw, peersH, TRUE);
        MoveWindow(g_hBtnRefresh, x0, y0 + 22 + peersH, 66, 24, TRUE);
        MoveWindow(g_hBtnAddIp, x0 + 72, y0 + 22 + peersH, 100, 24, TRUE);
        if (pw > 320) MoveWindow(g_hHint, x0 + 184, y0 + 26 + peersH, pw - 184, 18, TRUE);
        else sw(g_hHint, 0);
        MoveWindow(g_hCap2, x0, ly, pw, 16, TRUE);
        MoveWindow(g_hXfers, x0, ly + 18, pw, listH, TRUE);
        by = y1 - 26;
        MoveWindow(g_hBtnAddFile, x0, by, 74, 24, TRUE);
        MoveWindow(g_hBtnAddDir, x0 + 78, by, 74, 24, TRUE);
        MoveWindow(g_hBtnClear, x0 + 156, by, 54, 24, TRUE);
        MoveWindow(g_hBtnSend, x0 + 214, by, 54, 24, TRUE);
        MoveWindow(g_hBtnCancel, x0 + 272, by, 54, 24, TRUE);
        fit_peers_cols(pw - 4);
        fit_xfers_cols(pw - 4);
    } else {
        /* ---------------- 设置：一行一件事，横着排 ---------------- */
        sw(g_hLblAlias, 1); sw(g_hAlias, 1); sw(g_hLblPort, 1); sw(g_hPort, 1);
        sw(g_hStart, 1); sw(g_hLblPin, 1); sw(g_hPin, 1); sw(g_hAutoAcc, 1);
        sw(g_hTrayChk, 1); sw(g_hAutoBoot, 1); sw(g_hLblSave, 1);
        sw(g_hSaveDir, 1); sw(g_hBrowse, 1); sw(g_hChkSimple, 1); sw(g_hSetTip, 1);
        sw(g_hBtnAbout, 1); sw(g_hBtnIni, 1); sw(g_hBtnQr, 1);

        r = y0 + 4;
        MoveWindow(g_hLblAlias, x0, r + 3, 60, 18, TRUE);
        MoveWindow(g_hAlias, x0 + 62, r, 130, 21, TRUE);
        MoveWindow(g_hLblPort, x0 + 202, r + 3, 36, 18, TRUE);
        MoveWindow(g_hPort, x0 + 240, r, 50, 21, TRUE);
        MoveWindow(g_hStart, x1 - 104, r - 2, 104, 24, TRUE);

        r += 34;
        MoveWindow(g_hLblPin, x0, r + 3, 60, 18, TRUE);
        MoveWindow(g_hPin, x0 + 62, r, 56, 21, TRUE);
        MoveWindow(g_hAutoAcc, x0 + 128, r + 2, 96, 18, TRUE);
        MoveWindow(g_hTrayChk, x0 + 232, r + 2, 110, 18, TRUE);
        if (pw > 460) MoveWindow(g_hAutoBoot, x0 + 350, r + 2, 90, 18, TRUE);
        else sw(g_hAutoBoot, 0);

        r += 34;
        MoveWindow(g_hLblSave, x0, r + 3, 60, 18, TRUE);
        {
            int ew = pw - 62 - 90;
            if (ew < 80) ew = 80;
            MoveWindow(g_hSaveDir, x0 + 62, r, ew, 21, TRUE);
        }
        MoveWindow(g_hBrowse, x1 - 84, r - 1, 84, 22, TRUE);

        r += 34;
        MoveWindow(g_hChkSimple, x0, r, 300, 18, TRUE);
        MoveWindow(g_hSetTip, x0, r + 24, pw, 54, TRUE);

        by = y1 - 26;
        MoveWindow(g_hBtnAbout, x0, by, 84, 24, TRUE);
        MoveWindow(g_hBtnIni, x0 + 90, by, 110, 24, TRUE);
        MoveWindow(g_hBtnQr, x0 + 206, by, 110, 24, TRUE);
    }
}

/* ============================================================ 布局 === */

static void layout(HWND hw)
{
    RECT rc;
    int W, H, top, listH, pw, xw, by, bx, ly;

    if (g_cfg.simpleUi) {          /* 简易模式：整套布局交给 layout_simple */
        layout_simple(hw);
        return;
    }
    simple_controls_off();

    GetClientRect(hw, &rc);
    W = rc.right;
    H = rc.bottom;
    if (W < 620) W = 620;
    if (H < 420) H = 420;

    SendMessage(g_hStatus, WM_SIZE, 0, 0);

    /* 本机设置 */
    MoveWindow(GetDlgItem(hw, ID_GRP_LOCAL), 8, 6, W - 16, 112, TRUE);
    MoveWindow(g_hLblAlias, 20, 28, 36, 18, TRUE);
    MoveWindow(g_hAlias, 58, 25, 118, 21, TRUE);
    MoveWindow(g_hLblPort, 186, 28, 36, 18, TRUE);
    MoveWindow(g_hPort, 222, 25, 52, 21, TRUE);
    MoveWindow(g_hAutoAcc, 288, 26, 96, 18, TRUE);
    MoveWindow(g_hStart, W - 20 - 104, 22, 104, 24, TRUE);
    MoveWindow(g_hLblSave, 20, 60, 36, 18, TRUE);
    MoveWindow(g_hSaveDir, 58, 57, W - 20 - 58 - 92, 21, TRUE);
    MoveWindow(g_hBrowse, W - 20 - 84, 56, 84, 22, TRUE);
    MoveWindow(g_hLblPin, 20, 90, 36, 18, TRUE);
    MoveWindow(g_hPin, 58, 87, 52, 21, TRUE);
    MoveWindow(g_hAutoBoot, 122, 88, 84, 18, TRUE);
    MoveWindow(g_hTrayChk, 214, 88, 104, 18, TRUE);

    ly = H - 6 - 22 - 128;          /* 日志分组起始 */
    if (ly < 244) ly = 244;
    top = 124;
    listH = ly - top - 8;
    if (listH < 90) listH = 90;

    pw = (W - 24) * 46 / 100;
    xw = W - 24 - pw;

    MoveWindow(GetDlgItem(hw, ID_GRP_PEERS), 8, top, pw, listH, TRUE);
    MoveWindow(GetDlgItem(hw, ID_GRP_XFER), 8 + pw + 8, top, xw, listH, TRUE);

    MoveWindow(g_hPeers, 14, top + 18, pw - 12, listH - 40, TRUE);
    MoveWindow(g_hXfers, 8 + pw + 14, top + 18, xw - 12, listH - 40, TRUE);

    by = top + listH - 30;
    bx = 8 + pw + 14;
    MoveWindow(g_hBtnAddFile, bx, by, 74, 24, TRUE);
    MoveWindow(g_hBtnAddDir, bx + 78, by, 74, 24, TRUE);
    MoveWindow(g_hBtnClear, bx + 156, by, 54, 24, TRUE);
    MoveWindow(g_hBtnSend, bx + 214, by, 54, 24, TRUE);
    MoveWindow(g_hBtnCancel, bx + 272, by, 54, 24, TRUE);

    MoveWindow(GetDlgItem(hw, ID_GRP_LOG), 8, ly, W - 16, 128, TRUE);
    MoveWindow(g_hLog, 14, ly + 18, W - 28, 128 - 28, TRUE);

    {
        int parts[3];
        parts[0] = W - 300;
        if (parts[0] < 120) parts[0] = 120;
        parts[1] = W - 150;
        if (parts[1] < parts[0] + 60) parts[1] = parts[0] + 60;
        parts[2] = -1;
        SendMessage(g_hStatus, SB_SETPARTS, 3, (LPARAM)parts);
    }
}

/* 简易模式切到某一页：页签选中项、g_page、布局、状态文字一起改 */
static void simple_goto_page(HWND hw, int page)
{
    if (page < 0) page = 0;
    if (page > 2) page = 2;
    if (page == g_page && g_hTabs) return;
    g_page = page;
    if (g_hTabs) SendMessage(g_hTabs, TCM_SETCURSEL, (WPARAM)page, 0);
    layout(hw);
    simple_update_state();
}

/* ====================================================== 创建控件 === */

static void create_children(HWND hw)
{
    mk("BUTTON", TR("本机"), WS_CHILD | WS_VISIBLE | BS_GROUPBOX, 8, 6, 300, 112, hw, ID_GRP_LOCAL);
    mk("BUTTON", TR("附近设备"), WS_CHILD | WS_VISIBLE | BS_GROUPBOX, 8, 100, 300, 100, hw, ID_GRP_PEERS);
    mk("BUTTON", TR("传输"), WS_CHILD | WS_VISIBLE | BS_GROUPBOX, 320, 100, 300, 100, hw, ID_GRP_XFER);
    mk("BUTTON", TR("日志"), WS_CHILD | WS_VISIBLE | BS_GROUPBOX, 8, 300, 300, 128, hw, ID_GRP_LOG);

    g_hLblAlias = mk("STATIC", TR("名称:"), WS_CHILD | WS_VISIBLE | SS_LEFT, 20, 28, 36, 18, hw, 0);
    g_hAlias    = mk("EDIT", g_cfg.alias, WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                     58, 25, 118, 21, hw, ID_ALIAS);
    SendMessageA(g_hAlias, EM_SETLIMITTEXT, 48, 0);

    g_hLblPort = mk("STATIC", TR("端口:"), WS_CHILD | WS_VISIBLE | SS_LEFT, 186, 28, 36, 18, hw, 0);
    {
        char p[16];
        xp_itoa(g_cfg.port, p);
        g_hPort = mk("EDIT", p, WS_CHILD | WS_VISIBLE | WS_BORDER | ES_NUMBER,
                     222, 25, 52, 21, hw, ID_PORT);
    }

    g_hAutoAcc = mk("BUTTON", TR("自动接收"), WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                    288, 26, 96, 18, hw, ID_AUTOACC);
    if (g_cfg.autoAccept) SendMessage(g_hAutoAcc, BM_SETCHECK, BST_CHECKED, 0);

    g_hStart = mk("BUTTON", TR("启动服务"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                  500, 22, 104, 24, hw, ID_START);

    g_hLblSave = mk("STATIC", TR("保存:"), WS_CHILD | WS_VISIBLE | SS_LEFT, 20, 60, 36, 18, hw, 0);
    g_hSaveDir = mk("EDIT", g_cfg.saveDir, WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                    58, 57, 300, 21, hw, ID_SAVEDIR);
    g_hBrowse = mk("BUTTON", TR("浏览..."), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                   380, 56, 84, 22, hw, ID_BROWSE);

    /* 第三行：PIN 配对 + 开机自启 + 托盘 */
    g_hLblPin = mk("STATIC", "PIN:", WS_CHILD | WS_VISIBLE | SS_LEFT, 20, 90, 36, 18, hw, 0);
    g_hPin    = mk("EDIT", g_cfg.pin, WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                   58, 87, 52, 21, hw, ID_PIN);
    SendMessageA(g_hPin, EM_SETLIMITTEXT, 8, 0);

    g_hAutoBoot = mk("BUTTON", TR("开机自启"), WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                     122, 88, 84, 18, hw, ID_AUTOBOOT);
    if (g_cfg.autostart) SendMessage(g_hAutoBoot, BM_SETCHECK, BST_CHECKED, 0);

    g_hTrayChk = mk("BUTTON", TR("最小化到托盘"), WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                    214, 88, 104, 18, hw, ID_TRAYCHK);
    if (g_cfg.tray) SendMessage(g_hTrayChk, BM_SETCHECK, BST_CHECKED, 0);

    g_hPeers = mk(WC_LISTVIEWA, "",
                  WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                  14, 118, 300, 100, hw, ID_PEERS);
    lv_col(g_hPeers, 0, TR("名称"), 110);
    lv_col(g_hPeers, 1, TR("地址"), 118);
    lv_col(g_hPeers, 2, TR("协议"), 46);
    lv_col(g_hPeers, 3, TR("型号"), 120);
    SendMessageA(g_hPeers, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, LVS_EX_FULLROWSELECT);

    g_hXfers = mk(WC_LISTVIEWA, "",
                  WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_SHOWSELALWAYS,
                  334, 118, 300, 100, hw, ID_XFERS);
    lv_col(g_hXfers, 0, TR("方向"), 42);
    lv_col(g_hXfers, 1, TR("文件"), 126);
    lv_col(g_hXfers, 2, TR("大小"), 54);
    lv_col(g_hXfers, 3, TR("进度"), 38);
    lv_col(g_hXfers, 4, TR("速率"), 56);
    lv_col(g_hXfers, 5, TR("剩余"), 46);
    lv_col(g_hXfers, 6, TR("状态"), 66);
    SendMessageA(g_hXfers, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, LVS_EX_FULLROWSELECT);

    g_hBtnAddFile = mk("BUTTON", TR("添加文件"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                       334, 226, 74, 24, hw, ID_ADDFILE);
    g_hBtnAddDir = mk("BUTTON", TR("添加目录"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                      412, 226, 74, 24, hw, ID_ADDDIR);
    g_hBtnClear = mk("BUTTON", TR("清空"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                     490, 226, 54, 24, hw, ID_CLEAR);
    g_hBtnSend = mk("BUTTON", TR("发送"), WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                    548, 226, 54, 24, hw, ID_SEND);
    g_hBtnCancel = mk("BUTTON", TR("取消"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                      606, 226, 54, 24, hw, ID_CANCEL);

    g_hLog = mk("EDIT", "",
                WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | ES_MULTILINE |
                ES_AUTOVSCROLL | ES_READONLY,
                14, 318, 300, 100, hw, ID_LOG);

    /* ---------------------------------------------- 简易模式专用控件 --- */
    /* 页签先建，然后压到最底层：这样经典模式里那些早就建好的按钮/编辑框
     * 永远画在页签之上，切页时不会被页签的背景吃掉。 */
    g_hTabs = mk(WC_TABCONTROL, "", WS_CHILD, 6, 4, 200, 200, hw, ID_TABS);
    {
        TCITEMA ti;
        const char *names[3];
        int i;
        names[0] = TR("接收");
        names[1] = TR("发送");
        names[2] = TR("设置");
        for (i = 0; i < 3; i++) {
            memset(&ti, 0, sizeof(ti));
            ti.mask = TCIF_TEXT;
            ti.pszText = (char *)names[i];
            SendMessageA(g_hTabs, TCM_INSERTITEMA, (WPARAM)i, (LPARAM)&ti);
        }
        SendMessage(g_hTabs, TCM_SETCURSEL, 0, 0);
    }
    SetWindowPos(g_hTabs, HWND_BOTTOM, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

    g_hBig  = mk("STATIC", TR("未在接收"), WS_CHILD | SS_CENTER, 0, 0, 100, 40, hw, 0);
    g_hInfo = mk("STATIC", "", WS_CHILD | SS_LEFT, 0, 0, 100, 30, hw, 0);
    g_hProg = mk(PROGRESS_CLASS, "", WS_CHILD, 0, 0, 100, 16, hw, ID_PROG);
    SendMessage(g_hProg, PBM_SETRANGE, 0, MAKELPARAM(0, 100));

    g_hCap1 = mk("STATIC", TR("附近的设备（选中后点发送，或直接双击）"),
                 WS_CHILD | SS_LEFT, 0, 0, 100, 16, hw, 0);
    g_hCap2 = mk("STATIC", TR("待发送文件"), WS_CHILD | SS_LEFT, 0, 0, 100, 16, hw, 0);
    g_hHint = mk("STATIC", TR("把文件拖进窗口，或点“添加文件”"),
                 WS_CHILD | SS_LEFT, 0, 0, 100, 18, hw, 0);

    g_hBtnRefresh = mk("BUTTON", TR("刷新"), WS_CHILD | BS_PUSHBUTTON,
                       0, 0, 66, 24, hw, ID_BTN_REFRESH);
    g_hBtnAddIp   = mk("BUTTON", TR("添加 IP"), WS_CHILD | BS_PUSHBUTTON,
                       0, 0, 100, 24, hw, ID_BTN_ADDIP);
    g_hBtnOpenDir = mk("BUTTON", TR("打开接收目录"), WS_CHILD | BS_PUSHBUTTON,
                       0, 0, 104, 24, hw, ID_BTN_OPENDIR);
    g_hBtnAbout   = mk("BUTTON", TR("关于"), WS_CHILD | BS_PUSHBUTTON,
                       0, 0, 84, 24, hw, ID_BTN_ABOUT);
    g_hBtnIni     = mk("BUTTON", TR("打开配置文件"), WS_CHILD | BS_PUSHBUTTON,
                       0, 0, 110, 24, hw, ID_BTN_INI);
    g_hBtnQr      = mk("BUTTON", TR("本机二维码"), WS_CHILD | BS_PUSHBUTTON,
                       0, 0, 110, 24, hw, ID_BTN_QR);

    g_hChkSimple = mk("BUTTON", TR("简易模式（取消勾选回到经典布局）"),
                      WS_CHILD | BS_AUTOCHECKBOX, 0, 0, 300, 18, hw, ID_CHK_SIMPLE);
    {
        char t[400];
        xp_snprintf(t, sizeof(t),
                    TR("XPSend %s，与 LocalSend %s 协议互通。\r\n"
                       "手机或电脑装官方 LocalSend 即可自动发现本机；\r\n"
                       "勾上“最小化到托盘”，关窗口后仍会在后台收文件。"),
                    XP_VERSION_STRING, XP_PROTO_VER);
        g_hSetTip = mk("STATIC", t, WS_CHILD | SS_LEFT, 0, 0, 100, 54, hw, 0);
    }
    if (g_cfg.simpleUi) SendMessage(g_hChkSimple, BM_SETCHECK, BST_CHECKED, 0);

    /* 大字状态用粗体，视觉上像官方那种标题 */
    if (g_font && !g_fontB) {
        LOGFONTA lf;
        if (GetObjectA(g_font, sizeof(lf), &lf)) {
            lf.lfHeight = -12;
            lf.lfWeight = FW_BOLD;
            g_fontB = CreateFontIndirectA(&lf);
        }
        if (g_fontB) SendMessage(g_hBig, WM_SETFONT, (WPARAM)g_fontB, TRUE);
    }

    g_hStatus = mk(STATUSCLASSNAMEA, "", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
                   0, 0, 10, 10, hw, ID_STATUS);
}

/* ============================================================ 命令 === */

static void on_command(HWND hw, int id)
{
    switch (id) {
    case ID_START:     toggle_service(); break;
    case ID_ADDFILE:
    case IDM_ADDFILE:  add_files_dialog(); break;
    case ID_ADDDIR:
    case IDM_ADDDIR:   add_dir_dialog(); break;
    case ID_CLEAR:     xfer_clear(); ui_refresh_xfers(); break;
    case ID_SEND:
    case IDM_SEND:     do_send(); break;
    case ID_CANCEL:
    case IDM_CANCEL:   xfer_send_cancel(); break;
    case ID_REFRESH:
    case IDM_REFRESH:
        peer_clear();
        ui_refresh_peers();
        udp_announce();
        break;
    case ID_ADDIP:
    case IDM_ADDIP:    add_ip_dialog(); break;
    case IDM_QR:       ui_show_qr(); break;
    case IDM_LANG_ZH:
    case IDM_LANG_EN:
        xp_strcpy(g_cfg.lang, (id == IDM_LANG_ZH) ? "zh" : "en");
        lang_set(lang_parse(g_cfg.lang));
        cfg_save();
        ui_restart();          /* 存盘后自己重启，全部界面文本按新语言重建 */
        break;
    case ID_BROWSE: {
        BROWSEINFOA bi;
        LPITEMIDLIST pidl;
        char path[XP_MAX_PATH];
        memset(&bi, 0, sizeof(bi));
        bi.hwndOwner = hw;
        bi.lpszTitle = TR("选择接收文件的保存目录");
        bi.ulFlags = BIF_RETURNONLYFSDIRS;
        pidl = SHBrowseForFolderA(&bi);
        if (pidl) {
            path[0] = 0;
            if (SHGetPathFromIDListA(pidl, path)) {
                SetWindowTextA(g_hSaveDir, path);
                xp_strncpy(g_cfg.saveDir, path, sizeof(g_cfg.saveDir) - 1);
                cfg_save();
                xp_log(TR("保存目录改为 %s"), path);
            }
        }
        break;
    }
    case ID_AUTOACC:
        g_cfg.autoAccept = (SendMessage(g_hAutoAcc, BM_GETCHECK, 0, 0) == BST_CHECKED);
        cfg_save();
        break;
    case ID_AUTOBOOT:
        autostart_set(SendMessage(g_hAutoBoot, BM_GETCHECK, 0, 0) == BST_CHECKED);
        cfg_save();
        xp_log(TR("开机自启：%s"), g_cfg.autostart ? TR("开") : TR("关"));
        break;
    case ID_TRAYCHK:
        g_cfg.tray = (SendMessage(g_hTrayChk, BM_GETCHECK, 0, 0) == BST_CHECKED);
        cfg_save();
        break;
    case ID_PIN: {
        char buf[16];
        GetWindowTextA(g_hPin, buf, sizeof(buf));
        xp_trim(buf);
        if (xp_strcmp(buf, g_cfg.pin) != 0) {
            xp_strncpy(g_cfg.pin, buf, sizeof(g_cfg.pin) - 1);
            cfg_save();
            xp_log(TR("PIN 已%s"), g_cfg.pin[0] ? TR("启用") : TR("关闭"));
        }
        break;
    }
    case IDM_SHOW:
        tray_restore(hw);
        break;
    case IDM_TOGGLESRV:
        toggle_service();
        break;
    case IDM_SHARE:
        do_share();
        break;
    case IDM_UNSHARE:
        do_unshare();
        break;
    case IDM_HISTORY:
        do_history();
        break;
    case IDM_TRUST:
        trust_toggle(1);
        break;
    case IDM_UNTRUST:
        trust_toggle(0);
        break;
    case IDM_EXIT:
        PostMessage(hw, WM_CLOSE, 0, 0);
        break;
    case IDM_ABOUT:
        do_about();
        break;
    case IDM_OPENLOG:
    case ID_BTN_INI:
        ShellExecuteA(hw, "open", g_inipath, NULL, NULL, SW_SHOWNORMAL);
        break;
    case ID_BTN_REFRESH:
        peer_clear();
        ui_refresh_peers();
        udp_announce();
        break;
    case ID_BTN_ADDIP:   add_ip_dialog(); break;
    case ID_BTN_OPENDIR:
        ShellExecuteA(hw, "open", xp_save_dir(), NULL, NULL, SW_SHOWNORMAL);
        break;
    case ID_BTN_ABOUT:   do_about(); break;
    case ID_BTN_QR:      ui_show_qr(); break;
    case ID_CHK_SIMPLE: {
        int on = (SendMessage(g_hChkSimple, BM_GETCHECK, 0, 0) == BST_CHECKED);
        if (on != g_cfg.simpleUi) {
            g_cfg.simpleUi = on;
            cfg_save();
            ui_restart();       /* 换布局等于换一套窗口，重启最干净 */
        }
        break;
    }
    case IDM_SIMPLEUI:
        g_cfg.simpleUi = g_cfg.simpleUi ? 0 : 1;
        cfg_save();
        ui_restart();
        break;

    /* 加速键：Ctrl+1/2/3 直接跳页（键盘消息常落在子控件上，只有加速键接得住） */
    case IDM_PAGE1:
    case IDM_PAGE2:
    case IDM_PAGE3:
        if (g_cfg.simpleUi) {
            simple_goto_page(hw, id - IDM_PAGE1);
        } else {
            /* 经典布局没有页签，Ctrl+1/2/3 先切到简易模式 */
            g_cfg.simpleUi = 1;
            cfg_save();
            ui_restart();
        }
        break;
    }
}

static LRESULT CALLBACK wnd_proc(HWND hw, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        create_children(hw);
        DragAcceptFiles(hw, TRUE);
        layout(hw);
        update_service_ui();
        if (g_cfg.tray) tray_add(hw);
        return 0;

    case WM_SIZE:
        layout(hw);
        return 0;

    case WM_KEYDOWN:
        /* 简易模式：Ctrl+1/2/3 直接跳页，Ctrl+Tab / Ctrl+Shift+Tab 循环切页。
           主窗口不是对话框，没有 IsDialogMessage，Tab 键本来就不换焦点，
           所以这里显式给一条键盘切页的路子 */
        if (g_cfg.simpleUi && (GetKeyState(VK_CONTROL) & 0x8000)) {
            int np = -1;
            if (wp >= '1' && wp <= '3') np = (int)wp - '1';
            else if (wp == VK_TAB) {
                int back = (GetKeyState(VK_SHIFT) & 0x8000) ? 1 : 0;
                np = (g_page + (back ? 2 : 1)) % 3;
            }
            if (np >= 0) {
                simple_goto_page(hw, np);
                return 0;
            }
        }
        return 0;

    case WM_SYSCOMMAND:
        /* 最小化到托盘：窗口藏起来，进程继续监听，托盘双击还原 */
        if ((wp & 0xFFF0) == SC_MINIMIZE && g_cfg.tray && g_tray_on) {
            ShowWindow(hw, SW_HIDE);
            g_in_tray = 1;
            return 0;
        }
        break;

    case WM_XP_TRAY:
        if (lp == WM_LBUTTONDBLCLK) tray_restore(hw);
        else if (lp == WM_RBUTTONUP) tray_menu(hw);
        return 0;

    /* 对端调 POST /show：把窗口从托盘/最小化里叫回来 */
    case WM_XP_SHOW:
        tray_restore(hw);
        SetForegroundWindow(hw);
        return 0;

    case WM_GETMINMAXINFO: {
        MINMAXINFO *mm = (MINMAXINFO *)lp;
        /* 经典布局按老尺寸把门；简易模式要在 640x480 的 Win95 桌面上也放得下，
           最小尺寸单独给一套，否则最大化会被 640x480 顶住、底下一排按钮全跑到屏幕外 */
        if (g_cfg.simpleUi) {
            mm->ptMinTrackSize.x = 420;
            mm->ptMinTrackSize.y = 320;
        } else {
            mm->ptMinTrackSize.x = 640;
            mm->ptMinTrackSize.y = 480;
        }
        return 0;
    }

    case WM_COMMAND: {
        int id = (int)LOWORD(wp);
        int code = (int)HIWORD(wp);
        /* PIN 只在离开输入框时生效，别每敲一个字都写盘 */
        if (id == ID_PIN && code != EN_KILLFOCUS) return 0;
        on_command(hw, id);
        return 0;
    }

    case WM_TIMER:
        if (wp == 1) {
            ui_refresh_xfers();
            return 0;
        }
        break;

    case WM_XP_LOG:
        flush_log();
        return 0;

    case WM_XP_REFRESH:
        ui_refresh_peers();
        return 0;

    case WM_XP_XFER:
        ui_refresh_xfers();
        return 0;

    case WM_XP_ASK:
        do_ask((ASKREQ *)lp);
        return 0;

    case WM_XP_STATE:
        update_service_ui();
        return 0;

    case WM_NOTIFY: {
        NMHDR *nh = (NMHDR *)lp;
        if (nh && nh->idFrom == ID_PEERS && nh->code == NM_DBLCLK) {
            do_send();
            return 0;
        }
        if (nh && nh->idFrom == ID_TABS && nh->code == TCN_SELCHANGE) {
            int sel = (int)SendMessage(g_hTabs, TCM_GETCURSEL, 0, 0);
            g_page = (sel < 0) ? 0 : sel;
            layout(hw);
            simple_update_state();
            return 0;
        }
        break;
    }

    case WM_DROPFILES: {
        HDROP hd = (HDROP)wp;
        int n = DragQueryFileA(hd, 0xFFFFFFFF, NULL, 0);
        int i;
        for (i = 0; i < n; i++) {
            char path[XP_MAX_PATH];
            DWORD attr;
            DragQueryFileA(hd, i, path, sizeof(path));
            attr = GetFileAttributesA(path);
            if (attr != 0xFFFFFFFF && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
                xfer_add_dir(path);
            } else {
                xfer_add_file(path, XF_SEND);
            }
        }
        DragFinish(hd);
        xp_log(TR("拖入 %d 个项目"), n);
        ui_refresh_xfers();
        return 0;
    }

    case WM_CLOSE: {
        char buf[64];
        GetWindowTextA(g_hAlias, buf, sizeof(buf));
        xp_trim(buf);
        if (buf[0]) xp_strncpy(g_cfg.alias, buf, sizeof(g_cfg.alias) - 1);
        GetWindowTextA(g_hPort, buf, sizeof(buf));
        {
            int p = xp_atoi(buf);
            if (p > 0 && p < 65536) g_cfg.port = p;
        }
        GetWindowTextA(g_hPin, buf, sizeof(buf));
        xp_trim(buf);
        xp_strncpy(g_cfg.pin, buf, sizeof(g_cfg.pin) - 1);
        cfg_save();
        tray_del();
        share_end();            /* 退出时别再挂分享 */
        http_srv_stop();
        udp_stop();
        DestroyWindow(hw);
        return 0;
    }

    case WM_DESTROY:
        KillTimer(hw, 1);
        tray_del();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(hw, msg, wp, lp);
}

/* ============================================================ 菜单 === */

static HMENU build_menu(void)
{
    HMENU hmenu = CreateMenu();
    HMENU hfile = CreatePopupMenu();
    HMENU hdev  = CreatePopupMenu();
    HMENU hxfer = CreatePopupMenu();
    HMENU hhelp = CreatePopupMenu();

    AppendMenuA(hfile, MF_STRING, IDM_ADDFILE, TR("添加文件..."));
    AppendMenuA(hfile, MF_STRING, IDM_ADDDIR, TR("添加文件夹..."));
    AppendMenuA(hfile, MF_SEPARATOR, 0, NULL);
    AppendMenuA(hfile, MF_STRING, IDM_SHARE, TR("共享队列为下载链接"));
    AppendMenuA(hfile, MF_STRING, IDM_UNSHARE, TR("停止共享"));
    AppendMenuA(hfile, MF_SEPARATOR, 0, NULL);
    AppendMenuA(hfile, MF_STRING, IDM_HISTORY, TR("传输历史"));
    AppendMenuA(hfile, MF_SEPARATOR, 0, NULL);
    AppendMenuA(hfile, MF_STRING | (g_cfg.simpleUi ? MF_CHECKED : 0), IDM_SIMPLEUI,
                TR("简易模式（仿 LocalSend 布局）"));
    AppendMenuA(hfile, MF_SEPARATOR, 0, NULL);
    AppendMenuA(hfile, MF_STRING, IDM_EXIT, TR("退出"));

    AppendMenuA(hdev, MF_STRING, IDM_REFRESH, TR("刷新设备\tF5"));
    AppendMenuA(hdev, MF_STRING, IDM_ADDIP, TR("手动添加 IP..."));
    AppendMenuA(hdev, MF_SEPARATOR, 0, NULL);
    AppendMenuA(hdev, MF_STRING, IDM_TRUST, TR("信任选中设备"));
    AppendMenuA(hdev, MF_STRING, IDM_UNTRUST, TR("取消信任"));
    AppendMenuA(hdev, MF_SEPARATOR, 0, NULL);
    AppendMenuA(hdev, MF_STRING, IDM_QR, TR("显示本机二维码..."));

    {
        /* 语言子菜单：切换后写 ini 并自动重启，避免到处重建控件文本 */
        HMENU hlang = CreatePopupMenu();
        AppendMenuA(hlang, MF_STRING | (lang_get() == XP_LANG_ZH ? MF_CHECKED : 0),
                    IDM_LANG_ZH, "Chinese (Simplified)");
        AppendMenuA(hlang, MF_STRING | (lang_get() == XP_LANG_EN ? MF_CHECKED : 0),
                    IDM_LANG_EN, "English");
        AppendMenuA(hdev, MF_SEPARATOR, 0, NULL);
        AppendMenuA(hdev, MF_POPUP, (UINT_PTR)hlang, "Language");
    }

    AppendMenuA(hxfer, MF_STRING, IDM_SEND, TR("发送"));
    AppendMenuA(hxfer, MF_STRING, IDM_CANCEL, TR("取消发送"));

    AppendMenuA(hhelp, MF_STRING, IDM_OPENLOG, TR("打开配置文件"));
    AppendMenuA(hhelp, MF_SEPARATOR, 0, NULL);
    AppendMenuA(hhelp, MF_STRING, IDM_ABOUT, TR("关于 XPSend..."));

    AppendMenuA(hmenu, MF_POPUP, (UINT_PTR)hfile, TR("文件"));
    AppendMenuA(hmenu, MF_POPUP, (UINT_PTR)hdev, TR("设备"));
    AppendMenuA(hmenu, MF_POPUP, (UINT_PTR)hxfer, TR("传输"));
    AppendMenuA(hmenu, MF_POPUP, (UINT_PTR)hhelp, TR("帮助"));
    return hmenu;
}

/* ============================================================ 入口 === */

int ui_run(HINSTANCE inst, int ncmdshow)
{
    WNDCLASSA wc;
    HWND hw;
    MSG msg;
    NONCLIENTMETRICSA ncm;
    int i;

    for (i = 0; i < XP_MAX_XFER; i++) g_rowmap[i] = -1;

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    g_icon = LoadIconA(inst, (LPCSTR)1);
    if (!g_icon) g_icon = LoadIconA(NULL, IDI_APPLICATION);
    wc.hIcon = g_icon;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = CLS_MAIN;
    if (!RegisterClassA(&wc)) return 1;

    /* 使用系统消息字体：95=MS Sans Serif / XP=Tahoma / 7+=Segoe UI */
    memset(&ncm, 0, sizeof(ncm));
    ncm.cbSize = sizeof(ncm);
    if (SystemParametersInfoA(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0)) {
        g_font = CreateFontIndirectA(&ncm.lfMessageFont);
    }
    if (!g_font) {
        g_font = CreateFontA(-11, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             DEFAULT_QUALITY, DEFAULT_PITCH | FF_SWISS, "MS Sans Serif");
    }

    /* 简易模式：600x420 并居中到工作区，640x480 的 Win95 上也完整可见
       （CW_USEDEFAULT 会一窗一窗往下错，最后落到屏幕外） */
    {
        int cw = g_cfg.simpleUi ? 600 : 780;
        int chh = g_cfg.simpleUi ? 420 : 560;
        int cx = CW_USEDEFAULT, cy = CW_USEDEFAULT;
        RECT wa;
        if (g_cfg.simpleUi && SystemParametersInfoA(SPI_GETWORKAREA, 0, &wa, 0)
            && wa.right > wa.left && wa.bottom > wa.top) {
            cx = wa.left + (wa.right - wa.left - cw) / 2;
            cy = wa.top + (wa.bottom - wa.top - chh) / 2;
            if (cx < wa.left) cx = wa.left;
            if (cy < wa.top) cy = wa.top;
        }
        hw = CreateWindowExA(0, CLS_MAIN,
                             XP_APP " " XP_VERSION_STRING,
                             WS_OVERLAPPEDWINDOW,
                             cx, cy, cw, chh,
                             NULL, build_menu(), inst, NULL);
    }
    if (!hw) return 1;

    g_hwnd = hw;
    SetTimer(hw, 1, 250, NULL);

    ShowWindow(hw, ncmdshow);
    UpdateWindow(hw);

    /* 启动即开始监听 */
    PostMessage(hw, WM_COMMAND, ID_START, 0);

    /* 简易模式切页加速键 Ctrl+1/2/3：Tab 键在非对话框窗口里本来就不换焦点，
       键盘消息又常被当前控件吃掉，用加速键最稳 */
    {
        ACCEL acc[3];
        memset(acc, 0, sizeof(acc));
        acc[0].fVirt = FVIRTKEY | FCONTROL; acc[0].key = '1'; acc[0].cmd = IDM_PAGE1;
        acc[1].fVirt = FVIRTKEY | FCONTROL; acc[1].key = '2'; acc[1].cmd = IDM_PAGE2;
        acc[2].fVirt = FVIRTKEY | FCONTROL; acc[2].key = '3'; acc[2].cmd = IDM_PAGE3;
        g_hAccel = CreateAcceleratorTableA(acc, 3);
    }

    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        if (g_hAccel && TranslateAcceleratorA(hw, g_hAccel, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    if (g_hAccel) DestroyAcceleratorTable(g_hAccel);
    g_hAccel = NULL;
    return (int)msg.wParam;
}
