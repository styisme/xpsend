#!/usr/bin/env python3
# =============================================================================
#  XPSend 图标生成器
#  生成 4bpp（16 色）ICO：32x32 + 16x16。
#  选 4bpp 而不是 32bpp，是因为 Windows 95/98 的 shell 对 32bpp 图标支持不完整。
# =============================================================================
import os
import struct

PALETTE = [
    (0, 0, 0),        # 0  黑
    (128, 0, 0),      # 1  栗
    (0, 128, 0),      # 2  绿
    (128, 128, 0),    # 3  橄榄
    (0, 0, 128),      # 4  藏青（屏幕）
    (128, 0, 128),    # 5  紫
    (0, 128, 128),    # 6  青
    (192, 192, 192),  # 7  银（机壳）
    (128, 128, 128),  # 8  灰（底座）
    (255, 0, 0),      # 9  红
    (0, 255, 0),      # 10 亮绿（箭头）
    (255, 255, 0),    # 11 黄
    (0, 0, 255),      # 12 蓝
    (255, 0, 255),    # 13 品红
    (0, 255, 255),    # 14 青绿
    (255, 255, 255),  # 15 白
]

BLACK, NAVY, SILVER, GRAY, LIME, TEAL, WHITE = 0, 4, 7, 8, 10, 6, 15


def canvas(n):
    return [[None for _ in range(n)] for _ in range(n)]


def rect(px, x0, y0, x1, y1, c):
    n = len(px)
    for y in range(max(0, y0), min(n, y1 + 1)):
        for x in range(max(0, x0), min(n, x1 + 1)):
            px[y][x] = c


def draw32():
    """在 32x32 网格上画一台 CRT 显示器 + 绿色发送箭头"""
    n = 32
    px = canvas(n)

    # 显示器外框
    rect(px, 4, 3, 27, 22, BLACK)
    rect(px, 5, 4, 26, 21, SILVER)
    # 屏幕
    rect(px, 7, 6, 24, 19, BLACK)
    rect(px, 8, 7, 23, 18, NAVY)
    # 屏幕反光
    rect(px, 9, 8, 11, 8, TEAL)
    rect(px, 9, 9, 9, 10, TEAL)

    # 发送箭头：横杆
    rect(px, 11, 12, 19, 13, LIME)
    # 箭头头部（三角）
    for i in range(4):
        rect(px, 19 + i, 12 - i, 19 + i, 13 + i, LIME)

    # 支臂与底座
    rect(px, 13, 23, 18, 25, GRAY)
    rect(px, 10, 26, 21, 27, GRAY)
    rect(px, 10, 26, 21, 26, SILVER)

    # 电源灯
    px[20][6] = LIME
    return px


def downsample(px, factor):
    n = len(px)
    m = n // factor
    out = canvas(m)
    for y in range(m):
        for x in range(m):
            counts = {}
            for dy in range(factor):
                for dx in range(factor):
                    v = px[y * factor + dy][x * factor + dx]
                    if v is not None:
                        counts[v] = counts.get(v, 0) + 1
            if counts:
                out[y][x] = max(counts.items(), key=lambda kv: kv[1])[0]
    return out


def ico_image(px):
    """生成单幅 4bpp DIB（含 AND 掩码），返回字节串"""
    n = len(px)
    hdr = struct.pack('<IiiHHIIiiII', 40, n, n * 2, 1, 4, 0, 0, 0, 0, 16, 0)
    palette = b''.join(struct.pack('<BBBB', b, g, r, 0) for (r, g, b) in PALETTE)

    # XOR 位图：4bpp，行按 4 字节对齐，自下而上
    row_bytes = ((n * 4 + 31) // 32) * 4
    xor = bytearray()
    for y in range(n - 1, -1, -1):
        row = bytearray(row_bytes)
        for x in range(n):
            c = px[y][x]
            if c is None:
                c = BLACK
            if x % 2 == 0:
                row[x // 2] |= (c & 0x0F) << 4
            else:
                row[x // 2] |= (c & 0x0F)
        xor += row

    # AND 掩码：1bpp，1=透明
    mask_bytes = ((n + 31) // 32) * 4
    andm = bytearray()
    for y in range(n - 1, -1, -1):
        row = bytearray(mask_bytes)
        for x in range(n):
            if px[y][x] is None:
                row[x // 8] |= (0x80 >> (x % 8))
        andm += row

    return hdr + palette + bytes(xor) + bytes(andm)


def build(path):
    big = draw32()
    small = downsample(big, 2)

    images = [ico_image(big), ico_image(small)]
    sizes = [32, 16]

    out = bytearray()
    out += struct.pack('<HHH', 0, 1, len(images))
    offset = 6 + 16 * len(images)
    for size, data in zip(sizes, images):
        out += struct.pack('<BBBBHHII', size, size, 16, 0, 1, 4, len(data), offset)
        offset += len(data)
    for data in images:
        out += data

    with open(path, 'wb') as f:
        f.write(out)
    print("wrote %s (%d bytes)" % (path, len(out)))


if __name__ == '__main__':
    here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    target = os.path.join(here, 'res', 'xpsend.ico')
    os.makedirs(os.path.dirname(target), exist_ok=True)
    build(target)
