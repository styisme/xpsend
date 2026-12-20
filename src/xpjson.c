/* ============================================================================
 *  XPSend - xpjson.c
 *  极简 JSON 解析/生成（满足 LocalSend v2 协议所需）。
 *  解析器为递归下降，遇到错误即返回已构造的部分树。
 * ==========================================================================*/
#include "xpsend.h"

typedef struct {
    const char *p;
    const char *end;
    int depth;
} JP;

static JNODE *jp_value(JP *j);

static JNODE *jnew(int type)
{
    JNODE *n = (JNODE *)xp_calloc(1, sizeof(JNODE));
    if (n) n->type = type;
    return n;
}

static void jskip(JP *j)
{
    while (j->p < j->end) {
        char c = *j->p;
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') j->p++;
        else break;
    }
}

static int hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* 解析带引号的字符串，返回已分配内存（调用者持有） */
static char *jp_string(JP *j)
{
    const char *s;
    char *out;
    int cap, len = 0;

    jskip(j);
    if (j->p >= j->end || *j->p != '"') return NULL;
    j->p++;
    s = j->p;

    /* 先估算容量：剩余长度 + 1 */
    cap = (int)(j->end - s) + 1;
    if (cap > 65536) cap = 65536;
    out = (char *)xp_alloc((unsigned int)cap);
    if (!out) return NULL;

    while (j->p < j->end && *j->p != '"') {
        char c = *j->p++;
        if (c == '\\' && j->p < j->end) {
            c = *j->p++;
            switch (c) {
            case 'n': c = '\n'; break;
            case 'r': c = '\r'; break;
            case 't': c = '\t'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case 'u': {
                int i, v = 0;
                for (i = 0; i < 4 && j->p < j->end; i++) {
                    int h = hexval(*j->p++);
                    if (h < 0) break;
                    v = (v << 4) | h;
                }
                if (v < 0x80) {
                    if (len + 1 < cap) out[len++] = (char)v;
                } else if (v < 0x800) {
                    if (len + 2 < cap) {
                        out[len++] = (char)(0xC0 | (v >> 6));
                        out[len++] = (char)(0x80 | (v & 0x3F));
                    }
                } else {
                    if (len + 3 < cap) {
                        out[len++] = (char)(0xE0 | (v >> 12));
                        out[len++] = (char)(0x80 | ((v >> 6) & 0x3F));
                        out[len++] = (char)(0x80 | (v & 0x3F));
                    }
                }
                continue;
            }
            default: break;
            }
        }
        if (len + 1 < cap) out[len++] = c;
    }
    if (j->p < j->end && *j->p == '"') j->p++;
    out[len] = 0;
    return out;
}

static void jlink(JNODE *parent, JNODE *child)
{
    if (!parent->child) parent->child = child;
    else {
        JNODE *t = parent->child;
        while (t->next) t = t->next;
        t->next = child;
    }
}

static JNODE *jp_object(JP *j)
{
    JNODE *obj = jnew(JOBJ);
    if (!obj) return NULL;
    j->p++; /* { */
    for (;;) {
        char *key;
        JNODE *val;
        jskip(j);
        if (j->p >= j->end) break;
        if (*j->p == '}') { j->p++; break; }
        if (*j->p == ',') { j->p++; continue; }
        key = jp_string(j);
        if (!key) { j->p++; continue; }
        jskip(j);
        if (j->p < j->end && *j->p == ':') j->p++;
        val = jp_value(j);
        if (val) {
            val->key = key;
            jlink(obj, val);
        } else {
            xp_free(key);
        }
        jskip(j);
        if (j->p < j->end && *j->p == ',') { j->p++; continue; }
        if (j->p < j->end && *j->p == '}') { j->p++; break; }
        if (j->p >= j->end) break;
    }
    return obj;
}

static JNODE *jp_array(JP *j)
{
    JNODE *arr = jnew(JARR);
    if (!arr) return NULL;
    j->p++; /* [ */
    for (;;) {
        JNODE *val;
        jskip(j);
        if (j->p >= j->end) break;
        if (*j->p == ']') { j->p++; break; }
        if (*j->p == ',') { j->p++; continue; }
        val = jp_value(j);
        if (val) jlink(arr, val);
        jskip(j);
        if (j->p < j->end && *j->p == ',') { j->p++; continue; }
        if (j->p < j->end && *j->p == ']') { j->p++; break; }
        if (j->p >= j->end) break;
    }
    return arr;
}

static JNODE *jp_value(JP *j)
{
    JNODE *n;
    jskip(j);
    if (j->p >= j->end) return NULL;
    if (j->depth > 32) return NULL;

    switch (*j->p) {
    case '{':
        j->depth++;
        n = jp_object(j);
        j->depth--;
        return n;
    case '[':
        j->depth++;
        n = jp_array(j);
        j->depth--;
        return n;
    case '"':
        n = jnew(JSTR);
        if (!n) return NULL;
        n->str = jp_string(j);
        return n;
    case 't':
        if (j->end - j->p >= 4) {
            j->p += 4;
            n = jnew(JBOOL);
            if (n) n->num = 1;
            return n;
        }
        return NULL;
    case 'f':
        if (j->end - j->p >= 5) {
            j->p += 5;
            n = jnew(JBOOL);
            if (n) n->num = 0;
            return n;
        }
        return NULL;
    case 'n':
        if (j->end - j->p >= 4) {
            j->p += 4;
            return jnew(JNULL);
        }
        return NULL;
    default: {
        XP_U64 v = 0;
        int neg = 0, any = 0;
        if (*j->p == '-') { neg = 1; j->p++; }
        while (j->p < j->end) {
            char c = *j->p;
            if (c >= '0' && c <= '9') { v = v * 10 + (XP_U64)(c - '0'); any = 1; j->p++; }
            else if (c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-') { j->p++; }
            else break;
        }
        if (!any) { j->p++; return NULL; }
        n = jnew(JNUM);
        if (n) n->num = neg ? (XP_U64)(-(long long)v) : v;
        return n;
    }
    }
}

JNODE *json_parse(const char *txt, int len)
{
    JP j;
    JNODE *n;
    if (!txt || len <= 0) return NULL;
    j.p = txt;
    j.end = txt + len;
    j.depth = 0;
    n = jp_value(&j);
    return n;
}

void json_free(JNODE *n)
{
    while (n) {
        JNODE *next = n->next;
        if (n->child) json_free(n->child);
        if (n->key) xp_free(n->key);
        if (n->str) xp_free(n->str);
        xp_free(n);
        n = next;
    }
}

JNODE *json_get(JNODE *obj, const char *key)
{
    JNODE *c;
    if (!obj) return NULL;
    c = obj->child;
    while (c) {
        if (c->key && xp_stricmp(c->key, key) == 0) return c;
        c = c->next;
    }
    return NULL;
}

const char *json_str(JNODE *obj, const char *key, const char *def)
{
    JNODE *n = json_get(obj, key);
    if (!n) return def;
    if (n->type == JSTR) return n->str ? n->str : def;
    return def;
}

int json_int(JNODE *obj, const char *key, int def)
{
    JNODE *n = json_get(obj, key);
    if (!n) return def;
    if (n->type == JNUM || n->type == JBOOL) return (int)n->num;
    if (n->type == JSTR && n->str) return xp_atoi(n->str);
    return def;
}

int json_bool(JNODE *obj, const char *key, int def)
{
    JNODE *n = json_get(obj, key);
    if (!n) return def;
    if (n->type == JBOOL || n->type == JNUM) return n->num ? 1 : 0;
    return def;
}

JNODE *json_child(JNODE *n) { return n ? n->child : NULL; }
JNODE *json_next(JNODE *n)  { return n ? n->next : NULL; }
const char *json_key(JNODE *n) { return n ? n->key : NULL; }
int json_type(JNODE *n) { return n ? n->type : JNULL; }

const char *json_val(JNODE *n)
{
    if (!n) return "";
    if (n->type == JSTR) return n->str ? n->str : "";
    return "";
}

/* ------------------------------------------------------------ 生成 ------- */

void xb_init(XPBUF *b, int cap)
{
    if (cap < 64) cap = 64;
    b->p = (char *)xp_alloc((unsigned int)cap);
    b->len = 0;
    b->cap = cap;
    if (b->p) b->p[0] = 0;
}

void xb_free(XPBUF *b)
{
    if (b->p) xp_free(b->p);
    b->p = NULL;
    b->len = b->cap = 0;
}

static void xb_need(XPBUF *b, int extra)
{
    if (!b->p) return;
    if (b->len + extra + 1 >= b->cap) {
        int ncap = b->cap ? b->cap : 256;
        while (b->len + extra + 1 >= ncap) ncap *= 2;
        b->p = (char *)xp_realloc(b->p, (unsigned int)ncap);
        b->cap = ncap;
    }
}

void xb_addc(XPBUF *b, char c)
{
    if (!b->p) return;
    xb_need(b, 1);
    if (!b->p) return;
    b->p[b->len++] = c;
    b->p[b->len] = 0;
}

void xb_add(XPBUF *b, const char *s)
{
    int n;
    if (!b->p || !s) return;
    n = (int)xp_strlen(s);
    xb_need(b, n);
    if (!b->p) return;
    memcpy(b->p + b->len, s, (unsigned int)n);
    b->len += n;
    b->p[b->len] = 0;
}

void xb_addf(XPBUF *b, const char *fmt, ...)
{
    char tmp[1024];
    va_list ap;
    va_start(ap, fmt);
    xp_vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    xb_add(b, tmp);
}

void xb_js(XPBUF *b, const char *s)
{
    char tmp[8];
    xb_addc(b, '"');
    if (!s) s = "";
    while (*s) {
        unsigned char c = (unsigned char)*s++;
        switch (c) {
        case '"':  xb_add(b, "\\\""); break;
        case '\\': xb_add(b, "\\\\"); break;
        case '\n': xb_add(b, "\\n"); break;
        case '\r': xb_add(b, "\\r"); break;
        case '\t': xb_add(b, "\\t"); break;
        default:
            if (c < 0x20) {
                xp_snprintf(tmp, sizeof(tmp), "\\u%04x", (unsigned int)c);
                xb_add(b, tmp);
            } else {
                xb_addc(b, (char)c);
            }
        }
    }
    xb_addc(b, '"');
}
