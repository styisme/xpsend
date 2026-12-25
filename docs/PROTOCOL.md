# 协议说明：XPSend 与 LocalSend v1/v2 的关系

XPSend 自己实现了 HTTP/1.1 服务端与客户端（不用 WinHTTP，也不用 WinInet），外层 TLS 1.2 由内置的 mbedTLS 提供（不用系统 SChannel），讲的是 **LocalSend v2 的接口约定**。同一网段里，XPSend 与官方 LocalSend 能互相看见、互相传文件，差异见第 4 节。

---

## 1. 端口与发现

| 项目 | 值 |
|---|---|
| TCP 53317 | HTTP API，**同一端口同时接受 TLS 与明文**（按首字节判断） |
| UDP 53317 | 设备发现 |
| 组播地址 | `224.0.0.167`（LocalSend 约定） |
| 广播地址 | `255.255.255.255` + **逐网卡**该网段广播地址（如 `192.168.1.255`）+ 逐网卡组播 |
| 广播周期 | 启动立即一次；前 30 秒每 2 秒；之后每 5 秒（官方扫描窗口只有几秒，慢于此会“发现不了”） |
| 设备淘汰 | 90 秒没再收到即从列表移除 |
| 设备表上限 | 64 |

发现报文是一个 UDP JSON，与 `/info` 的返回体相同，只多一个 `"announce": true`：

```json
{
  "alias": "DESKTOP-XP",
  "version": "2.2",
  "deviceModel": "XPSend 1.4.1",
  "deviceType": "desktop",
  "fingerprint": "118375908FBF8C68...B13C01",
  "port": 53317,
  "protocol": "https",
  "download": false,
  "announce": true
}
```

`fingerprint` 在 HTTPS 模式下**必须是服务证书的 SHA-256**（官方客户端靠它认设备、过滤“发现自己”）；明文模式才是随机串。
`download` 为 `true` 表示本机正挂着分享会话，对端可以走第 2.7 节的反向下载 API。

收到报文后：指纹与本机相同视为自己，丢弃；否则按"同 IP → 同指纹 → 空槽"的顺序落表，界面随之刷新。

**要回应。** 官方模型是"听到 announce 就向对方 register 一次"，对方（LocalSend 的刷新按钮）才立刻看到你。
XPSend 同样回一个 `POST /api/localsend/v2/register`（每来源 IP 5 秒冷却，避免广播风暴）。

组播加入失败（老系统/受限网络）不报错，只靠广播，功能不受影响。

---

## 2. HTTP 接口

### 2.1 `GET /api/localsend/v2/info`

返回本机信息，结构与上面的发现报文一致（`announce:false`）。

```json
{"alias":"DESKTOP-XP","version":"2.2","deviceModel":"XPSend 1.4.1","deviceType":"desktop",
 "fingerprint":"0011...EEFF","port":53317,"protocol":"http","download":false,"announce":false}
```

### 2.2 `POST /api/localsend/v2/register`

请求体与本机信息同结构。用于"手动添加 IP"时向对方自我介绍，对方把你加进设备表并回一份自己的信息。

返回：`200` + 对方信息 JSON。

### 2.3 `POST /api/localsend/v2/prepare-upload[?pin=1234]`

请求体：

```json
{
  "info": { "alias":"WIN98", "version":"2.2", "deviceModel":"XPSend 1.4.1",
            "deviceType":"desktop", "fingerprint":"...", "port":53317,
            "protocol":"http", "download":false },
  "files": {
    "2f1c9a54-8c3e-4f0a-9b2d-7d5e41a3b6c8": {
      "id":"2f1c9a54-8c3e-4f0a-9b2d-7d5e41a3b6c8",
      "fileName":"报告.docx", "size":24576, "fileType":"application/msword",
      "sha256":"49AD46B3...46D171" },
    "9a7e4b31-5d2c-4c8f-a1b6-3f0e2c9d7a45": {
      "id":"9a7e4b31-5d2c-4c8f-a1b6-3f0e2c9d7a45",
      "fileName":"a.jpg", "size":102400, "fileType":"image/jpeg" }
  }
}
```

接收方处理：

1. 解析文件名只取 basename，`\/:*?"<>|` 与控制字符替换为 `_`，防目录穿越；
2. 目标目录已有同名文件时自动改名 `文件名 (1).ext`、`(2)`……；
3. 本机设了 PIN 而请求没带对 `?pin=`，直接回 `401`（解析正文之前就拒）；
4. 未勾"自动接收"、且对方不在信任列表时弹确认框（列出文件名与总大小），拒绝则回 `403`；
5. 对端给了 `sha256` 就记下来，第 2.4 步边收边算，收完不一致回 `422` 并删掉残件；
6. 接受则生成 `sessionId`（16 字节随机，十六进制）与每文件一个 `token`（8 字节随机），回：

```json
{"sessionId":"b9bd0bf49c3e139224b25f2581177d5c",
 "files":{"2f1c9a54-8c3e-4f0a-9b2d-7d5e41a3b6c8":"a1b2c3d4e5f60718",
          "9a7e4b31-5d2c-4c8f-a1b6-3f0e2c9d7a45":"..."}}
```

返回码：`200` 接受 / `400` 没有文件 / `401` 缺 PIN 或 PIN 错 / `403` 拒绝。

### 2.4 `POST /api/localsend/v2/upload?sessionId=&fileId=&token=`

请求体是文件原始字节（`Content-Type: application/octet-stream`），边收边写盘，不整文件进内存。

**官方客户端发的其实是 chunked。** LocalSend 用 `wrap_stream` 上传，通常没有 `Content-Length`，而是
`Transfer-Encoding: chunked`，并且先发 `Expect: 100-continue`。所以 XPSend 三种都收：

- 有 `Content-Length`：按长度读；
- chunked：逐块解析（`XBODY` 迭代器，消费块尾 CRLF、丢弃 trailer）；
- `Expect: 100-continue`：立刻回 `HTTP/1.1 100 Continue\r\n\r\n` 再看正文。

完整性判断：`Content-Length` 优先，没有就用 `prepare-upload` 里声明的 `size`。

`fileId` 是**标准 UUID v4 文本**（36 字符带连字符）。官方 `cli` 会校验应答里的 key 必须与请求里的
`files` 键完全一致，所以 XPSend 发送端也生成真 UUID，不再用 `f0`/`f1` 这类短串。

| 返回码 | 含义 |
|---|---|
| 200 | 该文件接收完成 |
| 403 | sessionId 不匹配、token 不对、会话不存在 |
| 422 | 收到的字节与对端声明的 sha256 不一致（残件已删） |
| 500 | 无法创建文件（目录不可写、磁盘满） |

校验：`sessionId` 必须等于当前会话；`token` 必须等于该 `fileId` 对应的令牌。不通过直接 403，避免别人猜 URL 往你硬盘上写东西。

### 2.5 `POST /api/localsend/v2/cancel?sessionId=`

发送方中断（用户点"取消"或某文件失败）时通知接收方，接收方清空会话，已落盘的部分文件保留。

### 2.6 `GET /`（分享页）

有分享会话时是**下载页**：列出被共享的文件、大小、逐个的下载链接；设了 PIN 就先给一个输入框。
没有分享时退回状态页：本机名称、端口、所有本机 IPv4 地址，可用来确认服务活着。

页面用 UTF-8 输出，文件名做了 HTML 转义（对端给的名字不能直接进 HTML）。

### 2.7 `POST /api/localsend/v2/prepare-download[?pin=1234]`

反向传输（官方叫 Download API）的清单交换。没有请求体。

```json
{"info":{"alias":"DESKTOP-XP","version":"2.2",...,"download":true},
 "sessionId":"962B191BC991329EA8DA358D",
 "files":{"f0":{"id":"f0","fileName":"hello.txt","size":31,"fileType":"text/plain"}}}
```

返回码：`200` / `401` PIN 不对 / `403` 当前没有分享。

浏览器刷新页面时会带上原来的 `?sessionId=`，语义是"还是那个会话"，这里允许通过。

### 2.8 `GET /api/localsend/v2/download?sessionId=&fileId=[&pin=]`

把文件原样流出去，响应头带 `Content-Length`、`Content-Disposition: attachment`。
`sessionId` 必须与当前分享会话一致（浏览器页面给的链接里就有），`fileId` 不在清单里回 `404`。

分享只走明文 HTTP：浏览器不会为自签名证书放行，协议本身也这么规定。

---

### 2.9 v1 老协议（同时在线）

同一个进程、同一个端口，`/api/localsend/v1/…` 与 `/api/localsend/v2/…` 并存。
v1 的行为按 LocalSend 1.11.0 源码核实（`api_route_builder.dart`、`receive_controller.dart`、`send_provider.dart`）：

| v1 端点 | 对应 v2 | 关键差异 |
|---|---|---|
| `POST /v1/info` | `/v2/info` | 应答只含 `alias / version / deviceModel / deviceType / fingerprint / download`；带 `?fingerprint=<自己>` 时回 `412` |
| `POST /v1/register` | `/v2/register` | 报文相同，无端口字段 |
| `POST /v1/send-request` | `/v2/prepare-upload` | 应答是**扁平 map** `{"<fileId>":"<token>"}`，**没有 sessionId** |
| `POST /v1/send?fileId=&token=` | `/v2/upload` | **不带 sessionId**，只认 `fileId + token` |
| `POST /v1/cancel` | `/v2/cancel` | 允许无 `sessionId`，按来源 IP 认会话 |
| `POST /v1/show` | `/v2/show` | 把对端窗口叫到前面 |

其他 v1 差异：

- **令牌一次性**：`send` 校验通过后立刻作废（`token` 清空），同一 token 重放回 `403`。
- `fileType` 用老枚举名：`image | video | pdf | text | apk | other`（v2 是 MIME）。
- 请求体里没有 `sha256` 字段，收端不做校验（v1 规范里没有）。
- 发端判定：对端 `info.version` 为 `"1.0"` 直接走 v1；版本未知时先试 v2，**收到 404 改走 v1 重试一次**（`src/xpxfer.c`，CLI 同规则）。

## 3. 一次完整传输的时序

```
发送方                                    接收方
  |  ---- POST /prepare-upload  --------->  |  解析文件表、算目录名
  |  <--- 200 {sessionId, files:{id:token}} |  （必要时弹确认框）
  |  ---- POST /upload?sessionId=&fileId=0&token=...  -->  | 校验 → 写盘 → 进度
  |  <--- 200                              |
  |  ---- POST /upload?...fileId=1&token=... ---------->  |
  |  <--- 200                              |
  |   （失败/取消时）POST /cancel?sessionId= -->          |  清空会话
```

客户端行为细节：

- socket 收发超时 8 秒（`SO_RCVTIMEO`/`SO_SNDTIMEO`），连不上或对端长时间无响应即失败；
- 单文件流式上传，读写块 64 KB；
- 发送线程串行处理队列里状态为"待发送"的条目；
- 日志里记录每一步，便于在 95 那种没有调试器的机器上排错（`--log` 可留档）。

---

## 4. 传输安全（TLS）

XPSend 自带 TLS 1.2：mbedTLS 静态编进 EXE，**不依赖系统 SSL 库**，所以 Win95 和 Win11 的加密能力完全一致。

| 项目 | 取值 |
|---|---|
| 协议版本 | TLS 1.2（不开 TLS 1.3、SSLv3） |
| 密钥交换 | ECDHE-RSA（P-256）、RSA |
| 加密套件 | AES-128-GCM / AES-256-GCM |
| 摘要 | SHA-256 |
| 证书 | RSA-2048 自签名，内置或用户提供（`xpsend.crt`/`xpsend.key`） |
| 证书校验 | **不校验**（`VERIFY_NONE`），与官方 LocalSend 的 P2P 策略一致 |
| 随机数 | `CryptGenRandom`（动态加载），不可用时退回多源混合 |

### 4.1 同一端口跑两种协议

LocalSend 生态里既有要求 HTTPS 的新客户端，也有只会明文的老实现（比如 1.0 版的 XPSend）。为了不牺牲任何一方，服务端在 accept 之后窥探首字节：

- 首字节 `0x16` → TLS ClientHello，走 mbedTLS 握手；
- 其他（`G`/`P`…） → 按明文 HTTP 解析。

客户端侧则按对端在 `/info`、公告报文里声明的 `protocol` 决定：`https` 走 TLS，`http` 走明文；目标未知时（例如手动填 IP 探测）先试 TLS，失败再退回明文重连。日志会分别记成 `HTTPS POST …` 和 `HTTP POST …`，一眼能看出这条连接加没加密。

### 4.2 与官方 LocalSend 的差异

| 项目 | 官方 LocalSend | XPSend | 影响 |
|---|---|---|---|
| 传输加密 | HTTPS，自签名证书（Dart/BoringSSL） | HTTPS，自签名证书（mbedTLS） | 都能加密；对端是否接受自签名证书取决于其版本策略 |
| TLS 版本 | 1.2 / 1.3 | 仅 1.2 | 现代对端均支持 1.2，无实际影响 |
| 证书校验 | 客户端忽略证书错误 | 同 | — |
| PIN 码 | 可选"需要 PIN" | 有，同语义（`?pin=`，401） | 一致 |
| 设备指纹 | HTTPS 下为证书 SHA-256 | 同 | 官方客户端能正确识别、记忆 |
| 组播发现地址 | `224.0.0.167` | 相同 | 兼容 |
| 设备信息字段 | 相同 | 相同 | 兼容 |
| prepare/upload 接口 | 相同路径与语义 | 相同 | 兼容 |
| 分享链接 `/download` | 有 | 有（`download:true` 时） | 浏览器/官方客户端都能拉 |
| v1 协议 | 兼容但默认 v2 | 同进程双栈（v1 + v2 都应答） | 老客户端（≤1.11）也能互传 |
| 文件类型 | 真实 MIME | 真实 MIME（50 种常见扩展名） | 对方图标/预览正确 |
| SHA-256 校验 | 可选字段，收端校验 | 发端必算，收端必校（422） | 传坏能立刻发现 |

### 4.3 用 curl 手工验证

程序跑起来后，可以在任何一台机器上验证服务端：

```bash
# 看设备信息（TLS 与明文都行，二选一）
curl -k https://192.168.1.23:53317/api/localsend/v2/info
curl    http://192.168.1.23:53317/api/localsend/v2/info

# 一个文件走完整流程（不需要装 XPSend；对方设了 PIN 就在 URL 后加 ?pin=1234）
curl -sk -X POST https://192.168.1.23:53317/api/localsend/v2/prepare-upload \
  -H "Content-Type: application/json" \
  -d '{"info":{"alias":"curl","version":"2.2","deviceModel":"curl","deviceType":"desktop",
       "fingerprint":"AAAABBBBCCCCDDDDEEEEFFFF00001111","port":53317,"protocol":"http","download":false},
       "files":{"8c1f2a34-6b7d-4e90-8a12-5d3c9f0e7b61":{"id":"8c1f2a34-6b7d-4e90-8a12-5d3c9f0e7b61",
        "fileName":"t.txt","size":5,"fileType":"text/plain"}}}'
# 键名就是 fileId，返回里会带 sessionId 与对应 token，然后：
curl -k -X POST "https://192.168.1.23:53317/api/localsend/v2/upload?sessionId=<sid>&fileId=<上面的UUID>&token=<tok>" \
  --data-binary "hello"

# 分享/下载 API（明文，浏览器就是这么用的）
curl http://192.168.1.23:53317/                     # 列共享文件
curl -X POST http://192.168.1.23:53317/api/localsend/v2/prepare-download
curl -OJ "http://192.168.1.23:53317/api/localsend/v2/download?sessionId=<sid>&fileId=f0"   # 分享会话的 fileId 由本机生成，形如 f0/f1，不必是 UUID
```

---

## 5. 实现上的几个取舍

| 取舍 | 原因 |
|---|---|
| 自带 mbedTLS 而不是系统 SChannel | Win9x 的 SChannel 最高 TLS1.0，XP 原生也只有 1.0；要让 95 与 11 用同一份二进制，只能自带密码学实现 |
| 自写 HTTP 而不是 WinHTTP/WinInet | WinHTTP 要 XP SP1 以后；WinInet 在 95 上缺 keep-alive 与超时控制。自己写一个够用的 HTTP/1.1 反而更可控、更小 |
| Winsock 1.1（wsock32）而不是 2.x（ws2_32） | `wsock32.dll` 在 Win95 RTM 与 Win11 上都存在；`ws2_32.dll` 在早期 95 上要单独装升级包 |
| 单会话串行上传 | 简单、内存占用恒定、在老机器上不会因并发线程把 32 MB 内存吃光 |
| 会话/令牌用"时间戳 ^ 进程 ID ^ 栈地址"作种子的线性同余伪随机 | 无 CRT 就没有 `rand()`；种子每次启动都不同，足以防止误撞与随手猜测，但**不是密码学随机**，配合无 TLS 的事实，只适用于可信内网 |
| 接收目录默认 `.\received` | 免安装、绿色，和 95 时代的小工具习惯一致 |
