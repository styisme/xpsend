/* ============================================================================
 *  XPSend - xpcrt.c
 *  极简运行库：内存/字符串/格式化。
 *  本文件不链接 msvcrt，全部通过 kernel32 实现，
 *  同时提供 gcc 可能隐式调用的 memcpy/memset/memmove/memcmp。
 * ==========================================================================*/
#include "xpsend.h"

/* --------------------------------------------------------------- 内存 --- */

void *xp_alloc(unsigned int n)
{
    void *p;
    if (n == 0) n = 1;
    p = HeapAlloc(GetProcessHeap(), 0, n);
    return p;
}

void *xp_calloc(unsigned int n, unsigned int sz)
{
    void *p;
    unsigned int total = n * sz;
    if (total == 0) total = 1;
    p = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, total);
    return p;
}

void *xp_realloc(void *p, unsigned int n)
{
    if (p == NULL) return xp_alloc(n);
    if (n == 0) { xp_free(p); return NULL; }
    return HeapReAlloc(GetProcessHeap(), 0, p, n);
}

void xp_free(void *p)
{
    if (p) HeapFree(GetProcessHeap(), 0, p);
}

/* --------------------------------------------------------- 编译器隐式调用 ---
 * gcc 在 -fno-builtin 下仍可能为结构体赋值生成 memcpy 调用，故必须导出。 */
void *memcpy(void *d, const void *s, unsigned int n)
{
    unsigned char *dd = (unsigned char *)d;
    const unsigned char *ss = (const unsigned char *)s;
    while (n--) *dd++ = *ss++;
    return d;
}

void *memset(void *d, int c, unsigned int n)
{
    unsigned char *dd = (unsigned char *)d;
    while (n--) *dd++ = (unsigned char)c;
    return d;
}

void *memmove(void *d, const void *s, unsigned int n)
{
    unsigned char *dd = (unsigned char *)d;
    const unsigned char *ss = (const unsigned char *)s;
    if (dd < ss) {
        while (n--) *dd++ = *ss++;
    } else {
        dd += n; ss += n;
        while (n--) *--dd = *--ss;
    }
    return d;
}

int memcmp(const void *a, const void *b, unsigned int n)
{
    const unsigned char *x = (const unsigned char *)a;
    const unsigned char *y = (const unsigned char *)b;
    while (n--) {
        if (*x != *y) return (int)*x - (int)*y;
        x++; y++;
    }
    return 0;
}

/* --------------------------------------------------------------- 字符串 --- */

unsigned int xp_strlen(const char *s)
{
    unsigned int n = 0;
    if (!s) return 0;
    while (s[n]) n++;
    return n;
}

char *xp_strcpy(char *d, const char *s)
{
    char *r = d;
    while ((*d++ = *s++) != 0) ;
    return r;
}

char *xp_strncpy(char *d, const char *s, unsigned int n)
{
    char *r = d;
    while (n && *s) { *d++ = *s++; n--; }
    while (n--) *d++ = 0;
    return r;
}

char *xp_strcat(char *d, const char *s)
{
    char *r = d;
    while (*d) d++;
    while ((*d++ = *s++) != 0) ;
    return r;
}

char *xp_strcat2(char *d, const char *a, const char *b)
{
    d[0] = 0;
    xp_strcat(d, a);
    xp_strcat(d, b);
    return d;
}

int xp_strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

static char lower_ch(char c)
{
    if (c >= 'A' && c <= 'Z') return (char)(c + 32);
    return c;
}

int xp_stricmp(const char *a, const char *b)
{
    char ca, cb;
    for (;;) {
        ca = lower_ch(*a);
        cb = lower_ch(*b);
        if (ca != cb) return (int)(unsigned char)ca - (int)(unsigned char)cb;
        if (!ca) return 0;
        a++; b++;
    }
}

char *xp_strstr(const char *h, const char *n)
{
    unsigned int nl;
    if (!h || !n) return NULL;
    if (!*n) return (char *)h;
    nl = xp_strlen(n);
    while (*h) {
        unsigned int i = 0;
        while (i < nl && h[i] && h[i] == n[i]) i++;
        if (i == nl) return (char *)h;
        h++;
    }
    return NULL;
}

char *xp_strchr(const char *s, int c)
{
    while (*s) {
        if (*s == (char)c) return (char *)s;
        s++;
    }
    if (c == 0) return (char *)s;
    return NULL;
}

char *xp_strrchr(const char *s, int c)
{
    const char *last = NULL;
    while (*s) {
        if (*s == (char)c) last = s;
        s++;
    }
    if (c == 0) return (char *)s;
    return (char *)last;
}

int xp_atoi(const char *s)
{
    int v = 0, neg = 0;
    if (!s) return 0;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '-') { neg = 1; s++; }
    else if (*s == '+') s++;
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; }
    return neg ? -v : v;
}

void xp_trim(char *s)
{
    char *p = s;
    int n;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (p != s) {
        char *q = s;
        while ((*q++ = *p++) != 0) ;
    }
    n = (int)xp_strlen(s) - 1;
    while (n >= 0 && (s[n] == ' ' || s[n] == '\t' || s[n] == '\r' || s[n] == '\n')) {
        s[n] = 0;
        n--;
    }
}

void xp_lower(char *s)
{
    while (*s) { *s = lower_ch(*s); s++; }
}

/* --------------------------------------------------------------- 数值 --- */

void xp_itoa(int v, char *buf)
{
    char tmp[16];
    int i = 0, n = 0;
    unsigned int u;
    if (v < 0) { buf[n++] = '-'; u = (unsigned int)(-(v + 1)) + 1u; }
    else u = (unsigned int)v;
    if (u == 0) tmp[i++] = '0';
    while (u) { tmp[i++] = (char)('0' + (u % 10)); u /= 10; }
    while (i) buf[n++] = tmp[--i];
    buf[n] = 0;
}

void xp_u64toa(XP_U64 v, char *buf)
{
    char tmp[24];
    int i = 0, n = 0;
    if (v == 0) tmp[i++] = '0';
    while (v) { tmp[i++] = (char)('0' + (int)(v % 10)); v /= 10; }
    while (i) buf[n++] = tmp[--i];
    buf[n] = 0;
}

void xp_hex(char *buf, unsigned int v, int digits)
{
    const char *hx = "0123456789abcdef";
    int i;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = hx[v & 0xF];
        v >>= 4;
    }
    buf[digits] = 0;
}

void xp_size_str(XP_U64 v, char *buf)
{
    char n[24];
    XP_U64 div;
    int frac;
    if (v < 1024ULL) {
        xp_u64toa(v, n);
        xp_strcat2(buf, n, " B");
        return;
    }
    if (v < 1024ULL * 1024ULL) { div = 1024ULL; xp_strcpy(n, "KB"); }
    else if (v < 1024ULL * 1024ULL * 1024ULL) { div = 1024ULL * 1024ULL; xp_strcpy(n, "MB"); }
    else { div = 1024ULL * 1024ULL * 1024ULL; xp_strcpy(n, "GB"); }
    frac = (int)((v % div) * 10ULL / div);
    {
        char whole[24];
        xp_u64toa(v / div, whole);
        xp_strcpy(buf, whole);
        xp_strcat(buf, ".");
        xp_itoa(frac, whole);
        xp_strcat(buf, whole);
        xp_strcat(buf, " ");
        xp_strcat(buf, n);
    }
}

/* ------------------------------------------------------------- 格式化 --- */

typedef struct {
    char *buf;
    unsigned int cap;
    unsigned int len;
} FOUT;

static void fout_ch(FOUT *o, char c)
{
    if (o->len + 1 < o->cap) o->buf[o->len] = c;
    o->len++;
}

static void fout_str(FOUT *o, const char *s, int maxlen)
{
    int i = 0;
    if (!s) s = "(null)";
    while (*s && (maxlen < 0 || i < maxlen)) { fout_ch(o, *s++); i++; }
}

static void fout_pad(FOUT *o, char c, int n)
{
    while (n-- > 0) fout_ch(o, c);
}

static int udigits(unsigned int v, int base)
{
    int n = 1;
    while (v >= (unsigned int)base) { v /= (unsigned int)base; n++; }
    return n;
}

int xp_vsnprintf(char *buf, unsigned int cap, const char *fmt, va_list ap)
{
    FOUT o;
    o.buf = buf;
    o.cap = cap;
    o.len = 0;
    if (cap == 0) return 0;

    while (*fmt) {
        char c = *fmt++;
        if (c != '%') { fout_ch(&o, c); continue; }

        {
            int left = 0, zero = 0, width = 0, is64 = 0, lng = 0;
            char conv;

            for (;;) {
                c = *fmt;
                if (c == '-') { left = 1; fmt++; }
                else if (c == '0') { zero = 1; fmt++; }
                else if (c == '+' || c == ' ' || c == '#') { fmt++; }
                else break;
            }
            while (*fmt >= '0' && *fmt <= '9') { width = width * 10 + (*fmt - '0'); fmt++; }
            if (*fmt == 'l') { fmt++; lng = 1; if (*fmt == 'l') { fmt++; is64 = 1; } }
            else if (*fmt == 'I' && fmt[1] == '6' && fmt[2] == '4') { fmt += 3; is64 = 1; }
            conv = *fmt;
            if (!conv) break;
            fmt++;

            switch (conv) {
            case 'd': case 'i': {
                char num[24];
                int neg = 0;
                XP_U64 uv;
                if (is64) {
                    long long v = va_arg(ap, long long);
                    if (v < 0) { neg = 1; uv = (XP_U64)(-v); } else uv = (XP_U64)v;
                    xp_u64toa(uv, num);
                } else if (lng) {
                    long v = va_arg(ap, long);
                    if (v < 0) { neg = 1; uv = (XP_U64)(-v); } else uv = (XP_U64)v;
                    xp_u64toa(uv, num);
                } else {
                    int v = va_arg(ap, int);
                    if (v < 0) { neg = 1; uv = (XP_U64)(-(v + 1)) + 1ULL; } else uv = (XP_U64)v;
                    xp_u64toa(uv, num);
                }
                {
                    int len = (int)xp_strlen(num) + neg;
                    int pad = width - len;
                    if (!left) {
                        if (zero) {
                            if (neg) fout_ch(&o, '-');
                            fout_pad(&o, '0', pad);
                            fout_str(&o, num, -1);
                        } else {
                            fout_pad(&o, ' ', pad);
                            if (neg) fout_ch(&o, '-');
                            fout_str(&o, num, -1);
                        }
                    } else {
                        if (neg) fout_ch(&o, '-');
                        fout_str(&o, num, -1);
                        fout_pad(&o, ' ', pad);
                    }
                }
                break;
            }
            case 'u': case 'x': case 'X': {
                char num[24];
                unsigned int uv;
                int base = (conv == 'u') ? 10 : 16;
                int i, n;
                if (is64) uv = 0; /* 64位无符号按十进制另处理 */
                if (is64) {
                    XP_U64 v = va_arg(ap, XP_U64);
                    if (conv == 'u') xp_u64toa(v, num);
                    else {
                        char tmp[24];
                        int k = 0;
                        const char *hx = (conv == 'x') ? "0123456789abcdef" : "0123456789ABCDEF";
                        if (!v) tmp[k++] = '0';
                        while (v) { tmp[k++] = hx[(int)(v & 0xF)]; v >>= 4; }
                        for (i = 0; i < k; i++) num[i] = tmp[k - 1 - i];
                        num[k] = 0;
                    }
                } else {
                    uv = (unsigned int)va_arg(ap, unsigned int);
                    n = udigits(uv, base);
                    num[n] = 0;
                    for (i = n - 1; i >= 0; i--) {
                        int d = (int)(uv % (unsigned int)base);
                        num[i] = (char)(d < 10 ? '0' + d
                                              : ((conv == 'x') ? 'a' : 'A') + d - 10);
                        uv /= (unsigned int)base;
                    }
                }
                {
                    int len = (int)xp_strlen(num);
                    int pad = width - len;
                    if (!left) {
                        if (zero) {
                            fout_pad(&o, '0', pad);
                            fout_str(&o, num, -1);
                        } else {
                            fout_pad(&o, ' ', pad);
                            fout_str(&o, num, -1);
                        }
                    } else {
                        fout_str(&o, num, -1);
                        fout_pad(&o, ' ', pad);
                    }
                }
                break;
            }
            case 's': {
                const char *s = va_arg(ap, const char *);
                int len = s ? (int)xp_strlen(s) : 6;
                int pad = width - len;
                if (!left) fout_pad(&o, ' ', pad);
                fout_str(&o, s, -1);
                if (left) fout_pad(&o, ' ', pad);
                break;
            }
            case 'c': {
                char ch = (char)va_arg(ap, int);
                fout_ch(&o, ch);
                break;
            }
            case 'p': {
                unsigned int v = (unsigned int)(UINT_PTR)va_arg(ap, void *);
                char num[12];
                xp_hex(num, v, 8);
                fout_str(&o, num, -1);
                break;
            }
            case '%':
                fout_ch(&o, '%');
                break;
            default:
                fout_ch(&o, '%');
                fout_ch(&o, conv);
                break;
            }
        }
    }

    if (o.len < o.cap) buf[o.len] = 0;
    else buf[o.cap - 1] = 0;
    return (int)o.len;
}

int xp_snprintf(char *buf, unsigned int cap, const char *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = xp_vsnprintf(buf, cap, fmt, ap);
    va_end(ap);
    return n;
}

int xp_sprintf(char *buf, unsigned int cap, const char *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = xp_vsnprintf(buf, cap, fmt, ap);
    va_end(ap);
    return n;
}

/* --------------------------------------------------------------- 随机 --- */

static unsigned int g_rand_state = 0;

void xp_random_bytes(void *buf, int n)
{
    unsigned char *p = (unsigned char *)buf;
    if (g_rand_state == 0) {
        SYSTEMTIME st;
        GetSystemTime(&st);
        g_rand_state = GetTickCount() ^ (unsigned int)(UINT_PTR)&st
                     ^ ((unsigned int)GetCurrentProcessId() << 16)
                     ^ ((unsigned int)st.wMilliseconds * 2654435761u);
        if (g_rand_state == 0) g_rand_state = 0x9E3779B9;
    }
    while (n-- > 0) {
        g_rand_state = g_rand_state * 1103515245u + 12345u;
        *p++ = (unsigned char)((g_rand_state >> 16) & 0xFF);
    }
}

void xp_make_fingerprint(char *out, int cap)
{
    unsigned char raw[16];
    int i;
    xp_random_bytes(raw, 16);
    if (cap < 33) { if (cap > 0) out[0] = 0; return; }
    for (i = 0; i < 16; i++) {
        const char *hx = "0123456789ABCDEF";
        out[i * 2] = hx[raw[i] >> 4];
        out[i * 2 + 1] = hx[raw[i] & 0xF];
    }
    out[32] = 0;
}

/* ---------------------------------------------------------------------------
 * 扩展名 -> MIME 类型
 * 协议里 fileType 只是给对端显示图标/预览用的提示，填错不影响传输；
 * 但填对能让手机端正确识别是图片、视频还是文档。表按常见程度排序。
 * ------------------------------------------------------------------------- */
typedef struct { const char *ext; const char *mime; } MIME_ENT;

static const MIME_ENT g_mimes[] = {
    { "txt",  "text/plain" },
    { "log",  "text/plain" },
    { "ini",  "text/plain" },
    { "md",   "text/markdown" },
    { "csv",  "text/csv" },
    { "htm",  "text/html" },
    { "html", "text/html" },
    { "xml",  "text/xml" },
    { "json", "application/json" },
    { "pdf",  "application/pdf" },
    { "zip",  "application/zip" },
    { "rar",  "application/vnd.rar" },
    { "7z",   "application/x-7z-compressed" },
    { "gz",   "application/gzip" },
    { "tar",  "application/x-tar" },
    { "exe",  "application/vnd.microsoft.portable-executable" },
    { "dll",  "application/vnd.microsoft.portable-executable" },
    { "msi",  "application/x-msi" },
    { "doc",  "application/msword" },
    { "docx", "application/vnd.openxmlformats-officedocument.wordprocessingml.document" },
    { "xls",  "application/vnd.ms-excel" },
    { "xlsx", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet" },
    { "ppt",  "application/vnd.ms-powerpoint" },
    { "pptx", "application/vnd.openxmlformats-officedocument.presentationml.presentation" },
    { "rtf",  "application/rtf" },
    { "png",  "image/png" },
    { "jpg",  "image/jpeg" },
    { "jpeg", "image/jpeg" },
    { "gif",  "image/gif" },
    { "bmp",  "image/bmp" },
    { "ico",  "image/x-icon" },
    { "webp", "image/webp" },
    { "svg",  "image/svg+xml" },
    { "tif",  "image/tiff" },
    { "tiff", "image/tiff" },
    { "mp3",  "audio/mpeg" },
    { "wav",  "audio/wav" },
    { "flac", "audio/flac" },
    { "ogg",  "audio/ogg" },
    { "m4a",  "audio/mp4" },
    { "aac",  "audio/aac" },
    { "mp4",  "video/mp4" },
    { "mkv",  "video/x-matroska" },
    { "avi",  "video/x-msvideo" },
    { "mov",  "video/quicktime" },
    { "wmv",  "video/x-ms-wmv" },
    { "flv",  "video/x-flv" },
    { "webm", "video/webm" },
    { "apk",  "application/vnd.android.package-archive" },
    { "epub", "application/epub+zip" },
    { 0, 0 }
};

const char *mime_type(const char *name)
{
    const char *dot, *p;
    char ext[12];
    int  i, n = 0;

    if (!name) return "application/octet-stream";
    dot = xp_strrchr(name, '.');
    if (!dot || !dot[1]) return "application/octet-stream";
    p = dot + 1;
    while (*p && n < (int)sizeof(ext) - 1) {
        char c = *p++;
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        ext[n++] = c;
    }
    ext[n] = 0;
    for (i = 0; g_mimes[i].ext; i++) {
        if (xp_strcmp(g_mimes[i].ext, ext) == 0) return g_mimes[i].mime;
    }
    return "application/octet-stream";
}

/* ---------------------------------------------------------------------------
 * 标准名别名：mbedTLS 直接调用 C 库名（strlen/strchr/strstr…），
 * 这里把它们转接到本文件的 xp_* 实现，保证 -nostdlib 下也能链接。
 * ------------------------------------------------------------------------- */
unsigned int strlen(const char *s) { return xp_strlen(s); }
int  strcmp(const char *a, const char *b) { return xp_strcmp(a, b); }
int  xp_strncmp(const char *a, const char *b, unsigned int n)
{
    while (n--) {
        if (*a != *b) return (int)(unsigned char)*a - (int)(unsigned char)*b;
        if (!*a) return 0;
        a++; b++;
    }
    return 0;
}
/* mbedTLS 等第三方代码按标准名调用 */
int  strncmp(const char *a, const char *b, unsigned int n) { return xp_strncmp(a, b, n); }
char *strcpy(char *d, const char *s) { return xp_strcpy(d, s); }
char *strncpy(char *d, const char *s, unsigned int n) { return xp_strncpy(d, s, n); }
char *strcat(char *d, const char *s) { return xp_strcat(d, s); }
char *strchr(const char *s, int c) { return xp_strchr(s, c); }
char *strrchr(const char *s, int c) { return xp_strrchr(s, c); }
char *strstr(const char *h, const char *n) { return xp_strstr(h, n); }

/* --------------------------------------------------------- 编码转换 --- */
/* Windows 95 的 Win32 只有 ANSI（本地代码页）接口：
 *   ANSI -> UTF-8：MultiByteToWideChar(CP_ACP) 转 UTF-16，再自己编码
 *   UTF-8 -> ANSI：自己解码 UTF-16，再 WideCharToMultiByte(CP_ACP)
 * 这两个函数的 CP_UTF8 老系统支持不全，所以 UTF-8 的编解码全部自己写。
 *
 * 另外：它们在 Win9x 上是否导出并不确定，为了不出现"加载时找不到符号、
 * 整个程序起不来"的情况，这里用 GetProcAddress 动态取；取不到就退回
 * 原样拷贝（等于 1.3.2 的老行为），绝不崩。 */
typedef int (WINAPI *XP_M2W)(UINT, DWORD, LPCSTR, int, LPWSTR, int);
typedef int (WINAPI *XP_W2M)(UINT, DWORD, LPCWSTR, int, LPSTR, int, LPCSTR, LPBOOL);

static XP_M2W g_m2w;
static XP_W2M g_w2m;
static int   g_mb_tried;

static void xp_mb_probe(void)
{
    HMODULE k;
    if (g_mb_tried) return;
    g_mb_tried = 1;
    k = GetModuleHandleA("kernel32.dll");
    if (!k) return;
    g_m2w = (XP_M2W)GetProcAddress(k, "MultiByteToWideChar");
    g_w2m = (XP_W2M)GetProcAddress(k, "WideCharToMultiByte");
}

int xp_a2u(const char *ansi, char *utf8, int cap)
{
    WCHAR wbuf[512];
    int   wn, i, o = 0;

    if (!utf8 || cap <= 0) return 0;
    utf8[0] = 0;
    if (!ansi || !ansi[0]) return 0;

    xp_mb_probe();
    if (!g_m2w) {                          /* 没有这个 API：退回原样拷贝 */
        xp_strncpy(utf8, ansi, (unsigned int)cap - 1);
        return (int)xp_strlen(utf8);
    }
    wn = g_m2w(CP_ACP, 0, ansi, -1, wbuf, 512);
    if (wn <= 0) {                        /* 转换失败就退回原样，别丢名字 */
        xp_strncpy(utf8, ansi, (unsigned int)cap - 1);
        return (int)xp_strlen(utf8);
    }
    for (i = 0; i < wn - 1 && o < cap - 4; i++) {
        unsigned int c = (unsigned int)wbuf[i];
        if (c < 0x80) {
            utf8[o++] = (char)c;
        } else if (c < 0x800) {
            utf8[o++] = (char)(0xC0 | (c >> 6));
            utf8[o++] = (char)(0x80 | (c & 0x3F));
        } else {
            utf8[o++] = (char)(0xE0 | (c >> 12));
            utf8[o++] = (char)(0x80 | ((c >> 6) & 0x3F));
            utf8[o++] = (char)(0x80 | (c & 0x3F));
        }
    }
    utf8[o] = 0;
    return o;
}

int xp_u2a(const char *utf8, char *ansi, int cap)
{
    WCHAR wbuf[512];
    int   i = 0, o = 0, n;

    if (!ansi || cap <= 0) return 0;
    ansi[0] = 0;
    if (!utf8 || !utf8[0]) return 0;

    while (utf8[i] && o < 511) {
        unsigned char c = (unsigned char)utf8[i];
        unsigned int  cp;
        if (c < 0x80) {
            cp = c; i += 1;
        } else if ((c & 0xE0) == 0xC0 && utf8[i + 1]) {
            cp = ((unsigned int)(c & 0x1F) << 6) | ((unsigned char)utf8[i + 1] & 0x3F);
            i += 2;
        } else if ((c & 0xF0) == 0xE0 && utf8[i + 1] && utf8[i + 2]) {
            cp = ((unsigned int)(c & 0x0F) << 12)
               | (((unsigned char)utf8[i + 1] & 0x3F) << 6)
               | ((unsigned char)utf8[i + 2] & 0x3F);
            i += 3;
        } else if ((c & 0xF8) == 0xF0 && utf8[i + 1] && utf8[i + 2] && utf8[i + 3]) {
            cp = '?';                     /* 基本平面外字符，GBK 表示不了 */
            i += 4;
        } else {
            cp = '?'; i += 1;
        }
        wbuf[o++] = (WCHAR)cp;
    }
    wbuf[o] = 0;

    xp_mb_probe();
    if (!g_w2m) {                          /* 没有这个 API：退回原样拷贝 */
        xp_strncpy(ansi, utf8, (unsigned int)cap - 1);
        return (int)xp_strlen(ansi);
    }
    n = g_w2m(CP_ACP, 0, wbuf, -1, ansi, cap, NULL, NULL);
    if (n <= 0) {                          /* 有字符落不进 GBK 时逐个降级为 '?' */
        int k, j = 0;
        for (k = 0; k < o && j < cap - 1; k++) {
            char one[8];
            WCHAR ch = wbuf[k];
            if (g_w2m(CP_ACP, 0, &ch, 1, one, sizeof(one), NULL, NULL) > 0) {
                ansi[j++] = one[0];
            } else {
                ansi[j++] = '?';
            }
        }
        ansi[j] = 0;
        n = j;
    }
    return n;
}
