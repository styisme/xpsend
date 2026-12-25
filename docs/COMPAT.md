# 兼容性矩阵：Windows 95 → Windows 11

一句话结论：**同一份 `xpsend.exe` 不做任何条件编译，从 Win95 到 Win11 直接运行**。靠的不是兼容层，而是四条硬约束——PE 子系统版本 4.0、不链 C 运行库、只用 ANSI 且只在 Win95 RTM 就存在的 DLL 里取函数、TLS 自带实现不依赖系统 SSL。

---

## 1. 构建侧的四条硬约束

| 约束 | 设置 | 不这么做会怎样 |
|---|---|---|
| PE 子系统版本 | `-Wl,--subsystem,windows:4.0` | 默认 mingw 产物是 5.01/6.0，**Win95/98/NT4 的加载器直接报"不是有效的 Win32 应用程序"** |
| 无 C 运行库 | `-nostdlib -nostartfiles -nodefaultlibs`，入口 `XPEntry` | 一旦链 msvcrt，就要在每台 95 上部署运行库；且 msvcrt 的 `printf`/`malloc` 在 9x 上行为不一 |
| 纯 ANSI + GBK | `-fexec-charset=GBK`，全部用 `*A` API | 95/98/ME 没有 W 系列 API（`CreateWindowExW` 等），程序根本起不来 |
| TLS 自带实现 | mbedTLS 3.6.2 静态编入 | 依赖 SChannel 的话，Win9x 最高只有 TLS1.0，连不上现代对端（TLS1.2 起步） |

顺带的好处：单文件约 240 KB（1.4.1 的 win32 包内 EXE 为 246,272 字节），没有 DLL 依赖，拷贝即用。

---

## 2. 用到的每个系统能力，及其最低系统 / 降级策略

| 能力 | API / DLL | 最低系统 | 更低系统上的表现 |
|---|---|---|---|
| 窗口、菜单、控件、状态栏 | `user32` `CreateWindowExA` 等 | Win 95 RTM | — |
| 分组框、按钮、编辑框 | `user32` `BUTTON/EDIT/STATIC` + `BS_GROUPBOX` | Win 95 RTM | — |
| 公共控件初始化 | `comctl32` `InitCommonControls` (v4.0) | Win 95 RTM | — |
| 列表视图 | `comctl32` `WC_LISTVIEW` | 95 RTM | — |
| 列表整行高亮 `LVS_EX_FULLROWSELECT` | `LVM_SETEXTENDEDLISTVIEWSTYLE` | comctl32 **4.71**（98 / IE4） | 95 上该消息被忽略，只是失去整行高亮，点选仍正常 |
| 打开文件对话框（多选） | `comdlg32` `GetOpenFileNameA` | Win 95 RTM | — |
| 选择文件夹 | `shell32` `SHBrowseForFolderA` + `BIF_RETURNONLYFSDIRS` | Win 95 RTM | 未使用 `BIF_NEWDIALOGSTYLE`（那是 IE5 才有的） |
| 拖放接收 | `shell32` `DragAcceptFiles`/`DragQueryFileA` | Win 95 RTM | — |
| 打开配置文件（记事本） | `shell32` `ShellExecuteA` | Win 95 RTM | — |
| 网络栈 | `wsock32` `WSAStartup(1.1)` | Win 95（需装 TCP/IP） | 无协议栈 → 弹提示后退出码 1 |
| UDP 广播发现 | `sendto 255.255.255.255` + `SO_BROADCAST` | Win 95 | — |
| 组播发现 | `IP_ADD_MEMBERSHIP` → `224.0.0.167` | 95 OSR2 起较可靠 | **加入失败不算错误**，自动只靠广播发现 |
| 字节序/地址转换 | `htons` `inet_addr` `inet_ntoa` | Win 95 | — |
| 线程 | `kernel32` `CreateThread` | Win 95 | — |
| 锁 | `kernel32` `CRITICAL_SECTION` | Win 95 | — |
| 堆 | `kernel32` `HeapAlloc/HeapFree/GetProcessHeap` | Win 95 | — |
| 文件读写 | `kernel32` `CreateFileA/ReadFile/WriteFile` | Win 95 | — |
| 目录递归 | `FindFirstFileA/FindNextFileA` | Win 95 | — |
| 文件大小 | `kernel32` `GetFileSize` | Win 95 | 单文件上限 **4 GB - 1**（FAT32 时代无实际影响） |
| 计时 | `kernel32` `GetTickCount` | Win 95 | 49.7 天回绕：全部用无符号差值比较，不比较绝对值 |
| 界面字体 | `user32` `SystemParametersInfoA(SPI_GETNONCLIENTMETRICS)` | Win 95 | 该结构体在 Vista 后加长，旧系统调用返回失败 → 回退固定 `MS Sans Serif -11`（正好是 95 的默认字体） |
| 配置读写 | `kernel32` `Get/WritePrivateProfileStringA` | Win 95 | — |
| 版本号显示 | `GetStdHandle`+`WriteFile`，失败再 `MessageBoxA` | Win 95 | 双击启动（无 stdout）时自动改用对话框 |
| 托盘图标 | `shell32` `Shell_NotifyIconA`（只用 cbSize/hWnd/uID/uFlags/uCallbackMessage/hIcon/szTip[64] 这套最老字段） | Win 95 RTM | 加了 IE4 桌面更新后才有"任务栏托盘"；极早期 95 上 `NIM_ADD` 返回失败 → 记一行日志，"最小化"退化成普通最小化，不影响传输 |
| 托盘右键菜单 | `user32` `CreatePopupMenu`/`TrackPopupMenu` | Win 95 | — |
| 剪贴板（复制分享链接） | `user32` `OpenClipboard`/`SetClipboardData` + `kernel32` `GlobalAlloc` | Win 95 | — |
| 提示音 | `user32` `MessageBeep(0xFFFFFFFF)` | Win 95 | 声卡缺失只是无声，不报错 |
| 开机自启 | `RegSetValueA`（`advapi32`，**运行时 LoadLibrary**） | Win 95 | 动态加载失败 = 该选项静默不生效；故意不进导入表，免得精简系统缺 advapi32 时连主程序都起不来 |
| 文件 SHA-256 | mbedTLS `mbedtls_sha256_*` | Win 95（自实现） | 大文件多读一遍盘，速度取决于磁盘，不影响传输带宽 |
| 证书指纹 | mbedTLS `mbedtls_sha256` | Win 95（自实现） | 启动时算一次，几毫秒 |

导入表（`objdump -p` 实测，共 7 个 DLL、141 个导入函数；加入 TLS 后**没有新增任何 DLL**——CryptoAPI 是运行时动态加载的，连 `advapi32` 都不在导入表里）：

```
COMCTL32.DLL  COMDLG32.DLL  GDI32.dll  KERNEL32.dll  SHELL32.dll  USER32.dll  WSOCK32.DLL
```

**没有** `ws2_32.dll`、`msvcrt.dll`、`shlwapi.dll`、`uxtheme.dll`、`advapi32.dll`（除个别间接依赖外未显式引用），也没有任何 Win98+ 才出现的导出函数。

---

## 3. 逐系统预期

| 系统 | 能否运行 | 界面观感 | 备注 |
|---|---|---|---|
| Windows 95 OSR1/OSR2 | ✅ 目标最低 | 经典 3D 灰，MS Sans Serif | 需装 TCP/IP；列表无整行高亮；中文版显示正常，英文版中文会成方块 |
| Windows 98 / 98SE | ✅ | 同上 | 可加入组播 |
| Windows ME | ✅ | 同上 | 同上 |
| Windows NT 4.0 | ✅ | 同上 | 需 SP3+ 的 wsock32；无组播时靠广播 |
| Windows 2000 | ✅ | 经典灰 | — |
| **Windows XP** | ✅ **最佳体验** | 经典灰（未嵌 comctl32 v6 manifest，故意不加 Luna 主题） | 字体 Tahoma；中文/日文等本地化系统均正常 |
| Vista / 7 / 8 / 8.1 / 10 / 11 | ✅ | 仍是经典灰控件 | 字体取 Segoe UI；高 DPI 下不缩放（见下） |

已知的观感差异（不影响功能）：

- **高 DPI**：程序不声明 DPI 感知，Win7+ 由系统位图拉伸，字会略微发虚；想要清晰可在 exe 属性里勾"高 DPI 缩放替代 → 应用程序"。刻意不做，因为 XP 之前的系统没有这个概念。
- **主题**：不嵌 manifest 是**有意为之**，就是为了在 XP/7/11 上也保持 95 那种方框按钮，符合"Win32 风"的要求。
- **95 上的列表整行高亮**：缺失，见上表。

---

## 4. 验证状态（诚实说明）

| 验证项 | 方法 | 结果 |
|---|---|---|
| 导入表只含 Win95 可用函数 | `i686-w64-mingw32-objdump -p` 逐个核对 | ✅ 通过 |
| PE 子系统版本 = 4.0 | `objdump -p` 头字段 | ✅ 4.00 |
| 无 CRT 依赖 | 无 `__mingw_*`/`msvcrt` 导入，入口自定义 | ✅ 通过 |
| 中文界面字节为 GBK | 产物内字符串 `d6 d0 ce c4` 核对 | ✅ 通过 |
| 服务端监听 | Wine(win32) 中 `--serve`，宿主机 `ss -ltn/-lun` 见 `0.0.0.0:53317` | ✅ 通过 |
| 端到端传输 | 同机 `--send 127.0.0.1:53317` 上传 31 B 与 300 KB 两个文件 | ✅ 2/2 完成 |
| 数据完整性 | 收发两端 MD5 比对 | ✅ 一致 |
| 重名处理 | 同名文件二次发送 | ✅ 落盘为 `hello (1).txt` |
| UDP 发现（收） | 构造 LocalSend 格式 announce 包发往 53317 | ✅ 日志出现"发现设备 TESTPEER" |
| 图形界面接收 | GUI 模式启动 + CLI 向其发送 | ✅ 文件落地 |
| PIN 配对 | `prepare-upload` 不带 pin → 401；`?pin=2468` → 200；错 PIN → 401 | ✅ 通过 |
| 下载分享页 | `curl http://127.0.0.1:53317/` 列出共享文件；下载 300 KB 后 MD5 与源一致 | ✅ 通过 |
| 下载 API | `prepare-download` 无 PIN→401、对 PIN→200；`download` 无 PIN→401 | ✅ 通过 |
| SHA-256 校验 | 故意发错 sha256 → 收端回 422 且残件被删；正确 sha256 → 200 | ✅ 通过 |
| MIME / sha256 字段 | 抓包核对 `prepare-upload` 正文含 `"fileType":"image/png"` 与 64 位 sha256 | ✅ 通过 |
| 传输历史 | 收发各跑一轮后 `history.txt` 逐条记录（含"校验失败"那条） | ✅ 通过 |
| 指纹 = 证书 SHA-256 | `/info` 返回 64 位十六进制，与证书 `openssl x509 -fingerprint -sha256` 一致 | ✅ 通过 |
| 托盘 / 开机自启 | 代码路径在 Wine 下不崩溃；**图标是否出现、注册表项是否写入未做真机核对** | ⚠️ 待真机确认 |
| **图形界面绘制** | Wine 下应用自建窗口收不到 `WM_PAINT`（最小程序亦复现，属该 Wine 环境缺陷）；改在真机上截图 | ✅ Win95 OSR2 与 Win11 均已截图核对（§4.3、§4.4） |
| 真机运行 | — | Win95 OSR2 ✅（§4.3、§4.4）、Win11 ✅（§4.2）；98 / ME / NT4 / 2000 / XP / Vista / 7 仍只有编译级证据 |

也就是说：**网络、文件路径与界面都已端到端跑通，Win95 与 Win11 两侧都有截图与哈希证据；98 / ME / NT4 / 2000 / XP / Vista / 7 仍只有编译级证据。**

### 4.1 1.3.0（v1 协议 / 双语 / 二维码）的验证

1.3.0 开发期间这台构建机上的 wine 环境已不可用（32 位进程报 kernel32 加载失败，win64 前缀卡在 wineboot），
所以这一版改用"算法级 + 静态一致性"两类可复现证据，端到端留给真机：

| 验证项 | 方法 | 结果 |
|---|---|---|
| 二维码编码正确性 | `tools/qr_selftest.sh`：自研编码器 → PBM → PNG → `zbarimg` 解码比对原文，覆盖 v1~v6、中文 UTF-8、134 字节上限 | ✅ 8/8 |
| 二维码与参考实现一致 | Python `qrcode`（强制字节模式、逐 mask）与产物**逐模块比对** | ✅ 差异 0 |
| v1 协议实现完整性 | `tools/v1_check.py`：17 条按 LocalSend 1.11.0 源码核实的断言（双栈路由、扁平 map、令牌一次性、IP 认会话、412、老 fileType、404 回退） | ✅ 17/17 |
| 多语言表完整性 | `tools/gen_lang.py`：扫描所有 `TR("…")`，缺翻译即失败 | ✅ 224/224，占位符 0 处不一致 |
| 导入表 / 子系统 / 无 CRT | `objdump -p` 与链接参数 | ✅ 子系统 4.00，仅 7 个 Win95 DLL |
| v1 端到端互通 | 需要老客户端与可运行的 Windows | ⚠️ 本机无法执行，待真机 |

第一次在老机器上跑时，建议先看"关于"框和状态栏是否正常，再试传一个小文件。

### 4.2 1.3.2（协议 2.2 互通）的真机实测

1.3.0 报"最新版 LocalSend 发现不了、也传不了文件"，定位到 5 个根因（路由前缀长度写死 19 而实际 18、
不认 chunked 请求体、版本号还是 2.0、fileId 必须 UUID 而旧实现 16 字节被截断、组播只走默认网卡）。
修完后在**真实 Windows 11 PC** 上用 **LocalSend 官方 CLI 1.19.1（协议 2.2）** 做互操作验证：

| 验证项 | 方法 | 结果 |
|---|---|---|
| 被发现（广播） | 官方 CLI 扫描，日志出现 `D XPSend-TEST (192.168.3.35)` | ✅ |
| 官方 → XPSend 传文件 | `ls-cli send --to XPSend-TEST payload3.bin`（3 MB） | ✅ `Sent 1 file (3.1 MB, took 2s)`，落盘 SHA-256 `BBD05CF6…21E5` 与源一致 |
| v2 端点 | `GET /info`、`POST register`、`prepare-upload`、`upload`（chunked + `Expect: 100-continue`） | ✅ e2e 脚本全绿 |
| 令牌一次性 | 重放同一 token | ✅ 403 |
| XPSend → 官方格式收端 | 模拟收端校验请求体：fileId 为 36 字符 UUID，sessionId/token/字节/sha256 全对 | ✅ |
| 真机手机 → XPSend | 同一网段手机上的 LocalSend 发送 1.7 MB JPEG | ✅ 完整落盘 |
| v1 端点 / 语言表 / 导入表 | `tools/v1_check.py`、`tools/gen_lang.py`、`objdump -p` | ✅ 17/17、224/224、子系统 4.00 |


### 4.3 1.3.3 在真实 Windows 95 上的界面实测

1.3.3 修的是只有真机才暴露的三处问题，因此这一轮把程序放进一台**中文版 Windows 95 OSR2 虚拟机**
（VirtualBox，Am79C973 桥接网卡、640×480 / 16 色、128 MB 内存，客人机 192.168.3.84，宿主 Win11 192.168.3.35）实跑：

| 验证项 | 方法 | 结果 |
|---|---|---|
| "添加文件…"能弹出打开框 | 菜单"文件"→"添加文件…" | ✅ 修复前点了没反应（`lStructSize` 88 ≠ Win95 的 76），修复后正常弹出 |
| 中文文件名显示 | 宿主推 `中文 名称 测试.txt`（63 B） | ✅ 确认框、传输列表、日志、落盘文件名四处均正确 |
| 中文文件名落盘 | 同上，接收完成后看目录列表 | ✅ 目录里就是 `中文 名称 测试.txt` |
| 0 字节文件 | 宿主推 `空 文件.txt`（0 B，sha256 `E3B0C442…`） | ✅ 传输列表显示 `0 B / 100%`，日志"接收完成: 空 文件.txt (0 字节)" |
| 与 1.3.3 CLI 互通 | `xpsend.exe --send 192.168.3.84:53317 …` | ✅ `prepare-upload` → `HTTP 200`，落盘字节数一致 |
| 无 CRT / 子系统 | `objdump -p` | ✅ 子系统 4.00，导入表与 1.3.2 完全一致（仍只有 7 个 Win95 DLL） |

实测中还确认了两个 9x 特有的行为，写在这里避免后人重复踩：

- **接收确认框是模态同步弹的**，弹着的时候整个服务线程不 accept 新连接，对端会看到"连接被拒绝"。
  批量接收时要么勾"自动接收"，要么尽快点掉确认框。
- **"保存"目录默认取程序所在目录下的 `received\`**，程序放在子目录里跑，接收目录也跟着往下沉一层
  （`…\received\received\received`），排查"文件到底存哪了"时先看启动日志里的"保存目录"一行。

### 4.4 1.4.x 简易模式与接收链路的 Win95 实测

1.4.0 在同一个主窗口上挂原生 `SysTabControl32`，把"接收 / 发送 / 设置"三页做成与官方 LocalSend 相近的布局；
1.4.1 修了 600 宽默认窗口下"进度"列被省略成 `10…` 的问题。两版都在上面那台 Win95 OSR2 上实跑：

| 验证项 | 方法 | 结果 |
|---|---|---|
| 三页签渲染 | `Ctrl+3` / `Ctrl+2` / `Ctrl+1` 逐页截图 | ✅ 三页控件完整，640×480 下底部按钮行不出屏 |
| 页签与快捷键同步 | `WM_COMMAND 2100/2101/2102` 注入 + 真实按键两种方式 | ✅ 页签选中项与页面一致，`Ctrl+Tab` 可循环 |
| 真实接收（8 MB） | 宿主 `curl` 走 `prepare-upload` → `upload` | ✅ 大字"正在接收"/"接收完成"、进度条、速率、剩余秒数、行状态全部正确 |
| 接收目录自动重建 | `deltree /y c:\temp` 后启动新构建再收 | ✅ `C:\TEMP\RECV14` 被逐级建回，不再出现"无法创建文件" |
| 列宽修复 | 1.4.0 与 1.4.1 各收一次 3 MB | 1.4.0 进度列显示 `10…`；1.4.1 显示 `100%`、`3.0 MB`、状态"已完成" |
| 发布包复测 | 用 GitHub Release 下载的 `XPSend-1.4.1-win32.zip` 在 Win11 宿主上跑 | ✅ 三页签、3 MB 传输、`deep\a\b\c` 三级目录自动创建、MD5 与源一致 |

---

## 5. 故障排查

| 现象 | 原因 | 处理 |
|---|---|---|
| 双击无反应 / 提示"不是有效的 Win32 应用程序" | 用了非本项目的 exe，或子系统版本不对 | 确认 `objdump -p xpsend.exe | grep -i subsystem` 显示 `4.00` |
| 启动即弹"无法初始化 Winsock" | 95 上没装 TCP/IP | 控制面板→网络→添加→协议→TCP/IP |
| "端口被占用" | 53317 已被别的程序（含另一个 XPSend）占用 | `--port 53318`，或改 ini |
| 看不到对方设备 | 广播被防火墙/隔离策略拦，或跨网段 | 用"设备→手动添加 IP"，或放行 UDP 53317 |
| 能发现但发送被拒 | 对端是官方 LocalSend 且强制 TLS | 见 [PROTOCOL.md](PROTOCOL.md) 的差异说明；在可信内网里改用 XPSend 对 XPSend |
| 中文变方块 | 英文版 95/98 无中文字体 | 安装中文字体（如 SimSun）即可，功能不受影响 |
| 日志出现 "TLS 握手失败" | 对端不是 TLS 客户端（老版本只讲明文），或对端 TLS 版本过低 | 程序会自动退回明文重连；若频繁出现且对端确实是 XPSend，检查双方 `tls=` 是否一致 |
| 想彻底不用 TLS | — | `xpsend.ini` 里 `tls=0`，之后只收发明文 |

## 6. 1.3.0 新增能力对老系统的要求

| 能力 | 依赖 | 最低系统 | 备注 |
|---|---|---|---|
| v1 老协议 | 无新增依赖 | 95 RTM | 纯 HTTP 路由，同一 socket |
| 中英双语 | 静态表 + `GetUserDefaultUILanguage`（动态解析） | 95 RTM | 9x 无该 API，退回 `GetSystemDefaultLangID` |
| 二维码 | `gdi32` `FillRect` / `FrameRect` | 95 RTM | 自绘窗口，不用 GDI+ / 图片解码 |
| 语言切换后自重启 | `WinExec` | 95 RTM | 只重启自己，不弹 UAC |

