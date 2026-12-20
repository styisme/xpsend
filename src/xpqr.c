/* ============================================================================
 *  XPSend - xpqr.c
 *  QR 码编码器（字节模式，纠错等级 L，版本 1..6）
 *  ---------------------------------------------------------------------------
 *  为什么自己写：官方 LocalSend 用二维码显示“本机地址+别名”，但二维码需要
 *  一个完整的 QR 编码器（GF(256) Reed-Solomon + 掩码评分）。引入第三方库会
 *  把工程从“7 个 Win95 DLL”变成一堆依赖，所以这里只实现用得上的最小子集：
 *
 *    · 字节模式（UTF-8 文本直接塞进去，纯 ASCII 地址更没问题）
 *    · 纠错等级 L（容量最大；二维码是屏幕近距离扫，L 足够）
 *    · 版本 1..6（21x21 .. 41x41，最多 134 字节，放 IP:端口/别名绰绰有余）
 *    · 8 种掩码全试，按 ISO/IEC 18004 的四条罚分规则挑最优
 *
 *  本文件不依赖任何 Win32 API，可以在 Linux 上单独编译做单元测试
 *  （见 tools/qr_dump.c），因此编码结果能和参考实现逐比特比对。
 * ==========================================================================*/
#include "xpqr.h"
#ifdef XPSEND_QR_DEBUG
#include <stdio.h>
#endif

/* ------------------------------------------------------------ GF(256) 表 --- */
static unsigned char g_exp[512];
static unsigned char g_log[256];
static int           g_gf_ready = 0;

static void gf_init(void)
{
    int i, x = 1;
    if (g_gf_ready) return;
    for (i = 0; i < 255; i++) {
        g_exp[i] = (unsigned char)x;
        g_log[x] = (unsigned char)i;
        x <<= 1;
        if (x & 0x100) x ^= 0x11D;      /* QR 用的本原多项式 x^8+x^4+x^3+x^2+1 */
    }
    for (i = 255; i < 512; i++) g_exp[i] = g_exp[i - 255];
    g_log[0] = 0;
    g_gf_ready = 1;
}

static unsigned char gf_mul(unsigned char a, unsigned char b)
{
    if (!a || !b) return 0;
    return g_exp[(int)g_log[a] + (int)g_log[b]];
}

/* 生成多项式 g(x) = ∏(x - α^i)，i=0..n-1
 * 系数按“最高次在前”存放：gen[0] 是 x^n 的系数（恒为 1）。 */
static void rs_generator(int n, unsigned char *gen)
{
    int i, k;
    for (i = 0; i <= n; i++) gen[i] = 0;
    gen[0] = 1;                     /* 初始多项式 = 1 */
    for (i = 0; i < n; i++) {
        unsigned char a = g_exp[i];
        /* 乘以 (x + a)：先算最高次，再往下逐项回落 */
        for (k = i + 1; k >= 1; k--) {
            gen[k] = (unsigned char)(gen[k] ^ gf_mul(gen[k - 1], a));
        }
        /* gen[0]（最高次系数）恒为 1，不参与乘法 —— 这里以前多乘了一次 a */

    }
}

/* 对 data[0..len-1] 求 n 个纠错码字 */
static void rs_encode(const unsigned char *data, int len, int n, unsigned char *ecc)
{
    unsigned char gen[64];
    int i, j;

    rs_generator(n, gen);               /* gen[0]=1（最高次），长度 n+1 */
    for (i = 0; i < n; i++) ecc[i] = 0;

    for (i = 0; i < len; i++) {
        unsigned char factor = (unsigned char)(data[i] ^ ecc[0]);
        for (j = 0; j < n - 1; j++) ecc[j] = ecc[j + 1];
        ecc[n - 1] = 0;
        if (factor) {
            for (j = 0; j < n; j++) ecc[j] ^= gf_mul(gen[j + 1], factor);
        }
    }
}

/* ------------------------------------------------------------- 版本参数 --- */
/* 版本 1..6 的 L 级参数：数据码字总数、每块纠错码字数、块数 */
typedef struct {
    int total;      /* 该版本数据区总码字数（不含功能图形） */
    int ecper;      /* 每块纠错码字数 */
    int blocks;     /* 块数 */
} QRVER;

static const QRVER g_qrver[7] = {
    {  0,  0, 0 },  /* 占位，版本从 1 开始 */
    { 19,  7, 1 },
    { 34, 10, 1 },
    { 55, 15, 1 },
    { 80, 20, 1 },
    {108, 26, 1 },
    {136, 18, 2 }   /* 版本 6-L：两块，每块 68 个数据码字（136 总量） */
};

/* 校正图形中心坐标（版本 1 没有） */
static const int g_align[7][3] = {
    {0, 0, 0},
    {0, 0, 0},
    {6, 18, 0},
    {6, 22, 0},
    {6, 26, 0},
    {6, 30, 0},
    {6, 34, 0}
};

/* --------------------------------------------------------------- 位缓冲 --- */
typedef struct {
    unsigned char *p;
    int            cap;     /* 字节数 */
    int            nbits;
} QRBIT;

static void qb_put(QRBIT *b, unsigned int val, int bits)
{
    int i;
    for (i = bits - 1; i >= 0; i--) {
        int idx = b->nbits >> 3;
        int off = 7 - (b->nbits & 7);
        if (idx >= b->cap) return;
        if ((val >> i) & 1) b->p[idx] |= (unsigned char)(1 << off);
        else                b->p[idx] &= (unsigned char)~(1 << off);
        b->nbits++;
    }
}

/* --------------------------------------------------------------- 画板 --- */
/* 矩阵放在调用方给的 modules 里，stride = size；1=黑，0=白 */
static void setm(unsigned char *m, int size, int x, int y, int v)
{
    if (x < 0 || y < 0 || x >= size || y >= size) return;
    if (v) m[y * size + x] = 1;
    else   m[y * size + x] = 0;
}

static void draw_finder(unsigned char *m, unsigned char *rsv, int size, int cx, int cy)
{
    int dx, dy;
    for (dy = -1; dy <= 7; dy++) {
        for (dx = -1; dx <= 7; dx++) {
            int x = cx + dx, y = cy + dy;
            int dark;
            if (x < 0 || y < 0 || x >= size || y >= size) continue;
            /* 7x7 外框 + 3x3 实心，外面留一圈白（分隔符） */
            dark = (dx >= 0 && dx <= 6 && dy >= 0 && dy <= 6)
                && ((dx == 0 || dx == 6 || dy == 0 || dy == 6)
                    || (dx >= 2 && dx <= 4 && dy >= 2 && dy <= 4));
            setm(m, size, x, y, dark);
            rsv[y * size + x] = 1;
        }
    }
}

static void draw_alignment(unsigned char *m, unsigned char *rsv, int size, int cx, int cy)
{
    int dx, dy;
    for (dy = -2; dy <= 2; dy++) {
        for (dx = -2; dx <= 2; dx++) {
            int x = cx + dx, y = cy + dy;
            int dark = (dx == -2 || dx == 2 || dy == -2 || dy == 2
                        || (dx == 0 && dy == 0));
            setm(m, size, x, y, dark);
            rsv[y * size + x] = 1;
        }
    }
}

static void draw_timing(unsigned char *m, unsigned char *rsv, int size)
{
    int i;
    for (i = 8; i < size - 8; i++) {
        int v = (i % 2 == 0);
        setm(m, size, i, 6, v); rsv[6 * size + i] = 1;
        setm(m, size, 6, i, v); rsv[i * size + 6] = 1;
    }
}

/* 格式信息：5 位数据 + BCH(15,5) + 掩码 0x5412 */
static unsigned int format_bits(int ecc_level_bits, int mask)
{
    unsigned int data = (unsigned int)((ecc_level_bits << 3) | mask);
    unsigned int rem = data << 10;
    unsigned int g = 0x537;         /* 生成多项式 x^10+x^8+x^5+x^4+x^2+x+1 */
    int i;
    for (i = 14; i >= 10; i--) {
        if ((rem >> i) & 1) rem ^= (g << (i - 10));
    }
    return ((data << 10) | (rem & 0x3FF)) ^ 0x5412;
}

/* 版本信息（版本 7 起才有，本文件只到 6，留作扩版用） */
static void draw_format(unsigned char *m, unsigned char *rsv, int size, int mask)
{
    unsigned int f = format_bits(1, mask);   /* 1 = L 级 */
    int i;

    /* 左上角：0..5 在 (8, i)，6 跳过 timing，7..14 在 (size-1-i, 8) */
    for (i = 0; i <= 5; i++) { setm(m, size, 8, i, (f >> i) & 1); rsv[i * size + 8] = 1; }
    setm(m, size, 8, 7, (f >> 6) & 1);  rsv[7 * size + 8] = 1;
    setm(m, size, 8, 8, (f >> 7) & 1);  rsv[8 * size + 8] = 1;
    setm(m, size, 7, 8, (f >> 8) & 1);  rsv[8 * size + 7] = 1;
    for (i = 9; i <= 14; i++) { setm(m, size, 14 - i, 8, (f >> i) & 1); rsv[8 * size + (14 - i)] = 1; }

    /* 右上角横条 + 左下角竖条（互为补充，保证同一份格式信息冗余两份） */
    for (i = 0; i <= 7; i++) { setm(m, size, size - 1 - i, 8, (f >> i) & 1); rsv[8 * size + size - 1 - i] = 1; }
    for (i = 8; i <= 14; i++) { setm(m, size, 8, size - 15 + i, (f >> i) & 1); rsv[(size - 15 + i) * size + 8] = 1; }

    /* 固定的深色模块 */
    setm(m, size, 8, size - 8, 1);
    rsv[(size - 8) * size + 8] = 1;
}

/* 只把格式信息占用的格子标记为“已用”，值留到选定掩码后再写；
 * 之前这里直接调用 draw_format，会把功能图形一起清掉（踩过）。 */
static void mark_format(unsigned char *rsv, int size)
{
    int i;
    for (i = 0; i <= 5; i++) rsv[i * size + 8] = 1;
    rsv[7 * size + 8] = 1;
    rsv[8 * size + 8] = 1;
    rsv[8 * size + 7] = 1;
    for (i = 9; i <= 14; i++) rsv[8 * size + (14 - i)] = 1;
    for (i = 0; i <= 7; i++) rsv[8 * size + size - 1 - i] = 1;
    for (i = 8; i <= 14; i++) rsv[(size - 15 + i) * size + 8] = 1;
    rsv[(size - 8) * size + 8] = 1;      /* 固定深色模块 */
}

/* ---------------------------------------------------------------- 掩码 --- */
static int mask_bit(int mask, int x, int y)
{
    switch (mask) {
    case 0: return ((x + y) % 2) == 0;
    case 1: return (y % 2) == 0;
    case 2: return (x % 3) == 0;
    case 3: return ((x + y) % 3) == 0;
    case 4: return ((y / 2 + x / 3) % 2) == 0;
    case 5: return (((x * y) % 2) + ((x * y) % 3)) == 0;
    case 6: return ((((x * y) % 2) + ((x * y) % 3)) % 2) == 0;
    default:return ((((x + y) % 2) + ((x * y) % 3)) % 2) == 0;
    }
}

/* 罚分：连续同色（规则 1）、2x2 同色块（规则 2）、
 * 类 finder 图形（规则 3，简化为 1:1:3:1:1 检测）、深浅比例（规则 4） */
static int penalty(const unsigned char *m, int size)
{
    int score = 0, x, y, i;

    for (y = 0; y < size; y++) {
        int run = 1;
        for (x = 1; x < size; x++) {
            if (m[y * size + x] == m[y * size + x - 1]) run++;
            else { if (run >= 5) score += 3 + (run - 5); run = 1; }
        }
        if (run >= 5) score += 3 + (run - 5);
    }
    for (x = 0; x < size; x++) {
        int run = 1;
        for (y = 1; y < size; y++) {
            if (m[y * size + x] == m[(y - 1) * size + x]) run++;
            else { if (run >= 5) score += 3 + (run - 5); run = 1; }
        }
        if (run >= 5) score += 3 + (run - 5);
    }

    for (y = 0; y < size - 1; y++) {
        for (x = 0; x < size - 1; x++) {
            unsigned char v = m[y * size + x];
            if (v == m[y * size + x + 1] && v == m[(y + 1) * size + x]
                && v == m[(y + 1) * size + x + 1]) score += 3;
        }
    }

    /* 规则 3：横向/纵向出现 1:1:3:1:1 且一侧有 4 个白，近似为固定图形扣分 */
    for (y = 0; y < size; y++) {
        for (x = 0; x + 10 < size; x++) {
            int k;
            static const unsigned char pat[11] = {1,0,1,1,1,0,1,0,0,0,0};
            int hit = 1;
            for (k = 0; k < 11; k++) if (m[y * size + x + k] != pat[k]) { hit = 0; break; }
            if (hit) score += 40;
            hit = 1;
            for (k = 0; k < 11; k++) if (m[y * size + x + k] != pat[10 - k]) { hit = 0; break; }
            if (hit) score += 40;
        }
    }
    for (x = 0; x < size; x++) {
        for (y = 0; y + 10 < size; y++) {
            int k;
            static const unsigned char pat[11] = {1,0,1,1,1,0,1,0,0,0,0};
            int hit = 1;
            for (k = 0; k < 11; k++) if (m[(y + k) * size + x] != pat[k]) { hit = 0; break; }
            if (hit) score += 40;
            hit = 1;
            for (k = 0; k < 11; k++) if (m[(y + k) * size + x] != pat[10 - k]) { hit = 0; break; }
            if (hit) score += 40;
        }
    }

    {
        int dark = 0, total = size * size;
        for (i = 0; i < total; i++) if (m[i]) dark++;
        {
            /* 规则 4：黑占比偏离 50% 每 5% 扣 10 分 */
            int pct = (dark * 100) / total;
            int dev = pct - 50;
            if (dev < 0) dev = -dev;
            score += (dev / 5) * 10;
        }
    }
    return score;
}

/* ====================================================== 对外：编码入口 === */
int qr_encode(const char *text, unsigned char *modules, int cap, int *out_size)
{
    unsigned char data[200];        /* 数据+纠错码字，最大 136+36 */
    unsigned char codewords[200];
    unsigned char rsv[41 * 41];
    unsigned char best[41 * 41];
    unsigned char tmp[41 * 41];
    QRBIT         bits;
    int   ver = 0, size, i, j, len, datacw, eccper, blocks, per;
    int   textlen = 0, bestmask = 0, bestscore = 0;

    if (!text || !modules || !out_size) return 0;
    gf_init();

    while (text[textlen]) textlen++;
    for (ver = 1; ver <= 6; ver++) {
        int capacity = g_qrver[ver].total - 2;      /* 模式(4b)+长度(8b) 共 12 位，近似按 2 字节算 */
        if (textlen <= capacity) break;
    }
    if (ver > 6) return 0;
    size = 21 + (ver - 1) * 4;
    if (cap < size * size) return 0;

    datacw = g_qrver[ver].total;
    eccper = g_qrver[ver].ecper;
    blocks = g_qrver[ver].blocks;
    per    = datacw / blocks;

    /* ---- 1) 数据位流 ---- */
    for (i = 0; i < (int)sizeof(data); i++) data[i] = 0;
    bits.p = data; bits.cap = (int)sizeof(data); bits.nbits = 0;
    qb_put(&bits, 0x4, 4);              /* 字节模式 */
    qb_put(&bits, (unsigned int)textlen, 8);
    for (i = 0; i < textlen; i++) qb_put(&bits, (unsigned char)text[i], 8);

    /* 终止符 + 补齐到字节 + 交替填充 0xEC/0x11 */
    {
        int maxbits = datacw * 8;
        int term = maxbits - bits.nbits;
        if (term > 4) term = 4;
        if (term > 0) qb_put(&bits, 0, term);

        len = (bits.nbits + 7) / 8;
        {
            unsigned char pad = 0xEC;
            while (len < datacw) { data[len++] = pad; pad = (unsigned char)(pad == 0xEC ? 0x11 : 0xEC); }
        }
    }

    /* ---- 2) 分块算纠错码并交织 ---- */
    {
        unsigned char eccbuf[4][64];    /* 每块的纠错码先单独放，避免交织时自我覆盖 */
        unsigned char ecc[64];
        int widx = 0, k;

        for (k = 0; k < blocks; k++) {
            rs_encode(data + k * per, per, eccper, ecc);
            for (i = 0; i < eccper; i++) eccbuf[k][i] = ecc[i];
        }
        /* 数据码字交织 */
        for (i = 0; i < per; i++) {
            for (k = 0; k < blocks; k++) codewords[widx++] = data[k * per + i];
        }
        /* 纠错码交织 */
        for (i = 0; i < eccper; i++) {
            for (k = 0; k < blocks; k++) codewords[widx++] = eccbuf[k][i];
        }
    }

#ifdef XPSEND_QR_DEBUG
    {
        int q;
        fprintf(stderr, "ver=%d size=%d textlen=%d datacw=%d ecper=%d blocks=%d len=%d bits=%d\n",
                ver, size, textlen, datacw, eccper, blocks, len, bits.nbits);
        fprintf(stderr, "data:");
        for (q = 0; q < datacw; q++) fprintf(stderr, " %02X", data[q]);
        fprintf(stderr, "\ncw:");
        for (q = 0; q < datacw + eccper * blocks; q++) fprintf(stderr, " %02X", codewords[q]);
        fprintf(stderr, "\n");
    }
#endif

    /* ---- 3) 功能图形 ---- */
    for (i = 0; i < size * size; i++) { best[i] = 0; rsv[i] = 0; }

    draw_finder(best, rsv, size, 0, 0);
    draw_finder(best, rsv, size, size - 7, 0);
    draw_finder(best, rsv, size, 0, size - 7);
    draw_timing(best, rsv, size);

    if (ver >= 2) {
        int ax[3], ay[3], nx = 0, ny = 0;
        for (i = 0; i < 3; i++) if (g_align[ver][i]) { ax[nx++] = g_align[ver][i]; }
        for (i = 0; i < 3; i++) if (g_align[ver][i]) { ay[ny++] = g_align[ver][i]; }
        for (i = 0; i < nx; i++) {
            for (j = 0; j < ny; j++) {
                int cx = ax[i], cy = ay[j];
                /* 跳过三个角上的 finder 区域 */
                if ((cx <= 8 && cy <= 8) || (cx >= size - 9 && cy <= 8) || (cx <= 8 && cy >= size - 9)) continue;
                draw_alignment(best, rsv, size, cx, cy);
            }
        }
    }

    /* 预留格式信息区域（只标记，不写值；否则会把 finder 等一起清掉） */
    mark_format(rsv, size);
    best[(size - 8) * size + 8] = 1;

    /* ---- 4) 数据按之字形填进去（不带掩码） ---- */
    {
        int bitidx = 0, total_bits = (datacw + eccper * blocks) * 8;
        int up = 1;
        for (j = size - 1; j > 0; j -= 2) {
            if (j == 6) j--;                    /* 第 6 列是 timing，跳过 */
            for (i = 0; i < size; i++) {
                int y = up ? (size - 1 - i) : i;
                int col;
                for (col = 0; col < 2; col++) {
                    int x = j - col;
                    if (rsv[y * size + x]) continue;
                    if (bitidx < total_bits) {
                        int bytev = codewords[bitidx >> 3];
                        int bit = (bytev >> (7 - (bitidx & 7))) & 1;
                        best[y * size + x] = (unsigned char)bit;
                        bitidx++;
                    } else {
                        best[y * size + x] = 0;
                    }
                }
            }
            up = !up;
        }
    }

    /* ---- 5) 试 8 种掩码，挑罚分最低的 ---- */
    for (i = 0; i < 8; i++) {
        int x, y;
        for (y = 0; y < size; y++) {
            for (x = 0; x < size; x++) {
                tmp[y * size + x] = best[y * size + x];
                if (!rsv[y * size + x] && mask_bit(i, x, y)) tmp[y * size + x] ^= 1;
            }
        }
        draw_format(tmp, rsv, size, i);
        {
            int sc = penalty(tmp, size);
            if (i == 0 || sc < bestscore) { bestscore = sc; bestmask = i; }
        }
    }

    /* ---- 6) 按最优掩码重画一遍 ---- */
    for (i = 0; i < size * size; i++) modules[i] = best[i];
    {
        int x, y;
        for (y = 0; y < size; y++) {
            for (x = 0; x < size; x++) {
                if (!rsv[y * size + x] && mask_bit(bestmask, x, y)) modules[y * size + x] ^= 1;
            }
        }
    }
    draw_format(modules, rsv, size, bestmask);

    *out_size = size;
    return 1;
}
