#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""XPSend 端到端自测（模拟官方 LocalSend 2.2 客户端的行为）。

用途：验证 1.3.1 修掉的三个问题
  1) /api/localsend/v2/* 路由 404（split_route 前缀长度写死 19）
  2) 上传体 Transfer-Encoding: chunked 不收（官方 wrap_stream，无 Content-Length）
  3) 协议版本号还是 2.0

用法：
  python e2e_peer.py --host 192.168.3.35 --port 53399 [--udp-wait 12]
"""

import argparse
import hashlib
import json
import os
import random
import socket
import ssl
import struct
import sys
import time

MCAST = "224.0.0.167"


def ctx():
    c = ssl.create_default_context()
    c.check_hostname = False
    c.verify_mode = ssl.CERT_NONE
    return c


def http(host, port, method, path, body=None, headers=None, timeout=10):
    """发一个请求，返回 (状态码, 头部 dict, body bytes)。"""
    raw = socket.create_connection((host, port), timeout)
    s = ctx().wrap_socket(raw, server_hostname=host)
    hdr = "%s %s HTTP/1.1\r\nHost: %s:%d\r\nConnection: close\r\n" % (method, path, host, port)
    for k, v in (headers or {}).items():
        hdr += "%s: %s\r\n" % (k, v)
    data = body or b""
    if data:
        hdr += "Content-Type: application/json\r\nContent-Length: %d\r\n" % len(data)
    hdr += "\r\n"
    s.sendall(hdr.encode() + data)
    buf = b""
    while True:
        try:
            b = s.recv(65536)
        except Exception:
            break
        if not b:
            break
        buf += b
    s.close()
    head, _, rest = buf.partition(b"\r\n\r\n")
    lines = head.decode("latin-1").split("\r\n")
    code = int(lines[0].split()[1]) if lines and len(lines[0].split()) > 1 else 0
    hd = {}
    for ln in lines[1:]:
        if ":" in ln:
            k, v = ln.split(":", 1)
            hd[k.strip().lower()] = v.strip()
    return code, hd, rest


def chunked_upload(host, port, path, payload, chunk=262144):
    """按官方客户端的方式上传：chunked + Expect: 100-continue。"""
    raw = socket.create_connection((host, port), 10)
    s = ctx().wrap_socket(raw, server_hostname=host)
    req = ("POST %s HTTP/1.1\r\nHost: %s:%d\r\nTransfer-Encoding: chunked\r\n"
           "Expect: 100-continue\r\nContent-Type: application/octet-stream\r\n"
           "Connection: close\r\n\r\n") % (path, host, port)
    s.sendall(req.encode())
    # 读 100 Continue（5 秒内没来就硬发，和 reqwest 行为一致）
    s.settimeout(5)
    interim = b""
    try:
        interim = s.recv(1024)
    except Exception:
        interim = b""
    s.settimeout(30)
    sent = 0
    while sent < len(payload):
        piece = payload[sent:sent + chunk]
        s.sendall(("%x\r\n" % len(piece)).encode() + piece + b"\r\n")
        sent += len(piece)
    s.sendall(b"0\r\n\r\n")
    buf = interim
    while True:
        try:
            b = s.recv(65536)
        except Exception:
            break
        if not b:
            break
        buf += b
    s.close()
    txt = buf.decode("latin-1", "replace")
    code = 0
    for ln in txt.split("\r\n"):
        if ln.startswith("HTTP/"):
            try:
                code = int(ln.split()[1])
            except Exception:
                pass
    return code, ("100" in txt.split("\r\n")[0] if txt else False)


def udp_probe(port, wait):
    """加入组播听 XPSend 的广播，返回 (报文, 原始 JSON 文本)。"""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("", port))
    mreq = struct.pack("4s4s", socket.inet_aton(MCAST), socket.inet_aton("0.0.0.0"))
    s.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP, mreq)
    s.settimeout(1.0)
    end = time.time() + wait
    got = []
    while time.time() < end:
        try:
            data, addr = s.recvfrom(4096)
        except socket.timeout:
            continue
        try:
            got.append((addr[0], json.loads(data.decode("utf-8"))))
        except Exception:
            pass
    s.close()
    return got


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", required=True)
    ap.add_argument("--port", type=int, default=53317)
    ap.add_argument("--udp-wait", type=int, default=0)
    ap.add_argument("--skip-upload", action="store_true")
    a = ap.parse_args()

    ok = True
    def chk(name, cond, extra=""):
        nonlocal ok
        print(("  PASS  " if cond else "  FAIL  ") + name + (("  " + str(extra)) if extra else ""))
        if not cond:
            ok = False

    if a.udp_wait:
        print("[0] 组播广播")
        msgs = udp_probe(a.port, a.udp_wait)
        seen = [m for _, m in msgs]
        chk("收到广播", len(seen) > 0, "条数=%d" % len(seen))
        if seen:
            m = seen[0]
            chk("version=2.2", m.get("version") == "2.2", m.get("version"))
            chk("protocol=https", m.get("protocol") == "https", m.get("protocol"))
            chk("有 fingerprint", bool(m.get("fingerprint")))
            chk("有 port", int(m.get("port", 0)) == a.port, m.get("port"))
            print("       报文: " + json.dumps(m, ensure_ascii=False))

    print("[1] GET /api/localsend/v2/info")
    code, hd, body = http(a.host, a.port, "GET", "/api/localsend/v2/info")
    chk("200", code == 200, code)
    info = {}
    if code == 200:
        try:
            info = json.loads(body.decode("utf-8"))
        except Exception as e:
            print("       JSON 解析失败:", e)
        chk("含 alias", bool(info.get("alias")), info.get("alias"))
        chk("protocol=https", info.get("protocol") == "https", info.get("protocol"))
        chk("含 fingerprint", bool(info.get("fingerprint")))
        print("       " + json.dumps(info, ensure_ascii=False)[:300])

    print("[2] GET /api/localsend/v1/info")
    code1, _, b1 = http(a.host, a.port, "GET", "/api/localsend/v1/info")
    chk("200", code1 == 200, code1)

    print("[3] POST /api/localsend/v2/register")
    me = {"alias": "e2e-probe", "version": "2.2", "deviceModel": "python",
          "deviceType": "headless", "fingerprint": "E2E" + "0" * 61,
          "port": 53399, "protocol": "https", "download": False}
    code, hd, body = http(a.host, a.port, "POST", "/api/localsend/v2/register",
                          json.dumps(me).encode())
    chk("200", code == 200, code)
    reg = {}
    if code == 200:
        try:
            reg = json.loads(body.decode("utf-8"))
        except Exception:
            pass
        chk("回包含 alias", bool(reg.get("alias")), reg.get("alias"))
        chk("回包含 version", bool(reg.get("version")), reg.get("version"))

    if a.skip_upload:
        print("跳过上传测试")
        print("RESULT:", "PASS" if ok else "FAIL")
        return 0 if ok else 1

    print("[4] POST /api/localsend/v2/prepare-upload + chunked 上传")
    payload = os.urandom(700 * 1024)          # 0.7 MB，跨多个分块
    sha = hashlib.sha256(payload).hexdigest().upper()
    prep = {"info": me,
            "files": {"f1": {"id": "f1", "fileName": "e2e-chunked.bin",
                             "size": len(payload), "fileType": "other",
                             "sha256": sha, "preview": None, "metadata": None}}}
    code, hd, body = http(a.host, a.port, "POST", "/api/localsend/v2/prepare-upload",
                          json.dumps(prep).encode())
    chk("200", code == 200, code)
    if code != 200:
        print("       body:", body[:300])
        print("RESULT: FAIL")
        return 1
    pr = json.loads(body.decode("utf-8"))
    sid = pr.get("sessionId") or ""
    files = pr.get("files") or {}
    tok = files.get("f1") or ""
    chk("有 sessionId", bool(sid), sid)
    chk("有 token", bool(tok), tok)

    path = "/api/localsend/v2/upload?sessionId=%s&fileId=f1&token=%s" % (sid, tok)
    code, got100 = chunked_upload(a.host, a.port, path, payload)
    chk("上传 200", code == 200, code)
    chk("回了 100 Continue", got100)

    print("[5] 拒绝重放同一 token")
    code, _, _ = chunked_upload(a.host, a.port, path, b"x")
    chk("403", code == 403, code)

    print("RESULT:", "PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
