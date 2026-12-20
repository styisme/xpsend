/* ============================================================================
 *  tools/qr_dump.c —— QR 编码器的 Linux 单元测试工具
 *
 *  用法： gcc -O2 -I src tools/qr_dump.c src/xpqr.c -o /tmp/qr_dump
 *         /tmp/qr_dump "http://192.168.1.23:53317/" > /tmp/qr.pbm
 *         zbarimg /tmp/qr.pbm          # 能解出原文即说明编码正确
 *
 *  输出 PBM（P1，1=黑），四周留 4 个模块的静区，方便扫码器识别。
 *  这个文件不参与 Windows 构建，只用于验证算法。
 * ==========================================================================*/
#include <stdio.h>
#include <string.h>
#include "xpqr.h"

int main(int argc, char **argv)
{
    unsigned char m[41 * 41];
    int size = 0, x, y, b;
    const char *text = argc > 1 ? argv[1] : "http://192.168.1.23:53317/";

    if (!qr_encode(text, m, sizeof(m), &size)) {
        fprintf(stderr, "encode failed (text too long?)\n");
        return 1;
    }
    printf("P1\n%d %d\n", size + 8, size + 8);
    for (y = -4; y < size + 4; y++) {
        for (x = -4; x < size + 4; x++) {
            b = (x >= 0 && y >= 0 && x < size && y < size) ? m[y * size + x] : 0;
            putchar(b ? '1' : '0');
            putchar(' ');
        }
        putchar('\n');
    }
    return 0;
}
