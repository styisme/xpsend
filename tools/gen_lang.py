#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
生成 src/xplang.c 的翻译表，并检查源码里所有 TR("…") 都有英文。
用法：
    python3 tools/gen_lang.py            # 生成 xplang.c 并检查覆盖率
    python3 tools/gen_lang.py --check    # 只检查，不写文件

约定：中文串是查表的 key（源码里 中文原文 原样写），英文是 value。
漏翻的串会在英文界面回落到中文，所以这里把漏项直接报错。
"""
import re
import sys
import glob
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

T = {
# ---- 列表 / 设备 ----
"(未命名)": "(unnamed)",
"(文件)": "(file)",
"→ 发": "-> send",
"← 收": "<- recv",
"设备：%d": "Devices: %d",
"%u秒": "%us",
"%u分%u秒": "%um%us",
"%u时%u分": "%uh%um",
"发现设备 %s (%s:%d, %s)": "Found device %s (%s:%d, %s)",
# ---- 面板 ----
"本机": "This PC",
"附近设备": "Nearby devices",
"传输": "Transfers",
"日志": "Log",
"名称:": "Name:",
"端口:": "Port:",
"自动接收": "Auto accept",
"保存:": "Save:",
"浏览...": "Browse...",
"开机自启": "Auto start",
"最小化到托盘": "Minimize to tray",
"名称": "Name",
"地址": "Address",
"协议": "Protocol",
"型号": "Model",
"方向": "Dir",
"文件": "File",
"大小": "Size",
"进度": "Progress",
"速率": "Speed",
"剩余": "Left",
"状态": "Status",
"添加文件": "Add file",
"添加目录": "Add folder",
"清空": "Clear",
"发送": "Send",
"选择接收文件的保存目录": "Choose download folder",
"保存目录改为 %s": "Save dir: %s",
"开机自启：%s": "Auto start: %s",
"开": "on",
"关": "off",
"PIN 已%s": "PIN %s",
"启用": "enabled",
"拖入 %d 个项目": "%d items dropped",
# ---- 菜单 ----
"添加文件...": "Add file...",
"添加文件夹...": "Add folder...",
"共享队列为下载链接": "Share queue as download links",
"停止共享": "Stop sharing",
"传输历史": "Transfer history",
"刷新设备\tF5": "Refresh devices\tF5",
"手动添加 IP...": "Add IP manually...",
"信任选中设备": "Trust selected device",
"取消信任": "Remove trust",
"显示本机二维码...": "Show local QR code...",
"取消发送": "Cancel send",
"打开配置文件": "Open config file",
"关于 XPSend...": "About XPSend...",
"设备": "Device",
"帮助": "Help",
"退出": "Exit",
"显示主窗口": "Show main window",
"停止服务": "Stop service",
"启动服务": "Start service",
"服务运行中 - %s:%d": "Running - %s:%d",
"服务已停止": "Service stopped",
# ---- 对话框 ----
"请先填写本机名称。": "Please enter a device name first.",
"端口被占用或网络初始化失败。": "Port in use or network init failed.",
"服务已启动，端口 %d": "Service started on port %d",
"加入队列 %d 个文件": "Added %d files",
"选择要发送的文件夹": "Choose folder to send",
"已加入目录下 %d 个文件": "Added %d files from folder",
"已有传输任务在运行。": "A transfer is already running.",
"队列里没有待发送的文件。": "Queue is empty.",
"请先在设备列表里选中接收方。": "Select a receiver in the device list first.",
"正在发送...": "Sending...",
"无法启动发送线程。": "Cannot start send thread.",
"对方 IP 地址：": "Peer IP:",
"确定": "OK",
"取消": "Cancel",
"手动添加设备": "Add device",
"手动探测 %s:%d": "Probe %s:%d",
"正在探测对方...": "Probing...",
"构建：": "Build: ",
"架构：%s\r\n\r\n": "Arch: %s\r\n\r\n",
"LocalSend v2.2 兼容的文件互传工具\r\n": "LocalSend v2.2 compatible file transfer\r\n",
"支持 Windows 95 / 98 / ME / NT4 / 2000 / XP / Vista / 7 / 8 / 10 / 11\r\n": "Supports Windows 95 / 98 / ME / NT4 / 2000 / XP / Vista / 7 / 8 / 10 / 11\r\n",
"支持 Windows 95 / 98 / ME / NT4 / 2000 / XP / Vista / 7 / 8 / 10 / 11\r\n\r\n": "Supports Windows 95 / 98 / ME / NT4 / 2000 / XP / Vista / 7 / 8 / 10 / 11\r\n\r\n",
"端口：%d    协议：%s\r\n": "Port: %d    Protocol: %s\r\n",
"TLS：%s\r\n": "TLS: %s\r\n",
"PIN：%s\r\n": "PIN: %s\r\n",
"保存目录：%s\r\n": "Save dir: %s\r\n",
"配置文件：%s\r\n": "Config file: %s\r\n",
"设备指纹：%s": "Fingerprint: %s",
"不可用": "Unavailable",
"关闭": "Close",
"未设置": "Not set",
" - 关于": " - About",
" - 帮助": " - Help",
"托盘图标创建失败（不影响传输）": "Tray icon creation failed (transfer unaffected)",
# ---- 接收确认提示框 ----
"来自 ": "From ",
" 的传输请求：\r\n\r\n": " wants to send:\r\n\r\n",
"  · ": "  - ",
"  ... 共 %d 个文件\r\n": "   ... %d files total\r\n",
"\r\n总计：": "\r\nTotal: ",
"\r\n\r\n是否接收？": "\r\n\r\nAccept?",
" - 接收确认": " - Accept",
# ---- PIN / 二维码 ----
"对方要求 PIN 配对，请输入：": "Peer requests PIN pairing, enter:",
"PIN 配对": "PIN pairing",
"本机地址": "Local address",
"本机地址二维码": "Local address QR code",
"用手机扫一下，打开本机的分享页": "Scan to open this machine's share page",
# ---- 共享下载 ----
"发送队列里没有可共享的文件。\r\n\r\n": "No shareable files in the send queue.\r\n\r\n",
"先“添加文件/文件夹”，再共享；对方用浏览器打开链接就能下载。":
    "Add files/folders first, then share; the peer downloads through a browser.",
"已共享 %d 个文件。\r\n\r\n": "Sharing %d files.\r\n\r\n",
"让对方用浏览器打开：\r\n%s\r\n\r\n": "Open in a browser:\r\n%s\r\n\r\n",
"链接已复制到剪贴板。\r\n": "Link copied to clipboard.\r\n",
"结束后用“文件 - 停止共享”关掉。": "Use File - Stop sharing to end it.",
"（对方会先被要求输入本机 PIN）\r\n\r\n": "(the peer will be asked for this machine's PIN first)\r\n\r\n",
"开始共享 %d 个文件：%s": "Start sharing %d files: %s",
" - 共享下载": " - Share for download",
"当前没有共享中的文件。": "Nothing is being shared.",
"已停止共享": "Sharing stopped",
"共享已停止。": "Sharing stopped.",
"还没有传输记录。": "No transfer history yet.",
# ---- 信任设备 ----
"请先在设备列表里选中一个设备。": "Select a device in the list first.",
"该设备没有上报指纹（对方可能是老版本），无法加入信任列表。":
    "This device reports no fingerprint (maybe an old version); cannot trust it.",
"%s信任设备 %s（当前共 %d 台）": "%s device %s (%d total)",
"已添加": "added",
"已移除": "removed",
"已把 %s 加入信任列表。\r\n\r\n": "Added %s to trusted devices.\r\n\r\n",
"以后它发来的文件会直接接收，不再弹确认框。\r\n":
    "Its transfers will be accepted automatically.\r\n",
"指纹：%s": "Fingerprint: %s",
"已从信任列表移除。": "Removed from trusted devices.",
# ---- 关于框 ----
"编译时间: ": "Build time: ",
"  通道: ": "  Channel: ",
"版本代码: %d\r\n\r\n": "Build code: %d\r\n\r\n",
"TLS 1.2（内置 mbedTLS，自签名证书）\r\n": "TLS 1.2 (built-in mbedTLS, self-signed)\r\n",
"LocalSend v2 协议文件传输\r\n": "LocalSend v1 + v2 protocol transfer\r\n",
# ---- 命令行帮助 ----
" - LocalSend v2 兼容的局域网文件传输\r\n\r\n":
    " - LocalSend v1/v2 compatible LAN file transfer\r\n\r\n",
"图形界面:\r\n": "GUI:\r\n",
"  xpsend.exe                       启动主窗口（自动开始监听）\r\n\r\n":
    "  xpsend.exe                       start main window (listens automatically)\r\n\r\n",
"命令行:\r\n": "Command line:\r\n",
"  xpsend.exe --version             显示版本号与构建时间\r\n":
    "  xpsend.exe --version             show version and build time\r\n",
"  xpsend.exe --send <IP[:端口]> <文件...>\r\n":
    "  xpsend.exe --send <IP[:port]> <files...>\r\n",
"                                   直接发送文件，退出码 0=成功 3=失败\r\n":
    "                                   send files now, exit code 0=ok 3=fail\r\n",
"  xpsend.exe --serve               无界面常驻接收（可配合计划任务）\r\n":
    "  xpsend.exe --serve               headless receiver (for scheduled tasks)\r\n",
"  xpsend.exe --min                 启动后最小化（开机自启用）\r\n":
    "  xpsend.exe --min                 start minimized (for auto start)\r\n",
"  可选参数: --port <端口>  --save <目录>  --log <日志文件>\r\n":
    "  Options: --port <port>  --save <dir>  --log <file>\r\n",
"默认端口 53317，配置文件 xpsend.ini 位于程序目录。\r\n":
    "Default port 53317, config file xpsend.ini sits next to the exe.\r\n",
"浏览器下载：程序里“文件 - 共享队列为下载链接”，对方用浏览器打开即可取文件。\r\n":
    "Browser download: File - Share queue as download links, then open the URL.\r\n",
"用法: xpsend.exe --send <ip[:port]> <文件...> [--save 目录] [--log 日志]":
    "Usage: xpsend.exe --send <ip[:port]> <files...> [--save dir] [--log file]",
# ---- CLI 日志 ----
"TLS 初始化失败，降级为明文 HTTP": "TLS init failed, falling back to plain HTTP",
"TLS 已启用（%s，证书链不校验，仅加密链路）":
    "TLS enabled (%s, chain not verified, link encrypted)",
"无法初始化 Winsock（wsock32.dll）。\r\n\r\n": "Cannot init Winsock (wsock32.dll).\r\n\r\n",
"Windows 95 需要安装 TCP/IP 协议栈；\r\n": "Windows 95 needs a TCP/IP stack installed;\r\n",
"若已安装仍报错，请检查系统目录下的 wsock32.dll 是否完整。":
    "if it is installed, check wsock32.dll in the system directory.",
"%s %s (serve) 构建 %s": "%s %s (serve) build %s",
"监听端口 %d 失败": "Listening on port %d failed",
"服务已就绪，端口 %d，保存目录 %s": "Service ready, port %d, save dir %s",
"共享 %d 个文件：%s": "Sharing %d files: %s",
"没有可共享的文件": "No shareable files",
"%s %s (CLI) 构建 %s": "%s %s (CLI) build %s",
"%s %s 启动，构建 %s": "%s %s started, build %s",
"保存目录: %s": "Save dir: %s",
# ---- HTTP 服务端 ----
"拒绝 %s：PIN 不正确（401）": "Rejected %s: wrong PIN (401)",
"信任设备 %s 自动接收 %d 个文件": "Trusted device %s auto-accepts %d files",
"自动接收来自 %s 的 %d 个文件": "Auto-accepting %d files from %s",
"等待中": "Waiting",
"已接受来自 %s 的 %d 个文件，会话 %s": "Accepted %d files from %s, session %s",
"无法创建文件": "Cannot create file",
"接收中": "Receiving",
"校验失败: %s（sha256 不一致，已删除）": "Checksum failed: %s (sha256 mismatch, deleted)",
"校验失败": "Checksum failed",
"收": "RX",
"已完成": "Done",
"接收中断": "Receive interrupted",
"接收完成: %s (%d 字节)": "Received: %s (%d bytes)",
"成功": "OK",
"接收失败: %s": "Receive failed: %s",
"失败": "Failed",
"对端请求显示窗口": "Peer asked to show window",
"已取消": "Cancelled",
"拒绝下载清单：PIN 不正确（401）": "Download list denied: wrong PIN (401)",
"下载 %s %s (%s)": "Download %s %s (%s)",
"完成": "Done",
"中断": "Interrupted",
"TLS 握手失败，断开 %s": "TLS handshake failed, dropping %s",
"已连接 %s:%d": "Connected %s:%d",
"无法连接到 %s:%d（对方未运行或非 LocalSend 服务）":
    "Cannot connect to %s:%d (peer not running or not a LocalSend service)",
# ---- TLS ----
"内嵌证书": "built-in cert",
"用户证书": "user cert",
"TLS: 随机数发生器初始化失败 (-0x%04X)": "TLS: RNG init failed (-0x%04X)",
"TLS: 证书/私钥加载失败，退回明文 HTTP":
    "TLS: cert/key load failed, falling back to plain HTTP",
"TLS: 服务端配置失败 (-0x%04X)": "TLS: server config failed (-0x%04X)",
"TLS: 服务端证书绑定失败": "TLS: server cert bind failed",
"TLS: 客户端配置失败 (-0x%04X)": "TLS: client config failed (-0x%04X)",
"TLS 握手超时": "TLS handshake timeout",
"TLS 握手失败: -0x%04X": "TLS handshake failed: -0x%04X",
# ---- 发送端 ----
"待发送": "Queued",
"开始向 %s:%d 发送 %d 个文件（%s）": "Sending %d files to %s:%d (%s)",
"v1 老协议": "v1 legacy",
"v2 协议": "v2",
"无法连接": "Connect failed",
"连接 %s 失败": "Connect to %s failed",
"对端不支持 v2 端点，改用 v1 老协议重试":
    "Peer lacks v2 endpoints, retrying with v1",
"对端要求 PIN 配对（401）": "Peer requires PIN pairing (401)",
"PIN 错误/未提供": "PIN wrong/missing",
"PIN 不正确，传输取消": "Wrong PIN, transfer cancelled",
"对方拒绝": "Rejected by peer",
"对方拒绝接收 (403)": "Peer refused (403)",
"协商失败": "Negotiation failed",
"%s 失败 code=%d": "%s failed code=%d",
"会话无效": "Invalid session",
"发送中": "Sending",
"连接中断": "Connection lost",
"已发送: %s": "Sent: %s",
"发": "TX",
"发送失败": "Send failed",
"发送失败: %s": "Send failed: %s",
"发送任务结束": "Send task finished",
"目标 %s:%d，共 %d 个文件": "Target %s:%d, %d files",
"连接失败": "Connect failed",
"对方要求 PIN 配对：请在命令后加 --pin <PIN>":
    "Peer requires PIN: add --pin <PIN>",
"对方拒绝接收": "Peer refused",
"%s 失败，HTTP 状态 %d": "%s failed, HTTP %d",
"对方未返回会话号": "Peer returned no session id",
"上传 %s 时连接中断": "Connection lost while uploading %s",
"已发送 %s": "Sent %s",
"发送失败 %s": "Send failed %s",
"完成：%d/%d": "Done: %d/%d",

# ---- 合并后的整块文本（源码里原本是多段字面量拼接，TR 只能包一层）----
"构建：%s\r\n架构：%s\r\n\r\nLocalSend v2.2 兼容的文件互传工具\r\n支持 Windows 95 / 98 / ME / NT4 / 2000 / XP / Vista / 7 / 8 / 10 / 11\r\n\r\n端口：%d    协议：%s\r\nTLS：%s\r\nPIN：%s\r\n保存目录：%s\r\n配置文件：%s\r\n设备指纹：%s":
    "Build: %s\r\nArch: %s\r\n\r\nLocalSend v2.2 compatible file transfer\r\nSupports Windows 95 / 98 / ME / NT4 / 2000 / XP / Vista / 7 / 8 / 10 / 11\r\n\r\nPort: %d    Protocol: %s\r\nTLS: %s\r\nPIN: %s\r\nSave dir: %s\r\nConfig file: %s\r\nFingerprint: %s",
"发送队列里没有可共享的文件。\r\n\r\n先“添加文件/文件夹”，再共享；对方用浏览器打开链接就能下载。":
    "No shareable files in the send queue.\r\n\r\nAdd files/folders first, then share; the peer downloads through a browser.",
"已共享 %d 个文件。\r\n\r\n让对方用浏览器打开：\r\n%s\r\n\r\n%s链接已复制到剪贴板。\r\n结束后用“文件 - 停止共享”关掉。":
    "Sharing %d files.\r\n\r\nOpen in a browser:\r\n%s\r\n\r\n%sLink copied to clipboard.\r\nUse File - Stop sharing to end it.",
"已把 %s 加入信任列表。\r\n\r\n以后它发来的文件会直接接收，不再弹确认框。\r\n指纹：%s":
    "Added %s to trusted devices.\r\n\r\nIts transfers will be accepted automatically.\r\nFingerprint: %s",
}

# ---- 补充条目（dict 尾部若有格式差异，统一放这里最省事）----
T.update({
# 简易模式（仿 LocalSend 三页签）
"接收": "Receive",
"设置": "Settings",
"未在接收": "Not receiving",
"正在接收：%s": "Receiving: %s",
"接收完成：%s": "Received: %s",
"服务已停止，点“启动服务”开始接收": "Service stopped - click Start service to receive",
"%s  ·  端口 %d\r\n保存到 %s": "%s  ·  port %d\r\nSaving to %s",
"附近的设备（选中后点发送，或直接双击）":
    "Nearby devices (select one and hit Send, or double-click)",
"待发送文件": "Files to send",
"把文件拖进窗口，或点“添加文件”": "Drag files into the window, or click Add file",
"刷新": "Refresh",
"添加 IP": "Add IP",
"打开接收目录": "Open folder",
"关于": "About",
"打开配置文件": "Open config",
"本机二维码": "QR code",
"简易模式（取消勾选回到经典布局）": "Simple mode (uncheck for classic layout)",
"简易模式（仿 LocalSend 布局）": "Simple mode (LocalSend-style layout)",
"XPSend %s，与 LocalSend %s 协议互通。\r\n手机或电脑装官方 LocalSend 即可自动发现本机；\r\n勾上“最小化到托盘”，关窗口后仍会在后台收文件。":
    "XPSend %s, wire-compatible with LocalSend %s.\r\nOfficial LocalSend apps find this PC automatically;\r\ntick \"Minimize to tray\" to keep receiving after closing.",
"无法初始化 Winsock（wsock32.dll）。\r\n\r\nWindows 95 需要安装 TCP/IP 协议栈；\r\n若已安装仍报错，请检查系统目录下的 wsock32.dll 是否完整。":
    "Cannot init Winsock (wsock32.dll).\r\n\r\nWindows 95 needs a TCP/IP stack installed;\r\nif it is installed, check wsock32.dll in the system directory.",
})


def cstr(s):
    """把 Python 字符串转成 C 字符串字面量（只保留 ASCII 可打印 + 中文原样）。"""
    out = []
    for ch in s:
        if ch == '\\':
            out.append('\\\\')
        elif ch == '"':
            out.append('\\"')
        elif ch == '\r':
            out.append('\\r')
        elif ch == '\n':
            out.append('\\n')
        elif ch == '\t':
            out.append('\\t')
        else:
            out.append(ch)
    return '"' + ''.join(out) + '"'


def collect():
    """收集源码里所有 TR("…") 的字面量（key）。"""
    keys = []
    for fn in sorted(glob.glob(os.path.join(ROOT, 'src', '*.c'))):
        src = open(fn, encoding='utf-8').read()
        for m in re.finditer(r'TR\(((?:"(?:[^"\\]|\\.)*"\s*)+)\)', src):
            # TR("a" "b") 这种多段字面量要先拼起来再查表
            k = ''.join(re.findall(r'"((?:[^"\\]|\\.)*)"', m.group(1)))
            # 还原 C 转义，便于和 Python 表比对
            k = k.replace('\\r', '\r').replace('\\n', '\n').replace('\\t', '\t')
            k = k.replace('\\"', '"').replace('\\\\', '\\')
            if k not in keys:
                keys.append(k)
    return keys


def main():
    keys = collect()
    missing = [k for k in keys if k not in T]
    unused = [k for k in T if k not in keys]
    print('源码 TR 串: %d，已翻译: %d，缺: %d，多余: %d'
          % (len(keys), len(keys) - len(missing), len(missing), len(unused)))
    if missing:
        for k in missing[:40]:
            print('  缺:', repr(k))
    if unused:
        for k in unused[:40]:
            print('  多余:', repr(k))
    if '--check' in sys.argv:
        return 0 if not missing else 1

    # 按 key 长度倒序排，避免短串先命中（这里用 strcmp 精确匹配，排序只为可读性）
    entries = ['    {%s, %s},' % (cstr(k), cstr(T[k])) for k in keys if k in T]

    body = '''/* xplang.c —— 界面多语言（不花任何内存分配，纯静态表）
 *
 * 设计：源码里的中文串本身就是查表的 key，英文是 value。
 *   1. 表用 xp_strcmp 精确匹配，命中就返回英文，没命中回落到中文原文；
 *   2. 语言在 xpsend.ini 的 [device] lang 里，取 auto/zh/en；
 *   3. auto 时看系统 UI 语言：中文系统用中文，其他一律英文
 *      （GBK 编码的 EXE 在英文系统里中文会显示成方块，所以默认给英文）；
 *   4. 全部为静态数据，Win95 也不需要 CRT。
 */
#include <windows.h>
#include "xpsend.h"
#include "xplang.h"

static int g_lang = XP_LANG_ZH;

/* ---------------------------------------------------------- 语言探测 --- */

/* 取系统界面语言；9x 没有 GetUserDefaultUILanguage，退回 GetSystemDefaultLangID */
static int lang_detect(void)
{
    HMODULE k = GetModuleHandleA("kernel32.dll");
    LANGID  id = 0;

    if (k) {
        typedef LANGID (WINAPI *PFN_GETUILANG)(void);
        PFN_GETUILANG p = (PFN_GETUILANG)GetProcAddress(k, "GetUserDefaultUILanguage");
        if (p) id = p();
    }
    if (id == 0) id = GetSystemDefaultLangID();

    /* 主语言 ID 0x04 = 中文（简繁都算） */
    if ((id & 0x00FF) == 0x04) return XP_LANG_ZH;
    return XP_LANG_EN;
}

/* -------------------------------------------------------------- 表 --- */

typedef struct {
    const char *zh;
    const char *en;
} LANGENT;

static const LANGENT g_tab[] = {
@@ENTRIES@@
    { 0, 0 }
};

/* ---------------------------------------------------------- 对外接口 --- */

int lang_get(void) { return g_lang; }

void lang_set(int lang) { g_lang = (lang == XP_LANG_EN) ? XP_LANG_EN : XP_LANG_ZH; }

const char *lang_code(void) { return (g_lang == XP_LANG_EN) ? "en" : "zh"; }

/* "zh"/"zh-cn"→中文，"en"/"en-us"→英文，空/auto/未知→按系统探测 */
int lang_parse(const char *s)
{
    if (!s || !s[0]) return lang_detect();
    if (s[0] == 'z' || s[0] == 'Z') return XP_LANG_ZH;
    if (s[0] == 'e' || s[0] == 'E') return XP_LANG_EN;
    return lang_detect();
}

/* 拼窗口标题："XPSend" + 已翻译的后缀。
 * 静态轮转缓冲，调用后立刻使用即可（不分配内存，95 也能用）。 */
const char *xp_caption(const char *zh)
{
    static char buf[2][96];
    static int  which = 0;
    char *b = buf[which];

    which ^= 1;
    xp_snprintf(b, sizeof(buf[0]), "%s%s", XP_APP, TR(zh));
    return b;
}

/* 查表；英文模式下命中返回英文，否则原样返回（保证不会出空串） */
const char *TR(const char *zh)
{
    int i;

    if (g_lang == XP_LANG_ZH || !zh) return zh;
    for (i = 0; g_tab[i].zh; i++) {
        if (xp_strcmp(g_tab[i].zh, zh) == 0) return g_tab[i].en;
    }
    return zh;
}
'''.replace('@@ENTRIES@@', '\n'.join(entries))

    out = os.path.join(ROOT, 'src', 'xplang.c')
    open(out, 'w', encoding='utf-8').write(body)
    print('已写入', out, len(entries), '条')
    return 0


if __name__ == '__main__':
    sys.exit(main())
