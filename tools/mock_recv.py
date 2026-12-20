#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""XPSend 发送端（客户端）对端模拟器。

模拟一个 LocalSend 2.2 对端（明文 HTTP），用来验证 XPSend 作为**发送方**时
产出的请求是否符合官方协议：
  GET  /api/localsend/v2/info            → 200 自述
  POST /api/localsend/v2/register         → 200 回执
  POST /api/localsend/v2/prepare-upload   → 200 {sessionId, files:{id:token}}
  POST /api/localsend/v2/upload?...       → 收文件 200

用法： python mock_recv.py --port 53500 --save-dir <dir> [--timeout 30]
退出码 0 表示全部符合预期。
"""

import argparse
import hashlib
import json
import os
import socket
import sys
import threading
import time

STATE = {"ok": True, "notes": []}


def note(cond, msg):
    print(("  PASS  " if cond else "  FAIL  ") + msg, flush=True)
    if not cond:
        STATE["ok"] = False


def read_headers(f):
    line = f.readline()
    if not line:
        return None
    method, path, _ = line.decode("latin-1").split(" ", 2)
    hdrs = {}
    while True:
        ln = f.readline()
        if ln in (b"\r\n", b"\n", b""):
            break
        k, _, v = ln.decode("latin-1").partition(":")
        hdrs[k.strip().lower()] = v.strip()
    return method, path, hdrs


def read_body(f, hdrs):
    if hdrs.get("transfer-encoding", "").lower() == "chunked":
        out = b""
        while True:
            size_line = f.readline().strip()
            if not size_line:
                break
            n = int(size_line.split(b";")[0], 16)
            if n == 0:
                f.readline()
                break
            out += f.read(n)
            f.read(2)
        return out
    n = int(hdrs.get("content-length", "0"))
    return f.read(n) if n else b""


def respond(w, code=200, obj=None, body=b"", ctype="application/json"):
    reason = {200: "OK", 204: "No Content", 400: "Bad Request",
              403: "Forbidden", 404: "Not Found"}.get(code, "OK")
    head = "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %d\r\nConnection: close\r\n\r\n" % (
        code, reason, ctype, len(body))
    w.write(head.encode() + body)
    w.flush()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=53500)
    ap.add_argument("--save-dir", required=True)
    ap.add_argument("--timeout", type=int, default=40)
    a = ap.parse_args()
    os.makedirs(a.save_dir, exist_ok=True)

    srv = socket.socket()
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("0.0.0.0", a.port))
    srv.listen(8)
    srv.settimeout(a.timeout)

    self_info = {"alias": "mock-recv", "version": "2.2", "deviceModel": "python",
                 "deviceType": "headless", "fingerprint": "MOCK" + "0" * 60,
                 "port": a.port, "protocol": "http", "download": False}
    session = {"sid": "mock-session-0001", "files": {}, "tokens": {}}
    received = []

    end = time.time() + a.timeout
    while time.time() < end:
        try:
            conn, addr = srv.accept()
        except socket.timeout:
            break
        conn.settimeout(20)
        f = conn.makefile("rb")
        w = conn.makefile("wb")
        try:
            req = read_headers(f)
            if not req:
                continue
            method, path, hdrs = req
            body = read_body(f, hdrs)
            base = path.split("?")[0]
            print("REQ %s %s  body=%dB" % (method, path, len(body)), flush=True)

            if base.endswith("/info"):
                respond(w, 200, body=json.dumps(self_info).encode())
            elif base.endswith("/register"):
                try:
                    j = json.loads(body or b"{}")
                except Exception:
                    j = {}
                note(bool(j.get("alias")), "register 带 alias")
                note(j.get("version") == "2.2", "register version=2.2 (%s)" % j.get("version"))
                note(j.get("protocol") in ("http", "https"), "register 带 protocol")
                respond(w, 200, body=json.dumps({"alias": "mock-recv", "version": "2.2"}).encode())
            elif base.endswith("/prepare-upload"):
                j = json.loads(body.decode("utf-8"))
                info = j.get("info") or {}
                files = j.get("files") or {}
                note(bool(info.get("alias")), "prepare 带 info.alias")
                note(bool(files), "prepare 带 files")
                for fid, meta in files.items():
                    note(bool(meta.get("fileName")), "file %s 有 fileName" % fid)
                    note(int(meta.get("size", -1)) >= 0, "file %s 有 size" % fid)
                    note(bool(meta.get("fileType")), "file %s 有 fileType (%s)" % (fid, meta.get("fileType")))
                    note(len(fid) == 36, "fileId 是 UUID 形状 (%d 字符)" % len(fid))
                    session["files"][fid] = meta
                    session["tokens"][fid] = "tok-" + fid[:8]
                respond(w, 200, body=json.dumps({
                    "sessionId": session["sid"],
                    "files": session["tokens"]}).encode())
            elif base.endswith("/upload"):
                q = path.split("?", 1)[1] if "?" in path else ""
                kv = dict(p.split("=", 1) for p in q.split("&") if "=" in p)
                fid = kv.get("fileId", "")
                note(kv.get("sessionId") == session["sid"], "upload sessionId 正确")
                note(kv.get("token") == session["tokens"].get(fid), "upload token 正确")
                meta = session["files"].get(fid, {})
                name = meta.get("fileName", "unknown.bin")
                path_out = os.path.join(a.save_dir, os.path.basename(name))
                with open(path_out, "wb") as fp:
                    fp.write(body)
                got = hashlib.sha256(body).hexdigest().upper()
                note(len(body) == int(meta.get("size", -1)), "收到的字节数与会话一致 (%d)" % len(body))
                if meta.get("sha256"):
                    note(got == meta["sha256"].upper(), "sha256 一致")
                received.append(path_out)
                print("SAVED %s (%d B)" % (path_out, len(body)), flush=True)
                respond(w, 200, body=b"")
            else:
                respond(w, 404, body=b"")
        except Exception as e:
            print("ERR", e, flush=True)
        finally:
            try:
                f.close(); w.close(); conn.close()
            except Exception:
                pass

    note(len(received) > 0, "至少收到一个文件")
    print("RESULT:", "PASS" if STATE["ok"] else "FAIL", flush=True)
    return 0 if STATE["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
