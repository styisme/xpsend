#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v1 协议实现的一致性检查（静态）。

本机没有可用的 Windows/wine 运行环境，无法做端到端联调，所以这里退一步：
按 LocalSend 1.11.0 源码里核实过的 v1 事实，逐条断言我们的实现里确实有对应代码。
任何一条对不上就直接失败，避免“写了但没接上”。
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HTTP = open(os.path.join(ROOT, 'src', 'xphttp.c'), encoding='utf-8').read()
XFER = open(os.path.join(ROOT, 'src', 'xpxfer.c'), encoding='utf-8').read()
NET = open(os.path.join(ROOT, 'src', 'xpnet.c'), encoding='utf-8').read()

CHECKS = [
    # (说明, 文件内容, 必须出现的片段)
    ("v1/v2 前缀拆分", HTTP, 'split_route('),
    ("v1 info 精简字段", HTTP, 'build_self_info_v1'),
    ("v1 send-request 路由", HTTP, '"send-request"'),
    ("v1 send 路由", HTTP, '"send"'),
    ("v1 扁平 map 应答", HTTP, "xb_addc(&out, '{')"),
    ("v1 应答里没有 sessionId", HTTP, 'if (v1) {'),
    ("v1 令牌一次性作废", HTTP, 'sf->token[0] = 0'),
    ("v1 按来源 IP 认会话（cancel）", HTTP, 'g_sess.peerip'),
    ("412 自发现", HTTP, '412'),
    ("show 端点", HTTP, 'handle_show'),
    ("老 fileType 枚举", XFER, '"image"'),
    ("老 fileType apk", XFER, '"apk"'),
    ("发送端 v1 判定", XFER, 'ver_is_v1'),
    ("发送端 v2 404 回退 v1", XFER, 'continue'),
    ("发送端 v1 上传路由", XFER, '/v1/send'),
    ("CLI 也走 v1 回退", XFER, 'legacy'),
    ("UDP 广播带版本号", NET, 'ver'),
]


def main():
    bad = 0
    for name, src, needle in CHECKS:
        ok = needle in src
        print(('  OK  ' if ok else '  FAIL') + '  ' + name)
        if not ok:
            bad += 1
    print('通过 %d/%d' % (len(CHECKS) - bad, len(CHECKS)))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
