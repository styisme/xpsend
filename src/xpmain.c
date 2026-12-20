/* ============================================================================
 *  XPSend - xpmain.c
 *  程序入口（不使用 CRT 启动代码）、配置读写、日志。
 *
 *  构建方式见 tools/build.sh：-nostdlib -nostartfiles -nodefaultlibs，
 *  入口点直接为 XPEntry，PE 子系统版本 4.0（Windows 95/NT4 可加载）。
 * ==========================================================================*/
#include "xpsend.h"
#include "xplang.h"

XP_CFG     g_cfg;
HANDLE     g_clilog = NULL;
HWND       g_hwnd = NULL;
HINSTANCE  g_inst = NULL;
char       g_inipath[XP_MAX_PATH];

/* --------------------------------------------------------------- 日志 --- */

void xp_log(const char *fmt, ...)
{
    char    body[1024];
    char    line[1100];
    SYSTEMTIME st;
    va_list ap;

    va_start(ap, fmt);
    xp_vsnprintf(body, sizeof(body), fmt, ap);
    va_end(ap);

    GetLocalTime(&st);
    xp_snprintf(line, sizeof(line), "%02d:%02d:%02d  %s\r\n",
                st.wHour, st.wMinute, st.wSecond, body);

    if (g_clilog) {
        DWORD w = 0;
        WriteFile(g_clilog, line, (DWORD)xp_strlen(line), &w, NULL);
    } else {
        ui_log_line(line);
    }
}

void cli_log_open(const char *path)
{
    if (g_clilog) CloseHandle(g_clilog);
    g_clilog = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (g_clilog == INVALID_HANDLE_VALUE) g_clilog = NULL;
}

/* --------------------------------------------------------------- 配置 --- */

const char *xp_save_dir(void)
{
    return g_cfg.saveDir;
}

void xp_exe_dir(char *out, int cap)
{
    char path[XP_MAX_PATH];
    char *p;
    DWORD n = GetModuleFileNameA(NULL, path, sizeof(path));
    if (n == 0 || n >= sizeof(path)) {
        xp_strcpy(out, ".");
        return;
    }
    p = xp_strrchr(path, '\\');
    if (p) *p = 0;
    xp_strncpy(out, path, (unsigned int)cap - 1);
    out[cap - 1] = 0;
}

static int dir_exists(const char *p)
{
    DWORD a = GetFileAttributesA(p);
    return (a != 0xFFFFFFFF) && (a & FILE_ATTRIBUTE_DIRECTORY);
}

/* 逐级建目录：Win95 没有 SHCreateDirectoryEx，按 "\\" 拆开一层层建，
   这样 C:\TEMP\RECV 这种两级以上的保存目录才不会因为中间层不存在而失败 */
void xp_ensure_dir(const char *p)
{
    char  tmp[XP_MAX_PATH];
    char *s;

    if (!p || !p[0]) return;
    if (dir_exists(p)) return;

    xp_strncpy(tmp, p, sizeof(tmp) - 1);
    tmp[sizeof(tmp) - 1] = 0;

    s = tmp;
    if (s[0] && s[1] == ':') s += 2;          /* 跳过盘符 */
    while (*s == '\\' || *s == '/') s++;     /* 跳过开头的分隔符 */

    for (;;) {
        char *sep = s;
        char  save;

        while (*sep && *sep != '\\' && *sep != '/') sep++;
        if (!*sep) break;                     /* 只剩最后一段，交给末尾统一建 */
        save = *sep;
        *sep = 0;
        if (!dir_exists(tmp)) CreateDirectoryA(tmp, NULL);
        *sep = save;
        s = sep + 1;
        while (*s == '\\' || *s == '/') s++;
    }
    if (!dir_exists(tmp)) CreateDirectoryA(tmp, NULL);
}

static void ensure_dir(const char *p)
{
    xp_ensure_dir(p);
}

void cfg_defaults(void)
{
    char name[64];
    DWORD n = sizeof(name);

    memset(&g_cfg, 0, sizeof(g_cfg));
    xp_strcpy(g_cfg.alias, "XPSend");
    if (GetComputerNameA(name, &n) && name[0]) {
        xp_snprintf(g_cfg.alias, sizeof(g_cfg.alias), "XPSend@%s", name);
    }
    g_cfg.port = XP_PORT_DEFAULT;
    g_cfg.tls = 0;
    g_cfg.autoAccept = 0;
    g_cfg.pin[0] = 0;
    g_cfg.tray = 1;
    g_cfg.autostart = 0;
    g_cfg.sound = 1;
    g_cfg.trusted[0] = 0;
    xp_strcpy(g_cfg.lang, "auto");
    g_cfg.simpleUi = 0;

    xp_exe_dir(g_cfg.saveDir, sizeof(g_cfg.saveDir));
    xp_strcat(g_cfg.saveDir, "\\received");
    ensure_dir(g_cfg.saveDir);

    xp_make_fingerprint(g_cfg.fingerprint, sizeof(g_cfg.fingerprint));
}

static void choose_ini(void)
{
    char dir[XP_MAX_PATH];
    HANDLE h;

    xp_exe_dir(dir, sizeof(dir));
    xp_snprintf(g_inipath, sizeof(g_inipath), "%s\\xpsend.ini", dir);

    /* 程序目录不可写（Program Files / 只读介质）时改放 Windows 目录 */
    h = CreateFileA(g_inipath, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                    OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        char win[MAX_PATH];
        GetWindowsDirectoryA(win, sizeof(win));
        xp_snprintf(g_inipath, sizeof(g_inipath), "%s\\xpsend.ini", win);
    } else {
        CloseHandle(h);
    }
}

void cfg_load(void)
{
    char buf[XP_MAX_PATH];

    choose_ini();
    cfg_defaults();

    GetPrivateProfileStringA("device", "alias", g_cfg.alias, buf, sizeof(buf), g_inipath);
    if (buf[0]) xp_strncpy(g_cfg.alias, buf, sizeof(g_cfg.alias) - 1);

    g_cfg.port = GetPrivateProfileIntA("device", "port", XP_PORT_DEFAULT, g_inipath);
    if (g_cfg.port <= 0 || g_cfg.port > 65535) g_cfg.port = XP_PORT_DEFAULT;

    GetPrivateProfileStringA("device", "fingerprint", g_cfg.fingerprint, buf, sizeof(buf), g_inipath);
    if (xp_strlen(buf) < 16) {
        xp_make_fingerprint(g_cfg.fingerprint, sizeof(g_cfg.fingerprint));
    } else {
        xp_strncpy(g_cfg.fingerprint, buf, sizeof(g_cfg.fingerprint) - 1);
    }

    g_cfg.tls = GetPrivateProfileIntA("device", "tls", 1, g_inipath);
    g_cfg.autoAccept = GetPrivateProfileIntA("device", "auto_accept", 0, g_inipath);

    GetPrivateProfileStringA("device", "pin", "", buf, sizeof(buf), g_inipath);
    xp_trim(buf);
    if (xp_strlen(buf) > 8) buf[8] = 0;      /* PIN 只留 8 位，够用且好输 */
    xp_strncpy(g_cfg.pin, buf, sizeof(g_cfg.pin) - 1);

    g_cfg.tray = GetPrivateProfileIntA("device", "tray", 1, g_inipath);
    g_cfg.autostart = GetPrivateProfileIntA("device", "autostart", 0, g_inipath);
    g_cfg.sound = GetPrivateProfileIntA("device", "sound", 1, g_inipath);

    GetPrivateProfileStringA("device", "trusted", "", g_cfg.trusted,
                             sizeof(g_cfg.trusted), g_inipath);

    GetPrivateProfileStringA("device", "lang", g_cfg.lang, buf, sizeof(buf), g_inipath);

    g_cfg.simpleUi = GetPrivateProfileIntA("device", "simple_ui", 0, g_inipath);
    if (!buf[0]) xp_strcpy(g_cfg.lang, "auto");
    else xp_strncpy(g_cfg.lang, buf, sizeof(g_cfg.lang) - 1);
    lang_set(lang_parse(g_cfg.lang));      /* 之后所有 TR() 都按这个语言 */

    GetPrivateProfileStringA("device", "save_dir", g_cfg.saveDir, buf, sizeof(buf), g_inipath);
    if (buf[0]) {
        xp_strncpy(g_cfg.saveDir, buf, sizeof(g_cfg.saveDir) - 1);
        ensure_dir(g_cfg.saveDir);
    }

    cfg_save();
}

void cfg_save(void)
{
    char buf[32];

    WritePrivateProfileStringA("device", "alias", g_cfg.alias, g_inipath);

    xp_itoa(g_cfg.port, buf);
    WritePrivateProfileStringA("device", "port", buf, g_inipath);
    WritePrivateProfileStringA("device", "fingerprint", g_cfg.fingerprint, g_inipath);

    xp_itoa(g_cfg.tls, buf);
    WritePrivateProfileStringA("device", "tls", buf, g_inipath);

    xp_itoa(g_cfg.autoAccept, buf);
    WritePrivateProfileStringA("device", "auto_accept", buf, g_inipath);

    WritePrivateProfileStringA("device", "pin", g_cfg.pin, g_inipath);

    xp_itoa(g_cfg.tray, buf);
    WritePrivateProfileStringA("device", "tray", buf, g_inipath);
    xp_itoa(g_cfg.autostart, buf);
    WritePrivateProfileStringA("device", "autostart", buf, g_inipath);
    xp_itoa(g_cfg.sound, buf);
    WritePrivateProfileStringA("device", "sound", buf, g_inipath);

    WritePrivateProfileStringA("device", "trusted", g_cfg.trusted, g_inipath);

    WritePrivateProfileStringA("device", "save_dir", g_cfg.saveDir, g_inipath);
    WritePrivateProfileStringA("device", "lang", g_cfg.lang, g_inipath);

    xp_itoa(g_cfg.simpleUi, buf);
    WritePrivateProfileStringA("device", "simple_ui", buf, g_inipath);

    WritePrivateProfileStringA("info", "version", XP_VERSION_STRING, g_inipath);
    WritePrivateProfileStringA("info", "build", XP_BUILD_STAMP, g_inipath);
}

/* ---------------------------------------------------------- 传输历史 --- */

/* 追加一行到程序目录 history.txt（制表符分隔，Excel/记事本都能直接看）。
 * 只记结果不记内容，出问题时用来对账；文件大了自己删掉即可。 */
void hist_add(const char *dir, const char *peer, const char *name,
              XP_U64 size, const char *result)
{
    char   path[XP_MAX_PATH];
    char   line[600];
    char   szs[32];
    SYSTEMTIME st;
    HANDLE h;
    DWORD  w = 0;

    xp_exe_dir(path, sizeof(path));
    xp_strcat(path, "\\history.txt");
    xp_size_str(size, szs);
    GetLocalTime(&st);
    xp_snprintf(line, sizeof(line),
                "%04d-%02d-%02d %02d:%02d:%02d\t%s\t%s\t%s\t%s\t%s\r\n",
                st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
                dir, peer && peer[0] ? peer : "-", name && name[0] ? name : "-",
                szs, result ? result : "-");
    h = CreateFileA(path, FILE_APPEND_DATA, FILE_SHARE_READ, NULL,
                    OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        WriteFile(h, line, (DWORD)xp_strlen(line), &w, NULL);
        CloseHandle(h);
    }
}

/* ------------------------------------------------------------ 开机自启 --- */
/* 写 HKCU\Software\Microsoft\Windows\CurrentVersion\Run。
 * advapi32 用动态加载：它虽然 Win95 就有，但这样导入表里能少一个 DLL，
 * 也避免个别精简版系统缺 advapi32 时连主程序都起不来。 */
#define XP_RUN_KEY "Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define XP_RUN_VAL "XPSend"

typedef LONG (WINAPI *PFN_REGSETVALUEA)(HKEY, LPCSTR, DWORD, LPCSTR, DWORD);

int autostart_get(void) { return g_cfg.autostart; }

void autostart_set(int on)
{
    HMODULE m;
    PFN_REGSETVALUEA p;
    char  exe[XP_MAX_PATH];
    char  val[XP_MAX_PATH + 16];

    g_cfg.autostart = on ? 1 : 0;

    m = LoadLibraryA("advapi32.dll");
    if (!m) return;
    p = (PFN_REGSETVALUEA)GetProcAddress(m, "RegSetValueA");
    if (p) {
        if (on) {
            GetModuleFileNameA(NULL, exe, sizeof(exe));
            /* 带 --min：开机时直接缩到托盘，不弹窗口挡路 */
            xp_snprintf(val, sizeof(val), "\"%s\" --min", exe);
            p(HKEY_CURRENT_USER, XP_RUN_KEY, REG_SZ, val, (DWORD)(xp_strlen(val) + 1));
        } else {
            /* 数据指针为 NULL 即删除该值 */
            p(HKEY_CURRENT_USER, XP_RUN_KEY, REG_SZ, NULL, 0);
        }
    }
    FreeLibrary(m);
}

/* ------------------------------------------------------------ 命令行 --- */

/* 优先写标准输出（便于脚本/管道取版本），无控制台时退到对话框 */
static void show_text(const char *msg, const char *title)
{
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD  w = 0;

    if (h && h != INVALID_HANDLE_VALUE && h != NULL) {
        if (WriteFile(h, msg, (DWORD)xp_strlen(msg), &w, NULL) && w > 0) return;
    }
    MessageBoxA(NULL, msg, title, MB_OK);
}

static void show_version(void)
{
    char   msg[640];
    int    n;

    /* 版本行是纯 ASCII，先拼；其余逐行按当前语言追加，
     * 这样多段文本不需要把整块都塞进一个格式化串里。 */
    xp_snprintf(msg, sizeof(msg), "%s %s (build %s)\r\n",
                XP_APP, XP_VERSION_STRING, XP_VERSION_STR4);
    xp_strcat(msg, TR("编译时间: "));
    xp_strcat(msg, XP_BUILD_STAMP);
    xp_strcat(msg, TR("  通道: "));
    xp_strcat(msg, XP_BUILD_CHANNEL);
    xp_strcat(msg, "\r\n");
    n = (int)xp_strlen(msg);
    xp_sprintf(msg + n, sizeof(msg) - n, TR("版本代码: %d\r\n\r\n"), XP_VERSION_CODE);
    xp_strcat(msg, TR("TLS 1.2（内置 mbedTLS，自签名证书）\r\n"));
    xp_strcat(msg, TR("LocalSend v2 协议文件传输\r\n"));
    xp_strcat(msg, TR("支持 Windows 95 / 98 / ME / NT4 / 2000 / XP / Vista / 7 / 8 / 10 / 11\r\n"));
    show_text(msg, XP_APP " - version");
}

static void show_help(void)
{
    char usage[1600];

    xp_snprintf(usage, sizeof(usage), "%s", xp_caption(" - LocalSend v2 兼容的局域网文件传输\r\n\r\n"));
    xp_strcat(usage, TR("图形界面:\r\n"));
    xp_strcat(usage, TR("  xpsend.exe                       启动主窗口（自动开始监听）\r\n\r\n"));
    xp_strcat(usage, TR("命令行:\r\n"));
    xp_strcat(usage, TR("  xpsend.exe --version             显示版本号与构建时间\r\n"));
    xp_strcat(usage, TR("  xpsend.exe --send <IP[:端口]> <文件...>\r\n"));
    xp_strcat(usage, TR("                                   直接发送文件，退出码 0=成功 3=失败\r\n"));
    xp_strcat(usage, TR("  xpsend.exe --serve               无界面常驻接收（可配合计划任务）\r\n"));
    xp_strcat(usage, TR("  xpsend.exe --min                 启动后最小化（开机自启用）\r\n"));
    xp_strcat(usage, TR("  可选参数: --port <端口>  --save <目录>  --log <日志文件>\r\n"));
    xp_strcat(usage, "            --pin <PIN>  --autoaccept\r\n\r\n");
    xp_strcat(usage, TR("默认端口 53317，配置文件 xpsend.ini 位于程序目录。\r\n"));
    xp_strcat(usage, TR("浏览器下载：程序里“文件 - 共享队列为下载链接”，对方用浏览器打开即可取文件。\r\n"));
    show_text(usage, xp_caption(" - 帮助"));
}

static int has_arg(const char *cmdline, const char *arg)
{
    const char *p = cmdline;
    while ((p = xp_strstr(p, arg)) != NULL) {
        char before = (p == cmdline) ? ' ' : p[-1];
        char after = p[xp_strlen(arg)];
        if ((before == ' ' || before == '\t' || before == '"' || before == '/')
            && (after == 0 || after == ' ' || after == '\t' || after == '\"')) {
            return 1;
        }
        p += xp_strlen(arg);
    }
    return 0;
}

static const char *arg_value(const char *cmdline, const char *arg, char *out, int cap)
{
    const char *p = xp_strstr(cmdline, arg);
    int i = 0;
    out[0] = 0;
    if (!p) return out;
    p += xp_strlen(arg);
    while (*p == ' ' || *p == '\t' || *p == '=' || *p == '\"') p++;
    while (*p && *p != ' ' && *p != '\t' && *p != '\"' && i < cap - 1) out[i++] = *p++;
    out[i] = 0;
    return out;
}

/* --------------------------------------------------------------- 入口 --- */

/* 按空格切分命令行，支持双引号；程序名本身丢弃 */
static int split_args(const char *cmd, char **av, int max)
{
    int n = 0;
    char buf[1024];
    int bi = 0;
    int inq = 0;

    while (*cmd) {
        char c = *cmd++;
        if (c == '"') { inq = !inq; continue; }
        if (!inq && (c == ' ' || c == '\t')) {
            if (bi > 0) {
                buf[bi] = 0;
                if (n < max) {
                    char *p = (char *)xp_alloc((unsigned int)bi + 1);
                    if (p) { memcpy(p, buf, (unsigned int)bi + 1); av[n++] = p; }
                }
                bi = 0;
            }
            continue;
        }
        if (bi < (int)sizeof(buf) - 1) buf[bi++] = c;
    }
    if (bi > 0 && n < max) {
        buf[bi] = 0;
        {
            char *p = (char *)xp_alloc((unsigned int)bi + 1);
            if (p) { memcpy(p, buf, (unsigned int)bi + 1); av[n++] = p; }
        }
    }
    return n;
}

static int arg_is(const char *a, const char *name)
{
    return xp_stricmp(a, name) == 0;
}

void __cdecl XPEntry(void)
{
    const char *cmd = GetCommandLineA();
    STARTUPINFOA si;
    char  tmp[XP_MAX_PATH];
    char *av[80];
    int   ac, i;
    char  target[80];
    char *files[XP_MAX_FILES];
    int   nfiles = 0;
    int   cli_send = 0;
    int   cli_serve = 0;
    int   cli_share = 0;
    int   want_version = 0;
    int   opt_port = 0;
    char  opt_save[XP_MAX_PATH];
    char  opt_log[XP_MAX_PATH];
    int   opt_auto = -1;
    int   want_min = 0;

    g_inst = GetModuleHandleA(NULL);

    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    GetStartupInfoA(&si);

    target[0] = 0;
    opt_save[0] = 0;
    opt_log[0] = 0;

    ac = split_args(cmd, av, 80);
    for (i = 1; i < ac; i++) {
        if (arg_is(av[i], "-version") || arg_is(av[i], "--version") || arg_is(av[i], "/version")
            || arg_is(av[i], "-v") || arg_is(av[i], "/v")) {
            want_version = 1;
        } else if (arg_is(av[i], "-h") || arg_is(av[i], "--help") || arg_is(av[i], "/?")
                   || arg_is(av[i], "/help")) {
            want_version = 2;
        } else if (arg_is(av[i], "--port") || arg_is(av[i], "/port") || arg_is(av[i], "-port")) {
            if (i + 1 < ac) { opt_port = xp_atoi(av[++i]); }
        } else if (arg_is(av[i], "--save") || arg_is(av[i], "/save")) {
            if (i + 1 < ac) xp_strncpy(opt_save, av[++i], sizeof(opt_save) - 1);
        } else if (arg_is(av[i], "--log")) {
            if (i + 1 < ac) xp_strncpy(opt_log, av[++i], sizeof(opt_log) - 1);
        } else if (arg_is(av[i], "--serve")) {
            cli_serve = 1;
        } else if (arg_is(av[i], "--min")) {
            want_min = 1;
        } else if (arg_is(av[i], "--pin")) {
            if (i + 1 < ac) xp_strncpy(g_cli_pin, av[++i], sizeof(g_cli_pin) - 1);
        } else if (arg_is(av[i], "--autoaccept")) {
            opt_auto = 1;
        } else if (arg_is(av[i], "--send")) {
            cli_send = 1;
            if (i + 1 < ac) xp_strncpy(target, av[++i], sizeof(target) - 1);
            while (i + 1 < ac && nfiles < XP_MAX_FILES) {
                if (av[i + 1][0] == '-' && av[i + 1][1] == '-') break;
                files[nfiles++] = av[++i];
            }
        } else if (arg_is(av[i], "--share")) {
            /* 无界面共享：起服务并把这些文件挂成下载链接 */
            cli_serve = 1;
            cli_share = 1;
            while (i + 1 < ac && nfiles < XP_MAX_FILES) {
                if (av[i + 1][0] == '-' && av[i + 1][1] == '-') break;
                files[nfiles++] = av[++i];
            }
        }
    }

    if (want_version == 2) {
        show_help();
        ExitProcess(0);
    }
    if (want_version) {
        show_version();
        ExitProcess(0);
    }

    if (!cli_send && !cli_serve) InitCommonControls();
    cfg_load();

    if (opt_port > 0 && opt_port < 65536) g_cfg.port = opt_port;
    if (opt_save[0]) {
        xp_strncpy(g_cfg.saveDir, opt_save, sizeof(g_cfg.saveDir) - 1);
        ensure_dir(g_cfg.saveDir);
    }
    if (opt_auto == 1) g_cfg.autoAccept = 1;

    /* 命令行模式：日志写文件 */
    if (cli_send || cli_serve) {
        if (!opt_log[0]) {
            xp_exe_dir(tmp, sizeof(tmp));
            xp_snprintf(opt_log, sizeof(opt_log), "%s\\xpsend-cli.log", tmp);
        }
        cli_log_open(opt_log);
    }

    /* TLS：启动时初始化一次。失败就降级为明文，并在 /info 里如实声明 http */
    if (g_cfg.tls) {
        if (!tls_init()) {
            g_cfg.tls = 0;
            xp_log(TR("TLS 初始化失败，降级为明文 HTTP"));
        } else {
            char fp[72];
            /* 协议规定 HTTPS 下的 fingerprint 必须是证书 SHA-256，
             * 官方客户端拿它区分设备、过滤“发现自己”，也用于记住设备 */
            if (tls_cert_fingerprint(fp, sizeof(fp))) {
                xp_strncpy(g_cfg.fingerprint, fp, sizeof(g_cfg.fingerprint) - 1);
                cfg_save();
            }
            xp_log(TR("TLS 已启用（%s，证书链不校验，仅加密链路）"), tls_cert_source());
        }
    }

    if (!net_init()) {
        MessageBoxA(NULL,
            TR("无法初始化 Winsock（wsock32.dll）。\r\n\r\n" "Windows 95 需要安装 TCP/IP 协议栈；\r\n" "若已安装仍报错，请检查系统目录下的 wsock32.dll 是否完整。"),
            XP_APP, MB_OK);
        ExitProcess(1);
    }

    if (cli_serve) {
        xp_log(TR("%s %s (serve) 构建 %s"), XP_APP, XP_VERSION_STRING, XP_BUILD_STAMP);
        if (!http_srv_start(NULL)) {
            xp_log(TR("监听端口 %d 失败"), g_cfg.port);
            ExitProcess(4);
        }
        udp_start(NULL);
        xp_log(TR("服务已就绪，端口 %d，保存目录 %s"), g_cfg.port, g_cfg.saveDir);

        if (cli_share) {
            char ips[256], url[320];
            int  k, nadded = 0;
            for (k = 0; k < nfiles; k++) {
                DWORD attr = GetFileAttributesA(files[k]);
                if (attr != 0xFFFFFFFF && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
                    nadded += xfer_add_dir(files[k]);
                } else if (xfer_add_file(files[k], XF_SEND) >= 0) {
                    nadded++;
                }
            }
            if (share_begin_from_queue() > 0) {
                net_local_ip_list(ips, sizeof(ips));
                {
                    char *sp = xp_strchr(ips, ' ');
                    if (sp) *sp = 0;
                }
                xp_sprintf(url, sizeof(url), "http://%s:%d/", ips, g_cfg.port);
                xp_log(TR("共享 %d 个文件：%s"), nadded, url);
                /* 同时打到标准输出，方便脚本取链接 */
                {
                    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
                    DWORD  w = 0;
                    char   line[400];
                    xp_snprintf(line, sizeof(line), "%s\r\n", url);
                    if (h && h != INVALID_HANDLE_VALUE && h != NULL)
                        WriteFile(h, line, (DWORD)xp_strlen(line), &w, NULL);
                }
            } else {
                xp_log(TR("没有可共享的文件"));
            }
        }

        for (;;) Sleep(500);
    }

    if (cli_send) {
        int sent;
        xp_log(TR("%s %s (CLI) 构建 %s"), XP_APP, XP_VERSION_STRING, XP_BUILD_STAMP);
        if (nfiles == 0 || !target[0]) {
            xp_log(TR("用法: xpsend.exe --send <ip[:port]> <文件...> [--save 目录] [--log 日志]"));
            ExitProcess(2);
        }
        sent = xfer_cli_send(target, files, nfiles);
        net_shutdown();
        if (g_clilog) CloseHandle(g_clilog);
        ExitProcess(sent > 0 ? 0 : 3);
    }

    xp_log(TR("%s %s 启动，构建 %s"), XP_APP, XP_VERSION_STRING, XP_BUILD_STAMP);
    xp_log(TR("保存目录: %s"), g_cfg.saveDir);

    ui_run(g_inst, want_min ? SW_SHOWMINNOACTIVE
                            : ((si.dwFlags & STARTF_USESHOWWINDOW) ? si.wShowWindow
                                                                    : SW_SHOWNORMAL));

    net_shutdown();
    ExitProcess(0);
}
