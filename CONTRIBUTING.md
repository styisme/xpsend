# 贡献指南

面向想改这个项目的人：怎么搭环境、代码怎么分层、协议实现落在哪、提交与发版怎么走、真机上卡住时先看哪。

使用者视角见 [docs/USER_GUIDE_zh.md](docs/USER_GUIDE_zh.md)。

---

## 1. 开发环境

| 项目 | 要求 |
| --- | --- |
| 构建机 | Linux（或 WSL / 任意装了 mingw-w64 的容器），本项目在 Ubuntu 22.04 上验证 |
| 交叉编译器 | `gcc-mingw-w64-i686` + `binutils-mingw-w64-i686`（i686-w64-mingw32-gcc 10.x / binutils 2.38 实测可用） |
| 可选 | `openssl`（重新生成内置证书）、`python3`（图标、二维码自检、语言表检查）、`zbarimg`（二维码解码自检） |
| 目标机 | 任意 Windows 95 及以上；真机验证建议至少一台 9x 与一台现代 Windows |

```bash
sudo apt-get install gcc-mingw-w64-i686 binutils-mingw-w64-i686 python3 openssl
```

交叉编译器的调用名可用环境变量覆盖：`XP_CC`、`XP_WINDRES`、`XP_STRIP`。

> 构建机若没有 root 或 apt 源不可用，可以手工解包 mingw 的 deb 到假根，再写一个包装脚本注入
> `-B <lib/gcc/…> -isystem <include> -L <lib>`，`tools/build.sh` 不用改。

---

## 2. 源码结构

```
src/xpsend.h    共享类型、常量、函数原型
src/xpcrt.c     自实现的 memcpy/memset/malloc/printf 等（替代 CRT）+ GBK↔UTF-8 转换
src/xpjson.c    递归下降 JSON 解析 + 输出缓冲
src/xpnet.c     Winsock、本机地址探测、UDP 广播/组播发现、设备表
src/xphttp.c    自写 HTTP/1.1 服务端 + 客户端、LocalSend 各端点、接收会话、分享/下载会话
src/xpxfer.c    发送队列、目录递归、发送线程、CLI 发送
src/xpui.c      窗口、控件、消息处理、拖放、托盘、PIN 与 IP 小窗、分享/历史菜单
src/xpmain.c    入口 XPEntry、配置读写、日志、历史记录、开机自启、命令行
src/xptls.c     TLS 1.2 传输层（会话、握手、熵源、证书加载、证书指纹、SHA-256）
src/xpsend_cert.h  内嵌自签名证书与私钥（由 tools/make-cert.sh 生成）
src/version.h   由 tools/stamp-version.sh 生成，勿手改
third_party/mbedtls/  mbedTLS 3.6.2 源码 + 最小配置 xpsend_config.h
res/xpsend.rc   图标 + VERSIONINFO（宏引用版本号）
res/xpsend.ico  4bpp 图标，32×32 + 16×16（95 的 shell 对 32bpp 支持不全）
tools/          构建、版本注入、图标/证书生成、协议自检脚本
```

编译期红线（改动前请先读 `tools/build.sh` 的注释）：

| 选项 / 约束 | 原因 |
| --- | --- |
| `-nostdlib -nostartfiles -nodefaultlibs` | 完全不链 CRT，Win95 上无需任何运行库 |
| `-Wl,-e,_XPEntry -Wl,--subsystem,windows:4.0` | 入口自己写；子系统 4.0 是 Win95/NT4 加载器认得的值 |
| `-ffreestanding -fno-builtin` | 所有内存/字符串函数由 `src/xpcrt.c` 提供 |
| `-finput-charset=UTF-8 -fexec-charset=GBK` | 源码 UTF-8，产物 GBK 字节，95~11 中文都不乱码 |
| 只链 `kernel32 user32 gdi32 comctl32 comdlg32 shell32 advapi32 wsock32` | 这些 DLL 在 Win95 RTM 就存在 |
| `-Os -s` | 体积优先，最终约 240 KB（其中 mbedTLS 约 150 KB） |

**新增任何 Win32 API 调用前**，先到 [docs/COMPAT.md](docs/COMPAT.md) 查它的最低系统版本，并给出降级路径；
不能降级的就去 `GetProcAddress` 动态解析（`src/xpcrt.c` 里的 `xp_mb_probe()` 就是这么做的）。

---

## 3. 构建与版本号

```bash
tools/build.sh                 # 产出 build/xpsend.exe
XP_DEBUG=1 tools/build.sh      # 保留符号，方便 gdb / winedbg
tools/stamp-version.sh --set 1.5.1   # 注入版本号后再编译
```

版本号只存一处：`src/version.h`（由 `tools/stamp-version.sh` 生成，勿手改），`CHANGELOG.md` 顶部小节标题是它的
人类可读记录，两者必须一致。`res/xpsend.rc` 与源码引用宏把版本传播到：程序内版本串、EXE 资源的
`FileVersion`/`ProductVersion`、窗口标题、"关于"框、HTTP `User-Agent`、协议 `deviceModel`。

规则与同族项目一致：**修 bug 升 PATCH，加功能/文档升 MINOR，破坏兼容升 MAJOR**；
版本代码 `versionCode = 主*10000 + 次*100 + 修订`（1.5.0 → 10500）。

---

## 4. 协议实现

端点（同一进程内 v1 / v2 双栈，`{v}` 为 `v1` 或 `v2`）：

| 端点 | 说明 |
| --- | --- |
| `GET /api/localsend/{v}/info` | 设备信息（alias、version、deviceModel、deviceType、fingerprint、port、protocol、download） |
| `POST /api/localsend/{v}/register` | 对方广播后回注册，便于互相显示 |
| `POST /api/localsend/{v}/prepare-upload` | 申请上传，返回 `sessionId` + 每文件 token |
| `POST /api/localsend/{v}/upload` | 上传文件体（支持 `Content-Length` 与 `Transfer-Encoding: chunked`、`Expect: 100-continue`） |
| `POST /api/localsend/{v}/cancel` | 取消会话（v2 按 `sessionId`，v1 只带 `sessionId` 时按来源 IP 认会话） |
| `POST /api/localsend/{v}/prepare-download` / `download` | 下载方向（官方 `download:true` 时走这条） |
| v1 专属 `send-request` / `send` / `cancel` / `show` | 老协议，扁平 map 应答、令牌一次性 |
| `GET /` | 浏览器分享页 |

和官方实现的关键对齐点（每条都有对应的自检脚本，改动请跑一遍）：

1. **路由前缀长度运行时计算**（1.3.2 的教训：写死长度会让除 `GET /` 外全部 404）。
2. **chunked 请求体**：官方客户端上传不带 `Content-Length`，必须走 `XBODY` 迭代器。
3. **协议版本号 `2.2`**，与官方 1.17+ 广播一致。
4. **fileId 必须是 36 字符 UUID v4**，官方会校验 `prepare-upload` 应答形状，任一不满足即判失败。
5. **组播要逐网卡发**：先 `255.255.255.255`，再逐网卡 `IP_MULTICAST_IF` + 该网段定向广播。
6. **令牌一次性**：重放同一 token 回 `403`。
7. **文件名编码**：协议里 `fileName` 一律 UTF-8；9x 上落盘前用 `xp_u2a()` 转 GBK，发送前用 `xp_a2u()` 转 UTF-8。
8. **Windows 95 的 `OPENFILENAMEA` 只认 76 字节的 `lStructSize`**，不能用 `sizeof`。

---

## 5. 测试

```bash
python3 tools/e2e_peer.py        # v2 端点端到端
python3 tools/v1_check.py        # v1 语义 17 条断言
tools/qr_selftest.sh             # 二维码编码器自检（需要 zbarimg）
python3 tools/gen_lang.py        # 多语言表完整性
python3 tools/mock_recv.py       # 假接收端，配合 --send 联调
```

真机验证的证据请写进 [docs/COMPAT.md](docs/COMPAT.md) 的对应小节（系统版本、内存/显卡、对端、方法、结果），
不要只写"测过了"。

老系统现场排查的几条经验：

- **Windows 95 的接收确认框是模态同步的**，弹着时服务线程不 accept 新连接，对端表现为"连接被拒绝"。
- **`save_dir` 相对 EXE 目录解析**，把 EXE 放进子目录，接收目录会再下沉一层。
- 9x 上排查网络先看程序日志里的 `已连接 / TLS 握手超时` 行，再看宿主防火墙是否有 `pwsh.exe` 之类的入站 Block 规则盖住了 Allow 规则。
- 虚拟机里要看真实落盘内容，先正常关机、合并/删快照，再 `clonemedium` 转 VHD 后挂载，别在有快照时直接替换父盘。

---

## 6. 提交与发版

- 提交信息用中文或英文都可以，首行写清"改了什么、为什么"，协议相关改动请附对应自检结果。
- 一个提交只做一件事；`src/version.h` 由脚本生成，不要混进手工改动。
- 发版流程（打包已交给 CI，别再手工压 zip）：
  1. 在 `CHANGELOG.md` 顶部加一节（版本号 + 日期 + versionCode + 变更说明与证据）；
  2. `tools/stamp-version.sh --set x.y.z && tools/build.sh`，本地实跑一遍；
  3. 提交后打 tag 并推送：`git tag vX.Y.Z && git push origin vX.Y.Z`——`.github/workflows/build.yml`
     的 `on.push.tags: ['v*']` 会触发构建，自动产出 `XPSend-x.y.z-win32.zip`（`xpsend.exe` + `xpsend.ini.example`
     + `LICENSE` + `README.md` + `docs/`）与 `XPSend-x.y.z-src.zip`（`src/ tools/ res/ third_party/ docs/` +
     `README.md` + `LICENSE` + `xpsend.ini.example`），并建一个 Draft 之外的 Release；
  4. `generate_release_notes` 生成的是提交标题清单，发完用中文重写正文：
     `gh api -X PATCH repos/<owner>/<repo>/releases/$(gh api repos/<owner>/<repo>/releases/tags/vX.Y.Z -q .id) -F body=@notes.md`
     （`gh` 2.4 没有 `gh release edit`，`PATCH .../releases/tags/{tag}` 会 404，必须换成 release `id`）；
  5. `docs/COMPAT.md` 补本次真机验证记录。
- 打包内容（CI 执行，见 `.github/workflows/build.yml` 的“打包”步骤）：win32 包含 `xpsend.exe`、`xpsend.ini.example`、`LICENSE`、`README.md`、`CHANGELOG.md`、`docs/`；源码包含 `src/ tools/ res/ third_party/ docs/` 与 `README.md`、`README_EN.md`、`CHANGELOG.md`、`CONTRIBUTING.md`、`LICENSE`、`LICENSE-LocalSend`、`xpsend.ini.example`。

---

## 7. 故障排查

| 现象 | 原因 | 处理 |
| --- | --- | --- |
| 双击无反应 / "不是有效的 Win32 应用程序" | 用了非本项目的 exe，或子系统版本不对 | `objdump -p xpsend.exe \| grep -i subsystem` 应为 `4.00` |
| 启动即弹"无法初始化 Winsock" | 95 上没装 TCP/IP | 控制面板→网络→添加→协议→TCP/IP |
| "端口被占用" | 53317 被别的程序（含另一个 XPSend）占用 | `--port 53318`，或改 ini |
| 看不到对方设备 | 广播被防火墙/AP 隔离拦，或跨网段 | 用"设备→手动添加 IP"，或放行 UDP 53317 |
| 能发现但发送被拒 | 对端是官方 LocalSend 且强制 TLS | 见 [docs/PROTOCOL.md](docs/PROTOCOL.md) 的差异说明；可信内网里改用 XPSend 对 XPSend |
| 中文变方块 | 英文版 95/98 无中文字体 | 安装中文字体（如 SimSun），功能不受影响 |
| 日志出现"TLS 握手失败/超时" | 对端不是 TLS 客户端，或对端 TLS 版本过低 | 程序会自动退回明文重连；若频繁出现且对端确实是 XPSend，检查双方 `tls=` 是否一致 |
| 想彻底不用 TLS | — | `xpsend.ini` 里 `tls=0`，之后只收发明文 |
