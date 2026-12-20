[简体中文](README.md) | **English**

# XPSend

> A native Win32 implementation of the LocalSend protocol. **One 230 KB EXE that runs from Windows 95 all the way to Windows 11** — no .NET, no VC++ runtime, no CRT, with TLS 1.2 compiled in.

[![Build win32](https://github.com/styisme/xpsend/actions/workflows/build.yml/badge.svg)](https://github.com/styisme/xpsend/actions/workflows/build.yml)
[![Version](https://img.shields.io/badge/version-1.3.3-512BD4)]()
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)
[![Made with AI](https://img.shields.io/badge/made%20with-AI-FF6B6B)](docs/AI_DISCLOSURE.md)
[![Platform](https://img.shields.io/badge/platform-Windows%2095%20~%2011-brightgreen)]()

---

## ⚠️ AI Disclosure

> **This project was largely developed with the help of large language models. A human defines requirements, verifies on real machines, reviews and publishes.**
>
> Scope and known risks: [docs/AI_DISCLOSURE.md](docs/AI_DISCLOSURE.md). Follows the [AI development guidelines](https://github.com/styisme/ai-development-guidelines).

---

## 📦 Version and lineage

Current version: **v1.3.3** (`versionCode 10303`; the single source of truth is [CHANGELOG.md](CHANGELOG.md), injected by `tools/stamp-version.sh` into sources, resources, title bar, about box and the HTTP `User-Agent`).

XPSend is an **independent Win32 implementation** of the LocalSend protocol, written from scratch; the official app's source (Apache-2.0) was not copied — only the protocol is shared. See [LICENSE-LocalSend](LICENSE-LocalSend). Sibling implementations: [OldSend](https://github.com/styisme/oldsend), [WatchSend](https://github.com/styisme/watchsend) (Android / Wear OS) and [lspy](https://github.com/styisme/lspy) (Python CLI).

---

## ✨ Features

### 🌐 Protocol and discovery
- **v1 + v2 dual stack**: v2.2 aligned with official 1.19.1, while answering the legacy v1 endpoints (`send-request` / `send` / `cancel` / `show`) in the same process; senders pick the route per peer version and fall back on 404.
- **Multicast + per-interface directed broadcast**: `224.0.0.167:53317`, announcing immediately at start, every 2 s for the first 30 s, then every 5 s, with `IP_MULTICAST_IF` set per interface.
- **Answers other people's announcements** with `POST register`, so a peer's "refresh" sees you instantly.
- **Manual direct connect** with `IP[:port]` when multicast is blocked by AP isolation or across subnets.

### 🛡️ Transfer and security
- **TLS 1.2 built in** (static mbedTLS): no dependency on system SChannel, so Windows 95 and Windows 11 get the same crypto. Plain and encrypted traffic share the port; legacy peers fall back to HTTP automatically.
- **Fingerprint = certificate SHA-256**, as the protocol requires for HTTPS.
- **PIN pairing** with official `?pin=` / `401` semantics.
- **SHA-256 verification** on receive, `422` + delete on mismatch.
- **Never overwrites**: sanitized names with automatic `(n)` suffixes.
- **Browser share page**: `GET /` lists shared files as HTML, with escaping and a PIN form.

### 🖥️ Classic Win32 UI and desktop integration
- **7 DLLs only**: `kernel32 user32 gdi32 comctl32 comdlg32 shell32 advapi32 wsock32`, all present since Windows 95 RTM.
- Classic grey dialogs (group boxes, list views, status bar), system fonts from MS Sans Serif to Segoe UI.
- Drag & drop (files, multiple files, whole directories), tray icon, run at startup, completion sound, transfer history.
- Instant speed and ETA sampling every 250 ms.
- **Chinese + English UI** (`lang=auto|zh|en`), 206 static entries, coverage checked by `tools/gen_lang.py`.
- **QR code of the local address** with a self-written encoder (byte mode / ECC-L / v1–v6).
- **Simple mode (1.4.0)**: an official-LocalSend-style three-tab layout (Receive / Send / Settings) with `Ctrl+1/2/3` page switching, toggled from the Device menu or `simple_ui=1`, switchable with the classic group-box layout at any time.

### 🧰 CLI and automation
- `--send` headless send, `--serve` headless receiver, `--share` publish a download URL, `--min` start minimized; exit codes 0–4 for scripting.
- One command to stamp a new version everywhere: `tools/stamp-version.sh --bump patch|minor|major`.

### 🕰️ Legacy Windows support (the point of this project)
- Runs on **Windows 95 OSR1 and newer** (95 / 98 / ME / NT4 / 2000 / XP / Vista / 7 / 8 / 8.1 / 10 / 11). Per-API minimum versions and fallbacks: [docs/COMPAT.md](docs/COMPAT.md).
- **Real Windows 95 evidence since 1.3.3**: startup, discovery, receive confirmation, Chinese file names on disk, 0-byte files and the open-file dialog were all verified in a Chinese Windows 95 OSR2 VM ([docs/COMPAT.md](docs/COMPAT.md) §4.3).

---

## 📱 Quick start

1. Grab `XPSend-<version>-win32.zip` from [Releases](https://github.com/styisme/xpsend/releases), unzip, run `xpsend.exe` anywhere.
2. First run creates `xpsend.ini` and a `received\` folder next to the EXE; the status bar shows `● 服务运行中 192.168.1.23:53317`.
3. Peers running XPSend or LocalSend on the same subnet appear within seconds.
4. Send by dragging files into the window, "Add file", or double-clicking a device. Receiving pops a confirmation dialog unless "auto accept" is on or the peer is trusted.

**Peer has nothing installed?** *File → Share queue as download link* publishes `http://your-ip:53317/`; any browser can download from it.

Full manual (every button, every ini key, custom certificates, feature comparison table): **[docs/USER_GUIDE_zh.md](docs/USER_GUIDE_zh.md)** (Chinese).

---

## 🧰 Command line

```
xpsend.exe                             main window, listening immediately
xpsend.exe --version                   version / build stamp / version code
xpsend.exe --send <IP[:port]> <files>  headless send
xpsend.exe --serve                     headless receiver
xpsend.exe --share <files>             serve files as a download page (prints the URL)
xpsend.exe --min                       start minimized

optional: --port --save --log --pin --autoaccept
```

```bat
xpsend.exe --send 192.168.1.5 D:\report.docx D:\photos\*.jpg
xpsend.exe --serve --save D:\inbox --log D:\xpsend.log --autoaccept
xpsend.exe --share D:\public\
```

| Exit code | Meaning |
| --- | --- |
| 0 | success |
| 1 | Winsock init failed |
| 2 | bad command line |
| 3 | send failed (rejected, connection lost, unreadable file) |
| 4 | port in use / listen failed |

---

## 🛠️ Build and test

A Linux (or WSL) host plus the mingw-w64 i686 cross toolchain is all you need:

```bash
sudo apt-get install gcc-mingw-w64-i686 binutils-mingw-w64-i686
tools/build.sh                # produces build/xpsend.exe (~230 KB)
XP_DEBUG=1 tools/build.sh     # keep symbols for gdb / winedbg
tools/stamp-version.sh --set 1.3.4   # stamp a version, then rebuild
```

Notable flags: `-nostdlib -nostartfiles -nodefaultlibs` (no CRT at all),
`-Wl,-e,_XPEntry -Wl,--subsystem,windows:4.0` (subsystem version Windows 95/NT4 loaders accept),
`-finput-charset=UTF-8 -fexec-charset=GBK` (UTF-8 sources, GBK output so Chinese text is correct on 95–11).

Verification helpers in `tools/`: `e2e_peer.py` (v2 endpoints end to end), `v1_check.py` (17 assertions against LocalSend 1.11.0 semantics), `qr_selftest.sh` (encoder → PBM → PNG → `zbarimg` round trip), `gen_lang.py` (translation coverage), `mock_recv.py` (fake receiver).

---

## 🚧 Risks and limitations

1. **Heavy AI involvement**: code, docs and test scripts are AI-assisted; a human verifies on real machines. Do not treat this as an audited implementation.
2. **Encryption yes, authentication no**: TLS 1.2 defeats passive sniffing, but the self-signed certificate chain is not verified (the official app behaves the same in P2P). Active impersonation is not prevented — ship your own `xpsend.crt/xpsend.key` and pin the fingerprint if you care.
3. **PIN only stops misclicks**: it is visible on the wire in plaintext mode.
4. **Interop verified against LocalSend 1.19.1 (protocol 2.2)**; older official clients land on the v1 endpoints (semantics aligned with 1.11.0 sources) but there is no end-to-end evidence for 1.10 and older.
5. **Chinese and English UI only**, Chinese encoded as GBK; on an English Windows 95 without Chinese fonts the dialogs show boxes, but functionality is unaffected.
6. **IPv4 only**, single-file serial upload, no resume (the official app has none either), at most 64 files per session.
7. **The share page is plain HTTP** (required by the protocol — browsers will not accept a self-signed cert), so do not treat it as a confidential channel.

---

## 📚 Documentation

- [CHANGELOG.md](CHANGELOG.md) — version history
- [CONTRIBUTING.md](CONTRIBUTING.md) — dev environment, protocol implementation, contribution rules, troubleshooting
- [docs/USER_GUIDE_zh.md](docs/USER_GUIDE_zh.md) — full user manual (Chinese)
- [docs/PROTOCOL.md](docs/PROTOCOL.md) — protocol details and differences from the official app
- [docs/COMPAT.md](docs/COMPAT.md) — compatibility matrix and real-machine evidence
- [docs/DEVELOPMENT_CONSTRAINTS.md](docs/DEVELOPMENT_CONSTRAINTS.md) — environment constraints and test coverage
- [docs/AI_DISCLOSURE.md](docs/AI_DISCLOSURE.md) — AI involvement and risks

---

## 📜 License

Code under the [MIT license](LICENSE). Protocol compatibility notes: [LICENSE-LocalSend](LICENSE-LocalSend) — independent implementation, no official source copied.

Third-party: `third_party/mbedtls/` is [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) 3.6.2, Apache-2.0, license and copyright notices kept alongside the sources.
