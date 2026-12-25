# 更新日志

版本号规则：修 bug 升 PATCH，加功能/文档升 MINOR，破坏兼容升 MAJOR；版本代码 = 主×10000 + 次×100 + 修订。

## 1.5.0 — 2026-12-25

`versionCode 10500`。**文档：把全部文档与代码、发版产物的实际值对齐。**（无功能改动；除版本串外程序行为与 1.4.1 相同。）

这一版只改文档，起因是逐份核对后发现一批"写着旧版本、旧数字"的地方，读者按文档自查会对不上：

1. **版本号**：README / README_EN 的徽章与"当前版本"还停在 1.3.3（10303）→ 1.5.0（10500）。
2. **体积**：README、README_EN、使用手册、贡献指南、COMPAT 里全是"230 KB / 205 KB"→ 统一为"约 240 KB"，
   并在 COMPAT 与开发约束里写明 1.4.1 win32 包内 EXE 的实测值：`246,272` 字节、
   `sha256 3f7ed41596c636261b5e2b347528acfa04770fd51bfd1505284c49beb041514d`。
3. **导入表**：README 写"195 个系统 API"，COMPAT 写"约 130 个函数"→ `objdump -p` 实测为 **7 个 DLL、141 个导入函数**
   （另有 7 处运行期 `GetProcAddress`，用于 9x 上可能缺失的几个函数），两处统一。
4. **语言表**：各处"静态表 206 条"→ `tools/gen_lang.py --check` 实测 **224 条 / 224 已译 / 缺 0**，COMPAT 的"206/206"一并改成"224/224"。
5. **版本号来源**：README 与贡献指南都说"唯一来源是 CHANGELOG.md"，与 `tools/stamp-version.sh` 的注释（唯一来源 `src/version.h`）冲突，
   统一为"存于 `src/version.h`，CHANGELOG 是它的可读记录"。
6. **COMPAT 第 1 节**标题写"三条硬约束"而表里四行 → 改为"四条"；第 4 节"真机 95/98/XP 尚未跑过""图形界面未能截图验证"
   与 §4.3/§4.4 的 Win95 实测自相矛盾 → 改为按系统分列证据等级，并新增 **§4.4 1.4.x 简易模式与接收链路的 Win95 实测**。
7. **协议文档**：示例里 `deviceModel` 还是 `XPSend 1.0.0` → 1.4.1；`prepare-upload` 示例的 `files` 键还是 `f0`/`f1`，
   与同文档"fileId 必须是 UUID v4（36 字符）"冲突 → 换成真 UUID，`curl` 示例同步改；同时注明分享会话的 `f0`/`f1` 由本机生成、不必是 UUID。
8. **贡献指南**：发版流程还写着"手工打两个 zip 放 Release"→ 改为"推到 `v*` tag 由 CI 自动打包建 Release"，
   并补上 `gh` 2.4 下改写 Release 正文的正确写法（`PATCH /releases/{id}`，`/releases/tags/{tag}` 会 404）。
9. **`xpsend.ini.example`**：头部自称"用 ANSI/GBK 保存"而文件实为 UTF-8 → 说明改为"程序按 ANSI/GBK 读写，
   本示例在仓库里存 UTF-8，中文只出现在注释里"；补 `simple_ui` 与 `[info] build` 两行。

## 1.4.1 — 2026-12-20

`versionCode 10401`。**修 bug：简易模式默认窗口宽度下传输表最后一列被截断。**（600×420 默认尺寸实测。）

1.4.0 的传输表里「进度」列只有 40px，`100%` 放不下被 ListView 省略成 `10…`，「状态」70px 又偏宽。
现在改成 方向 38 / 大小 54 / **进度 48** / 速率 56 / 剩余 52 / 状态 64，文件名列吃掉剩余宽度。
600 宽下实测：`3.0 MB | 100% | - | - | 已完成` 一列不少。

## 1.4.0 — 2026-12-20

`versionCode 10400`。**新功能：简易模式（仿官方 LocalSend 的三页签布局）。**（Win95 中文版 OSR2 实机 + Win11 宿主双侧验证。）

1. **简易模式：一个窗口，三个页签**
   官方桌面版是 Flutter 的"接收 / 发送 / 设置"三页，这里不另开窗口，就在主窗口里挂一个原生
   `SysTabControl32`，把同一批经典控件按页 `MoveWindow` + 显隐：
   - 接收页：一块大字状态（"未在接收 / 正在接收：xxx / 接收完成：xxx"）+ 进度条 + 本机地址与保存目录两行 + 传输列表，按钮行固定底部；
   - 发送页：上半"附近设备"（名称/地址/协议/型号，含刷新、添加 IP），下半待发送队列，加文件/加目录/清空/发送/取消一行；
   - 设置页：一行一件事 —— 名称与端口、PIN 与自动接收/托盘/开机自启、保存目录、简易模式开关、版本说明，底部关于/配置文件/二维码。
   窗口默认 600×420 并居中到工作区，最小 420×320：640×480 的 Win95 桌面上底部按钮行不会被任务栏切掉（古典布局仍是 640×480 起）。

2. **切页**：页签点选、`Ctrl+1/2/3` 直接跳页、`Ctrl+Tab` / `Ctrl+Shift+Tab` 循环。
   主窗口不是对话框，没有 `IsDialogMessage`，`Tab` 键本来就不换焦点，所以另建了一张 `HACCEL` 加速键表
   （`TranslateAcceleratorA`），键盘落在任何子控件上都能截住。

3. **开关**：菜单"设备 → 简易模式"、设置页的勾选框、ini `[device] simple_ui=1`，三种途径随时互切（切换会重建窗口，监听服务不受影响）。

4. **修 bug：保存目录不存在时接收直接失败**
   以前 `C:\TEMP\RECV14` 这种两级目录只要中间层没建过，`POST /upload` 就回 500、列表里写"无法创建文件"。
   现在 `xp_ensure_dir()` 逐级建目录（Win9x 没有 `SHCreateDirectoryEx`，按 `\` 拆开一层层 `CreateDirectoryA`）：
   启动读配置时建一次，每次开接收文件前再建一次 —— 运行期间把整棵目录删掉也能自动补回来。

实测（Win95 中文版 OSR2 / 640×480 / 16 色）：三页签渲染与 `Ctrl+1/2/3` 切页正常；接收 8 MB 文件全程
（大字状态、进度条、速率、剩余、行状态"接收中 → 已完成"）正常；删掉 `C:\TEMP` 整棵树后重启程序，
`C:\TEMP\RECV14` 自动重建，接收成功。宿主 Win11 上另测了"运行中删目录再收文件"，同样自动重建、HTTP 200、内容一致。

## 1.3.3 — 2026-12-20

`versionCode 10303`。**修 bug：Windows 95/98 实机上暴露的三个问题。**（在中文版 Win95 OSR2 虚拟机里实测确认。）

1. **"添加文件…"点了没反应**
   `src/xpui.c` 的 `add_files_dialog()` 用 `sizeof(OPENFILENAMEA)` 填 `lStructSize`，在 mingw-w64 下是 88 字节，
   而 Win95 的 comdlg32 只认 76 字节 → `GetOpenFileNameA` 直接返回 FALSE，连对话框都不弹。
   现在硬编码 76（= Win9x/NT4 起的最小结构长度），新老系统都能用。

2. **中文文件名传到 Win9x 变成乱码 / 接收后落盘乱码**
   协议里的 `fileName` 是 UTF-8，而 Win9x 只有 GBK（CP936）代码页。新增 `xp_a2u()` / `xp_u2a()`
   （`src/xpcrt.c`），在发送前把 `fileName` 由 ANSI 转 UTF-8、接收时再转回 ANSI：
   发送端 `src/xpxfer.c`（GUI `send_thread`、CLI `xfer_cli_send`、共享队列）、广播 `src/xpnet.c` 的 alias、
   接收端 `src/xphttp.c` 的落盘名全部走转换；确认框显示对端 alias 也一并转码。
   两个 `MultiByteToWideChar/WideCharToMultiByte` 用 `GetProcAddress` 运行时解析，取不到就退回原样拷贝，
   老系统上不会因为缺导出而起不来；UTF-8 侧编解码是自己手写的，不依赖 `CP_UTF8`。

3. **0 字节文件"卡在 0%"**
   传输本身是成功的，是界面对 `size == 0` 的算法退化：进度 `(done*100)/size` 恒为 0，大小列还显示 `-`。
   现在 0 字节文件完成时显示 **100%**，大小列统一显示 `0 B`。

实测（Win95 中文版 OSR2 / 640×480 / 16 色，对端为宿主 Win11 上的 1.3.3 CLI 与 LocalSend v2 请求）：
"添加文件…"正常弹出打开框；中文名 `中文 名称 测试.txt` 在确认框、传输列表、日志、落盘四处均正常；
0 字节 `空 文件.txt` 显示 `0 B / 100%` 且日志"接收完成: 空 文件.txt (0 字节)"。

## 1.3.2 — 2026-12-20

`versionCode 10302`。**修 bug：和老版 LocalSend 互发现/互传全挂。**（1.3.1 是同一批修复的中间构建，未对外发布，本文合并记录。）

对着 LocalSend 官方源码和真机逐项定位，共 5 个根因：

1. **所有 `/api/...` 路由 404（主因）**
   `src/xphttp.c` 的 `split_route()` 把前缀长度写死成 19，而 `/api/localsend/v1/`、`/api/localsend/v2/`
   实际长度是 **18**，比较必然失败 → 除 `GET /` 外全部 404，对方既注册不上也传不了文件。
   改成运行时 `xp_strlen()` 现算。
2. **不认 chunked 请求体**
   官方客户端用 `wrap_stream` 上传，**没有 `Content-Length`**，改发 `Transfer-Encoding: chunked`。
   新增 `XBODY` 迭代器（`xbody_init/read/read_all`、分块边界与 CRLF 消费、trailer 丢弃），
   `register` / `prepare-upload` / `upload` 三处读体全部改用它；上传完整性判定改为
   `expect = Content-Length > 0 ? Content-Length : 声明大小`。
   同时支持 `Expect: 100-continue`（直接回 `HTTP/1.1 100 Continue`）。
3. **协议版本号还是 2.0**
   `XP_PROTO_VER` 改为 `"2.2"`，与 LocalSend 1.17+ 广播里的 `version` 一致。
4. **fileId 必须是 UUID v4，旧实现被截断**
   官方 `cli/src/send_task.rs` 校验 `prepare-upload` 应答：`sessionId` 非空、`files` 非空、
   每个 key 都在请求 `files` 里、token 非空，任一不满足即 `Invalid prepare-upload response`。
   官方 fileId 是 36 字符 UUID，而 XPSend 原来 `SESSFILE.id` 只有 16 字节、查询缓冲 20 字节 → key 被截断。
   现在 `SESSFILE.id` / `SHAREFILE.id` / 查询缓冲统一放宽到 64；**发送端**也改用真 UUID v4
   （新增 `make_uuid()`），GUI 与 CLI 发送路径的请求体 key、应答解析、`upload?fileId=` 三处统一。
5. **组播只走默认网卡**
   多网卡机器（有线+无线+虚拟机网卡）上，广播可能从错误的网卡发出，对端收不到。
   现在先发 `255.255.255.255`，再**逐网卡**设 `IP_MULTICAST_IF` 发组播 + 该网段定向广播
   `x.x.x.255`，结束后还原原出口；接收侧除了 `INADDR_ANY`，每个本地 IP 再 join 一次组播组。

另外两处发现相关改进：

- **回应别人的广播**：听到对端 `announce` 后主动向对方 `POST register`（每 IP 5 秒冷却），
  对方点"刷新"时能立刻看到 XPSend。官方客户端就是这个模型。
- **广播节奏**：原来固定 8 秒一次，而官方扫描窗口只有几秒。改为启动立即广播一次，
  前 30 秒每 2 秒一次，之后每 5 秒一次。

### 实测（真机，非模拟）

| 项 | 结果 |
| --- | --- |
| LocalSend 官方 CLI 1.19.1（协议 2.2）按**别名**发现 XPSend | 通过，扫到 `D XPSend-TEST (192.168.3.35)` |
| 官方 CLI → XPSend 传 3 MB | 通过，`Sent 1 file (3.1 MB, took 2s)`，SHA-256 与源文件一致 |
| XPSend → 官方格式收端（UUID/令牌/字节流） | 通过，fileId 为 36 字符 UUID，2097152 字节 + sha256 一致 |
| 手机 LocalSend → XPSend 收图 | 通过，1.7 MB JPEG 完整落盘 |
| v1 端点回归（`tools/v1_check.py`） | 17/17 通过 |

## 1.3.0 — 2026-12-19

`versionCode 10300`。**新增：v1 老协议、中英双语界面、本机地址二维码。**

### v1 协议（和 v2 同时在线）

端口、广播报文不变，同一进程同时应答两套端点：

| 用途 | v1 | v2 |
| --- | --- | --- |
| 设备信息 | `POST /api/localsend/v1/info` | `POST /api/localsend/v2/info` |
| 注册 | `POST /api/localsend/v1/register` | `POST /api/localsend/v2/register` |
| 发送请求 | `POST /api/localsend/v1/send-request` | `POST /api/localsend/v2/prepare-upload` |
| 上传 | `POST /api/localsend/v1/send?fileId=&token=` | `POST /api/localsend/v2/upload?sessionId=&fileId=&token=` |
| 取消 | `POST /api/localsend/v1/cancel` | `POST /api/localsend/v2/cancel` |

细节（都按 LocalSend 1.11.0 源码核实过）：

- v1 的 `send-request` 应答是**扁平 map** `{"<fileId>":"<token>"}`，没有 `sessionId`；
  v1 的 `send` 也不带 `sessionId`，只认 `fileId + token`。
- 令牌**一次性**：收端验证通过后立刻作废，同一 token 重放一律 `403`。
- v1 的 `cancel` 允许没有 `sessionId`，按来源 IP 认会话。
- v1 的 `info` 只返回 `alias / version / deviceModel / deviceType / fingerprint / download`。
- v1 的 `fileType` 用老枚举名 `image|video|pdf|text|apk|other`。
- `info?fingerprint=<自己>` 回 `412 Self-discovered`，官方客户端靠它过滤"发现到自己"。
- 新增 `/show` 端点（v1/v2 都有），对端可以让本机窗口跳到前面。

发送端：对端版本号是 `"1.0"` 时直接走 v1；版本未知时先试 v2，**收到 404 自动改走 v1 重试一次**。
CLI（`--send`）完全同规则，所以对 Win95 上的老客户端也能直发。

### 中英双语界面

- `src/xplang.c` 是一张纯静态表（206 条），中文原文当 key，英文当 value，不分配内存。
- `[device] lang=auto|zh|en`；`auto` 按系统界面语言判断（中文系统中文，其余英文——
  GBK 编码的 EXE 在英文系统上中文会变方块，所以默认给英文）。
- 菜单 **设备 → Language** 可切换，切完写 ini 并自动重启进程。
- 命令行 `--help` / `--version`、日志、对话框、列表标题全部走同一张表。
- 工程内自带 `tools/gen_lang.py`：扫描源码里所有 `TR("…")`，缺翻译直接报错，
  并校验中英占位符（`%s`/`%d`）数量一致。

### 本机地址二维码

- `src/xpqr.c` 自带二维码编码器：字节模式、纠错等级 L、版本 1~6（21~41 模块）、
  8 种掩码按标准 4 条罚分择优，不依赖任何第三方库。
- 菜单 **设备 → 显示本机二维码...**，内容为 `http://<本机IP>:<端口>/`，
  手机扫一下直接打开分享页。
- 算法用 zbar 实测解码通过（v1~v6，含中文 UTF-8 与 134 字节上限），并与 Python
  `qrcode` 逐模块比对一致（8/8）；测试脚本 `tools/qr_selftest.sh`。
- 编码失败（内容超长）会退化成用消息框显示文本，不会崩。

### 其他

- 修 `rs_generator()` 多乘一次导致的 ECC 全错；修 v6 两块交织时纠错码自我覆盖。
- 关于框、`--help` 结构重排，避免运行期字符串拼接依赖。

## 1.2.0 — 2026-12-19

`versionCode 10200`。**新增：把 LocalSend 官方客户端除"外观类"以外的能力补齐。**

**协议 / 安全**

- **PIN 配对**：`[device] pin=` 非空后，`prepare-upload` 与 `prepare-download` 必须带
  `?pin=`，缺失或不等一律回 `401`（协议规定缺 PIN 与错 PIN 同码）。界面加了 PIN 输入框，
  发送端收到 401 会弹窗要 PIN 后自动重试一次；CLI 用 `--pin`。
- **指纹改为证书 SHA-256**：协议要求 HTTPS 模式下 `fingerprint` 就是服务证书的摘要，
  官方客户端拿它认设备、过滤"发现自己"。明文模式仍是随机串。换证书后指纹自动跟着变。
- **SHA-256 校验**：发端自动算每个文件的摘要写进 `sha256` 字段；收端边收边算，
  不一致回 `422` 并删除残件，不再留下"看起来传完了"的坏文件。
- **下载分享（Download API）**：实现 `POST prepare-download`、`GET download`、
  以及浏览器`GET /` 下载页（列文件、逐个链接、HTML 转义、PIN 表单）。
  `download:true` 会随 `/info`、发现报文、register 一起上报。
  UI 入口：文件 → 共享队列为下载链接（自动复制 URL）；CLI：`--share <文件...>`。
- **真实 MIME 类型**：50 种常见扩展名映射，`fileType` 不再是清一色 octet-stream。
- 新增 `401 / 422 / 429` 状态码文案，`/` 页面从"状态页"升级为"分享页 + 状态页"。

**桌面集成**

- **托盘图标**：最小化收进托盘，双击还原，右键菜单（显示/启停服务/退出）。
  只用 `Shell_NotifyIcon` 最老的那套字段，Win95 也有。
- **开机自启**：写 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`，
  值为 `"…\xpsend.exe" --min`；`advapi32` 运行时动态加载，导入表不变。
- **信任设备**：按指纹记忆，来自信任设备的传输不经确认直接接收（设备菜单添加/移除）。
- **传输历史**：`history.txt` 逐条记录（时间/收发/对端/文件/大小/结果），菜单可打开。
- **提示音**：收发完成响一声，可用 `sound=0` 关掉。
- **速率与剩余时间**：传输列表新增两列，250ms 采样算瞬时速度并估剩余时间。

**其它**

- `--min`（启动即最小化）、`--share`（无界面分享）两个命令行开关。
- 未知协议/拒绝时的失败文案更明确（PIN 错、对方拒绝、协商失败分开报）。
- 体积 188 KB → 205 KB，导入表仍是 7 个 DLL，PE 子系统仍是 4.0。
- 实测：PIN 401/200、下载页与 download 接口 MD5 一致、sha256 不符回 422 并删残件、
  抓包确认 `fileType`/`sha256` 字段、history.txt 落盘、TLS 下带 PIN 的端到端传输 2/2。

**没做（以及为什么）**：v1 协议（规范已下架，只能从旧 Dart 源码反推，易做成"假兼容"）、
多语言界面（要重构全部字符串表）、二维码（需自带 QR 编码器）、主题/暗色（本项目的取向就是古典灰）、
IPv6/HTTP3/断点续传（平台或协议不支持）。

## 1.1.0 — 2026-12-19

`versionCode 10100`。**新增：真正的 TLS 1.2 加密传输。**

- 内置 mbedTLS 3.6.2（TLS 1.2 最小配置：AES-GCM / SHA-256 / ECDHE-RSA / RSA-2048），
  静态编入 EXE，不依赖系统 SChannel，因此 **Win95 与 Win11 的加密能力完全一致**。
- 服务端同一端口双协议：窥探首字节区分 TLS ClientHello 与明文 HTTP，
  新客户端走 HTTPS，1.0 版老客户端仍可直连，不需要改配置或换端口。
- 客户端按对端声明的 `protocol` 选择 `https`/`http`；目标未知时先试 TLS 再回退明文重连。
- 证书：内置 RSA-2048 自签名证书开箱即用；把 `xpsend.crt`+`xpsend.key`（PEM/DER）
  放到程序目录即可替换为自有证书。启动日志会注明当前用的是哪一种。
- 随机数：动态加载 `CryptGenRandom`（不污染导入表），缺失时退回时间/计数器/进程/栈地址混合。
- `/info` 与发现报文的 `protocol` 字段随 `tls=` 配置如实上报；初始化失败自动降级为 http 并记日志。
- 配置 `tls` 默认值改为 `1`。
- `--version` 输出新增 TLS 说明；`--help` 列出 TLS 相关配置。
- 体积 57 KB → 188 KB（TLS 栈的成本），导入表仍是 7 个 DLL、无新增依赖。
- 实测：curl/OpenSSL 双向互通、XPSend↔XPSend over TLS、明文回退，全部通过，MD5 一致。

## 1.0.0 — 2026-12-19

首个版本，`versionCode 10000`。

**平台**

- 单文件 `xpsend.exe`（57 KB），PE 子系统 4.0，无 C 运行库依赖，同一份二进制覆盖 Windows 95 → Windows 11。
- 纯 ANSI API + GBK 编译，Win9x 无 W 系列 API 亦可运行。
- 只导入 Win95 RTM 就存在的系统 DLL：`kernel32/user32/gdi32/comctl32/comdlg32/shell32/wsock32`。

**界面**

- Win32 古典风格主窗口 780×560（最小 640×460），菜单：文件 / 设备 / 传输 / 帮助。
- "本机"分组：名称、端口、自动接收、启动服务、保存目录 + 浏览。
- "附近设备"列表视图（名称/地址/协议/型号），双击直接发送。
- "传输"列表视图（方向/文件/大小/进度/状态），250 ms 定时刷新。
- 只读日志窗格 + 三段式状态栏（服务状态、设备数、提示）。
- 支持文件与目录拖放（`WM_DROPFILES`）、F5 刷新、手动输入 IP 连接。

**协议（LocalSend v2）**

- `GET /info`、`POST /register`、`POST /prepare-upload`、`POST /upload`、`POST /cancel`，另加 `GET /` 状态页。
- UDP 53317 广播 + 组播（224.0.0.167）发现，8 秒周期，90 秒淘汰，最多 64 台设备。
- 接收端做文件名净化（去路径、非法字符替换）与重名自动编号；会话 + 每文件令牌校验。
- 流式收发，64 KB 块，大文件不进内存。

**命令行**

- `--version`（可管道输出）、`--help`、`--send <IP[:端口]> <文件...>`、`--serve`（无界面常驻）。
- 通用参数 `--port`、`--save`、`--log`、`--autoaccept`；退出码 0/1/2/3/4 语义固定。

**版本号注入**

- `src/version.h` 为唯一来源，`tools/stamp-version.sh` 支持 `--show/--set/--bump/--channel`。
- 一次注入同时作用于程序常量、EXE 资源 VERSIONINFO、窗口标题、关于框、HTTP User-Agent、协议 `deviceModel`。

**已知限制**

- 无 PIN 配对，无 v1 协议，无断点续传，仅 IPv4。
