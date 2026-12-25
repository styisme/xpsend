**简体中文** | [English](README_EN.md)

# XPSend

> LocalSend 协议的 Win32 原生实现。**一个约 240 KB 的 EXE，从 Windows 95 一路跑到 Windows 11**，不装 .NET、不装 VC++ 运行库、不带 CRT，TLS 1.2 直接编进程序里。

[![Build win32](https://github.com/styisme/xpsend/actions/workflows/build.yml/badge.svg)](https://github.com/styisme/xpsend/actions/workflows/build.yml)
[![Version](https://img.shields.io/badge/version-1.5.0-512BD4)]()
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)
[![Made with AI](https://img.shields.io/badge/made%20with-AI-FF6B6B)](docs/AI_DISCLOSURE.md)
[![Platform](https://img.shields.io/badge/platform-Windows%2095%20~%2011-brightgreen)]()

---

## ⚠️ AI 生成声明

> **本项目在开发过程中大量使用大型语言模型辅助生成，人类负责需求、真机验证、审阅与发布。**
>
> 详细范围与已知风险见 [docs/AI_DISCLOSURE.md](docs/AI_DISCLOSURE.md)；本项目遵循 [AI 开发规范](https://github.com/styisme/ai-development-guidelines)。

---

## 📦 版本与来源

当前版本：**v1.5.0**（`versionCode 10500`）。版本号只存一处——`src/version.h`，由 `tools/stamp-version.sh` 生成并注入源码、资源、标题栏、关于框与 User-Agent；[CHANGELOG.md](CHANGELOG.md) 记录每个版本改了什么。

本项目是 LocalSend 协议的**独立 Win32 实现**，从零编写，不复制官方 App（Apache-2.0）源码，仅在协议层与其互通，详见 [LICENSE-LocalSend](LICENSE-LocalSend)。同族的其他平台实现见 [OldSend](https://github.com/styisme/oldsend)、[WatchSend](https://github.com/styisme/watchsend)（Android / Wear OS）与 [lspy](https://github.com/styisme/lspy)（Python CLI），XPSend 与它们共享协议思路，代码互不依赖。

---

## ✨ 核心特性

### 🌐 协议与发现
- **v1 + v2 双栈**：v2.2 对齐官方 1.19.1，同一进程里同时应答 v1 老端点（`send-request` / `send` / `cancel` / `show`），老到 LocalSend 1.11 的客户端也能互通；发端按对方版本自动选路，遇 404 自动回退。
- **组播 + 逐网卡定向广播**：`224.0.0.167:53317`，启动即广播、前 30 秒 2 秒一轮、之后 5 秒一轮；多网卡机器逐网卡设 `IP_MULTICAST_IF`，避免从错误的网卡发出去。
- **回应别人的广播**：听到 `announce` 后主动 `POST register`，对方点"刷新"能立刻看到本机。
- **手动直连**：广播被 AP 隔离或跨网段时，直接填 `IP[:端口]` 建连。

### 🛡️ 传输与安全
- **TLS 1.2 内置**（mbedTLS 静态编入）：不依赖系统 SChannel，Win95 与 Win11 的加密能力一致；同一端口明文/密文共存，老对端自动退回 HTTP。
- **指纹 = 证书 SHA-256**：协议对 HTTPS 的要求，官方客户端靠它认设备；信任列表按指纹判定，换证书需重新信任。
- **PIN 配对**：`?pin=` + `401` 语义与官方一致，缺 PIN 与错 PIN 同样回 `401`。
- **SHA-256 校验**：发端自动算，收端不一致就删文件回 `422`。
- **重名不覆盖**：落盘名统一 sanitize + 自动加序号，路径穿越字符一律清理。
- **浏览器分享页**：`GET /` 一页 HTML 列出共享文件，带 HTML 转义与 PIN 表单；对方什么都没装也能下载。

### 🖥️ Win32 古典界面与桌面集成
- **141 个导入函数、7 个 DLL**（另有 8 处运行期 `GetProcAddress` 动态解析）：只链 `kernel32 user32 gdi32 comctl32 comdlg32 shell32 advapi32 wsock32`，这些在 Win95 RTM 就存在。
- **古典灰对话框**：分组框、列表视图、状态栏，字体跟随系统（95 是 MS Sans Serif，XP 是 Tahoma，7 以后 Segoe UI）。
- **拖放发送**：文件、多个文件、整个目录拖进窗口即可，目录递归展开。
- **托盘、开机自启、完成提示音、传输历史**（`history.txt`，制表符分隔）。
- **速率与剩余时间**：250ms 采样算瞬时速度。
- **中英双语界面**（`lang=auto|zh|en`，菜单可切，静态表 224 条，`tools/gen_lang.py` 检查漏翻）。
- **本机地址二维码**：自带 QR 编码器（字节模式 / ECC-L / v1–v6），手机扫码直开分享页。
- **简易模式（1.4.0）**：仿官方 LocalSend 的"接收 / 发送 / 设置"三页签布局，`Ctrl+1/2/3` 切页，菜单或 `simple_ui=1` 开关，随时和古典分组框布局互切。

### 🧰 命令行与自动化
- `--send` 无界面发送、`--serve` 常驻接收、`--share` 把文件挂成下载链接、`--min` 静默启动，退出码 0–4 可脚本判定。
- 版本号一条命令注入全项目：`tools/stamp-version.sh --bump patch|minor|major`。

### 🕰️ 老系统兼容（本项目的重点）
- **Windows 95 OSR1 及以上**全系可跑（95 / 98 / ME / NT4 / 2000 / XP / Vista / 7 / 8 / 8.1 / 10 / 11），逐 API 的最低系统版本与降级策略见 [docs/COMPAT.md](docs/COMPAT.md)。
- **1.3.3 起有 Win95 真机记录，1.4.x 把界面与接收链路也补上了**：中文版 OSR2 虚拟机里跑通了启动、发现、接收确认、中文名落盘、0 字节文件、"添加文件…"对话框，以及简易模式三页签、`Ctrl+1/2/3` 切页、8 MB 真实接收、删掉接收目录后自动重建（见 [docs/COMPAT.md](docs/COMPAT.md) §4.3、§4.4）。

---

## 📱 快速开始

1. 下载 [Release](https://github.com/styisme/xpsend/releases) 里的 `XPSend-<版本>-win32.zip`，解压得到 `xpsend.exe`，放到任意目录双击运行。
2. 首次启动会在同目录生成 `xpsend.ini` 与 `received\` 接收目录，状态栏显示 `● 服务运行中 192.168.1.23:53317`。
3. 同一网段装了 XPSend 或 LocalSend 的机器几秒内出现在"附近设备"里。
4. 发文件：拖进窗口 / "添加文件" / 双击设备；收文件：对方发起时弹确认框（勾"自动接收"或对方在信任列表则不弹）。

**对方什么都没装？** 菜单"文件 → 共享队列为下载链接"，把队列挂成 `http://本机IP:53317/`，浏览器打开就能下。

完整操作手册（界面每个按钮、ini 每一项、换证书、功能对照表）见 **[docs/USER_GUIDE_zh.md](docs/USER_GUIDE_zh.md)**。

---

## 🧰 命令行

```
xpsend.exe                        启动主窗口（自动开始监听）
xpsend.exe --version              版本 / 构建时间 / 版本代码
xpsend.exe --send <IP[:端口]> <文件...>   无界面发送
xpsend.exe --serve                无界面常驻接收
xpsend.exe --share <文件...>      起服务并把文件挂成下载链接（打印 URL）
xpsend.exe --min                  启动后最小化

可选：--port --save --log --pin --autoaccept
```

```bat
xpsend.exe --send 192.168.1.5 D:\报告.docx D:\照片\*.jpg
xpsend.exe --serve --save D:\inbox --log D:\xpsend.log --autoaccept
xpsend.exe --share D:\公开资料\
```

| 退出码 | 含义 |
| --- | --- |
| 0 | 成功 |
| 1 | Winsock 初始化失败 |
| 2 | 命令行用法错误 |
| 3 | 发送失败（对端拒绝、连接中断、文件读不到） |
| 4 | 端口被占用 / 监听失败 |

---

## 🛠️ 构建与测试

需要一台 Linux（或 WSL）机器与 mingw-w64 的 i686 交叉编译器：

```bash
sudo apt-get install gcc-mingw-w64-i686 binutils-mingw-w64-i686
tools/build.sh                # 产出 build/xpsend.exe（约 240 KB）
XP_DEBUG=1 tools/build.sh     # 保留符号，方便 gdb / winedbg
tools/stamp-version.sh --set 1.5.1   # 注入版本号后再编译
```

关键编译选项：`-nostdlib -nostartfiles -nodefaultlibs`（完全不链 CRT）、
`-Wl,-e,_XPEntry -Wl,--subsystem,windows:4.0`（Win95/NT4 加载器认得的子系统版本）、
`-finput-charset=UTF-8 -fexec-charset=GBK`（源码 UTF-8、产物 GBK，中文 95~11 都不乱码）。

验证工具（`tools/`）：

| 脚本 | 用途 |
| --- | --- |
| `e2e_peer.py` | v2 端点端到端（`info` / `register` / `prepare-upload` / `upload`） |
| `v1_check.py` | v1 实现完整性：17 条按 LocalSend 1.11.0 源码核实的断言 |
| `qr_selftest.sh` | 二维码编码器自检（自研编码器 → PBM → PNG → `zbarimg` 解码比对） |
| `gen_lang.py` | 多语言表完整性：扫描所有 `TR("…")`，缺翻译即失败 |
| `mock_recv.py` | 假接收端，联调发送路径 |

---

## 🚧 风险与局限

1. **AI 参与度高**：核心代码、文档与测试脚本均为 AI 辅助生成，人类负责真检验证与验收，请勿把本项目当作"已安全审计"的实现。
2. **加密有了，身份认证没有**：TLS 1.2 能防被动嗅探，但自签证书不校验证书链（官方 LocalSend 出于 P2P 场景也是这个策略），**不能**防主动冒充。要防中间人请自签 `xpsend.crt/xpsend.key` 并固定指纹核对。
3. **PIN 只防误点**：四位数字拦的是"别人手滑点到你"，明文模式下链路上可见。
4. **官方互通已验到 LocalSend 1.19.1（协议 2.2）**，更老的官方版本落到 v1 端点（字段语义按 1.11.0 源码对齐），但没有 1.10 及更老客户端的端到端证据。
5. **界面只有中英两种语言**，中文按 GBK 编码；英文版 Win95（无中文字体）上界面文字会成方块，功能不受影响。
6. **IPv4 only**、单文件单线程串行上传、不支持断点续传（官方也没有）、一次会话最多 64 个文件。
7. **分享下载页是明文 HTTP**（协议要求，浏览器不会为自签证书放行），别把它当保密通道。

---

## 📚 相关文档

- [CHANGELOG.md](CHANGELOG.md) — 版本变更记录
- [CONTRIBUTING.md](CONTRIBUTING.md) — 开发环境、协议实现、提交规范与故障排查
- [docs/USER_GUIDE_zh.md](docs/USER_GUIDE_zh.md) — 完整操作手册
- [docs/PROTOCOL.md](docs/PROTOCOL.md) — 协议实现细节与和官方的差异
- [docs/COMPAT.md](docs/COMPAT.md) — 逐系统兼容矩阵与真机验证记录
- [docs/DEVELOPMENT_CONSTRAINTS.md](docs/DEVELOPMENT_CONSTRAINTS.md) — 开发环境约束与测试覆盖说明
- [docs/AI_DISCLOSURE.md](docs/AI_DISCLOSURE.md) — AI 参与范围与已知风险
- [LocalSend 协议文档](https://github.com/localsend/localsend/blob/main/docs/protocol.md)

---

## 📜 许可

本项目代码使用 [MIT 协议](LICENSE)。

与 LocalSend 的协议兼容性说明见 [LICENSE-LocalSend](LICENSE-LocalSend)：本项目为独立实现，未复制官方源码。

第三方组件：`third_party/mbedtls/` 为 [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) 3.6.2 源码，Apache-2.0，版权声明与许可文件随源码保留。
