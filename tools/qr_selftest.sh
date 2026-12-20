#!/bin/sh
# 二维码自测：把 qr_dump 生成的 PBM 转 PNG 后用 zbar 解码，逐条比对原文。
# 依赖：gcc、python3 + Pillow、zbarimg（Linux 侧测试用，不参与 Windows 构建）
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=${TMPDIR:-/tmp}
gcc -O2 -I "$ROOT/src" "$ROOT/tools/qr_dump.c" "$ROOT/src/xpqr.c" -o "$OUT/qr_dump"
python3 - "$OUT" <<'PY'
import subprocess, sys
from PIL import Image
out = sys.argv[1]
cases = [
    ("v1 短文本", "hi"),
    ("v1 地址", "http://192.168.1.5:53317/"),
    ("v2", "x" * 20),
    ("v3", "x" * 40),
    ("v4 中文", "本机地址 http://10.0.0.2:53317/"),
    ("v5", "y" * 100),
    ("v6 两块交织", "http://192.168.1.23:53317/" + "c" * 105),
    ("v6 上限", "z" * 134),
]
ok = 0
for name, txt in cases:
    p = subprocess.run([out + "/qr_dump", txt], capture_output=True, text=True)
    if p.returncode != 0:
        print("%-12s 编码失败" % name); continue
    rows = [l for l in p.stdout.split("\n")[2:] if l.strip()]
    grid = [[int(c) for c in l.split()] for l in rows]
    img = Image.new("L", (len(grid), len(grid)))
    img.putdata([0 if v else 255 for r in grid for v in r])
    png = out + "/qr_case.png"
    img.resize((len(grid) * 8, len(grid) * 8), Image.NEAREST).save(png)
    r = subprocess.run(["zbarimg", "--quiet", "--raw", png], capture_output=True, text=True)
    got = r.stdout.strip()
    good = (got == txt)
    ok += 1 if good else 0
    print("%-12s %2d 模块  %s" % (name, len(grid) - 8, "解码一致" if good else "解码不符: " + got[:40]))
print("通过 %d/%d" % (ok, len(cases)))
sys.exit(0 if ok == len(cases) else 1)
PY
