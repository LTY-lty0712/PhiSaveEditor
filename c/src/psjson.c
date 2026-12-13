/* psjson.c - 极简 JSON 取值 */
#include "psjson.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *p;
} jcur;

static void skip_ws(jcur *c)
{
    while (*c->p == ' ' || *c->p == '\t' || *c->p == '\r' || *c->p == '\n') c->p++;
}

/* 跳过一整个值（对象/数组/字符串/字面量） */
static int skip_value(jcur *c);

static int skip_string(jcur *c)
{
    if (*c->p != '"') return -1;
    c->p++;
    while (*c->p) {
        if (*c->p == '\\') {
            c->p++;
            if (!*c->p) return -1;
            c->p++;
        } else if (*c->p == '"') {
            c->p++;
            return 0;
        } else {
            c->p++;
        }
    }
    return -1;
}

static int skip_value(jcur *c)
{
    skip_ws(c);
    if (*c->p == '"') return skip_string(c);
    if (*c->p == '{' || *c->p == '[') {
        char open = *c->p, close = (open == '{') ? '}' : ']';
        c->p++;
        int depth = 1;
        while (*c->p && depth > 0) {
            if (*c->p == '"') {
                if (skip_string(c) != 0) return -1;
                continue;
            }
            if (*c->p == open) depth++;
            else if (*c->p == close) depth--;
            if (depth > 0) c->p++;
        }
        if (depth == 0) { c->p++; return 0; }
        return -1;
    }
    /* 数字 / true / false / null */
    while (*c->p && *c->p != ',' && *c->p != '}' && *c->p != ']' &&
           *c->p != ' ' && *c->p != '\r' && *c->p != '\n' && *c->p != '\t')
        c->p++;
    return 0;
}

/* 读取当前值到 out（字符串会反转义） */
static int read_value(jcur *c, char *out, int outcap)
{
    skip_ws(c);
    int o = 0;

    if (*c->p == '"') {
        c->p++;
        while (*c->p && *c->p != '"') {
            char ch = *c->p;
            if (ch == '\\') {
                c->p++;
                switch (*c->p) {
                case 'n': ch = '\n'; break;
                case 't': ch = '\t'; break;
                case 'r': ch = '\r'; break;
                case 'b': ch = '\b'; break;
                case 'f': ch = '\f'; break;
                case 'u': {
                    /* \uXXXX 简化处理：只解 BMP 且转成 UTF-8 */
                    unsigned cp = 0;
                    for (int k = 1; k <= 4; k++) {
                        char h = c->p[k];
                        cp <<= 4;
                        if (h >= '0' && h <= '9') cp |= (unsigned)(h - '0');
                        else if (h >= 'a' && h <= 'f') cp |= (unsigned)(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') cp |= (unsigned)(h - 'A' + 10);
                    }
                    c->p += 4;
                    if (cp < 0x80) {
                        if (o + 1 < outcap) out[o++] = (char)cp;
                    } else if (cp < 0x800) {
                        if (o + 2 < outcap) {
                            out[o++] = (char)(0xC0 | (cp >> 6));
                            out[o++] = (char)(0x80 | (cp & 0x3F));
                        }
                    } else {
                        if (o + 3 < outcap) {
                            out[o++] = (char)(0xE0 | (cp >> 12));
                            out[o++] = (char)(0x80 | ((cp >> 6) & 0x3F));
                            out[o++] = (char)(0x80 | (cp & 0x3F));
                        }
                    }
                    ch = 0;
                    break;
                }
                default: ch = *c->p; break;
                }
                if (ch && o + 1 < outcap) out[o++] = ch;
                if (*c->p) c->p++;
            } else {
                if (o + 1 < outcap) out[o++] = ch;
                c->p++;
            }
        }
        if (*c->p == '"') c->p++;
        out[o < outcap ? o : outcap - 1] = 0;
        return 0;
    }

    /* 字面量 / 数字 */
    while (*c->p && *c->p != ',' && *c->p != '}' && *c->p != ']' &&
           *c->p != ' ' && *c->p != '\r' && *c->p != '\n' && *c->p != '\t') {
        if (o + 1 < outcap) out[o++] = *c->p;
        c->p++;
    }
    out[o] = 0;
    return 0;
}

/* 在对象内查找 key，返回 1 找到，0 没有，-1 格式错误 */
static int find_key_anywhere(jcur *c, const char *key, char *out, int outcap, int depth)
{
    if (depth > 24) return -1;
    skip_ws(c);
    if (*c->p != '{' && *c->p != '[') return 0;

    char close = (*c->p == '{') ? '}' : ']';
    c->p++;

    for (;;) {
        skip_ws(c);
        if (*c->p == close) { c->p++; return 0; }
        if (!*c->p) return -1;

        if (*c->p == '"') {
            char name[128];
            if (read_value(c, name, sizeof(name)) != 0) return -1;

            skip_ws(c);
            if (*c->p == ':') {
                c->p++;
                skip_ws(c);
                if (*c->p == '{' || *c->p == '[') {
                    /* 先在子结构里递归找；找不到时 sub 已被打乱，
                       必须用原来的 c 跳过整段，不能复用 sub */
                    jcur sub = *c;
                    if (find_key_anywhere(&sub, key, out, outcap, depth + 1) == 1) {
                        *c = sub;
                        return 1;
                    }
                    if (skip_value(c) != 0) return -1;
                } else {
                    if (strcmp(name, key) == 0)
                        return read_value(c, out, outcap), 1;
                    if (skip_value(c) != 0) return -1;
                }
            } else if (*c->p == ',') {
                c->p++;
            } else {
                return -1;
            }
        } else if (*c->p == ',') {
            c->p++;
        } else if (*c->p == close) {
            continue;
        } else if (*c->p == '{' || *c->p == '[') {
            /* 数组元素（或裸对象）也要递归进去找，
               否则 {"results":[{...,"url":"..."}]} 这种结构会被整个跳过 */
            jcur sub = *c;
            if (find_key_anywhere(&sub, key, out, outcap, depth + 1) == 1) {
                *c = sub;
                return 1;
            }
            if (skip_value(c) != 0) return -1;
        } else {
            return -1;
        }
    }
}

/* 定位 key 对应值的起点，返回指针；找不到返回 NULL */
static const char *locate_value(const char *json, const char *key)
{
    char pat[192];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    size_t plen = strlen(pat);
    const char *p = json;
    while ((p = strstr(p, pat)) != NULL) {
        p += plen;
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (*p != ':') continue;
        p++;
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        return p;
    }
    return NULL;
}

int ps_json_raw(const char *json, const char *key, char *out, int outcap)
{
    if (!json || !key || !out || outcap < 2) return -1;
    const char *p = locate_value(json, key);
    if (!p) { out[0] = 0; return -1; }
    jcur c = { p };
    if (skip_value(&c) != 0) { out[0] = 0; return -1; }
    int n = (int)(c.p - p);
    if (n >= outcap) n = outcap - 1;
    memcpy(out, p, (size_t)n);
    out[n] = 0;
    return 0;
}

int ps_json_get_direct(const char *json, const char *key, char *out, int outcap)
{
    if (!json || !key || !out || outcap < 2) return -1;
    out[0] = 0;

    const char *p = strstr(json, "\"results\"");
    if (!p) return -1;
    p = strchr(p, '[');
    if (!p) return -1;
    p++;
    while (*p == ' ' || *p == '\r' || *p == '\n' || *p == '\t') p++;
    if (*p != '{') return -1;

    jcur c = { p };
    c.p++;                       /* 跳过 '{' */

    for (;;) {
        skip_ws(&c);
        if (*c.p == '}') return -1;
        if (*c.p != '"') return -1;

        char name[128];
        if (read_value(&c, name, sizeof(name)) != 0) return -1;

        skip_ws(&c);
        if (*c.p != ':') return -1;
        c.p++;
        skip_ws(&c);

        if (*c.p == '{' || *c.p == '[') {
            /* 嵌套对象整段跳过，这是本函数的关键 */
            if (skip_value(&c) != 0) return -1;
        } else {
            if (strcmp(name, key) == 0) {
                read_value(&c, out, outcap);
                return 0;
            }
            if (skip_value(&c) != 0) return -1;
        }

        skip_ws(&c);
        if (*c.p == ',') c.p++;
        else if (*c.p == '}') return -1;
    }
}

int ps_json_get(const char *json, const char *key, char *out, int outcap)
{
    if (!json || !key || !out || outcap < 2) return -1;
    jcur c = { json };
    skip_ws(&c);
    if (*c.p != '{' && *c.p != '[') return -1;
    out[0] = 0;
    int r = find_key_anywhere(&c, key, out, outcap, 0);
    if (r == 1) return 0;
    out[0] = 0;
    return -1;
}

int ps_json_get_in(const char *json, const char *parent_key,
                   const char *key, char *out, int outcap)
{
    if (!parent_key) return ps_json_get(json, key, out, outcap);

    /* 先定位父对象的起始 '{'，再在其内部找 key */
    char probe[8];
    if (ps_json_get(json, parent_key, probe, sizeof(probe)) != 0) {
        /* 父节点可能是对象，用另一种方式：搜索 "parent_key" 后的 '{' */
    }

    const char *p = json;
    char pat[160];
    snprintf(pat, sizeof(pat), "\"%s\"", parent_key);
    size_t plen = strlen(pat);
    while ((p = strstr(p, pat)) != NULL) {
        p += plen;
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (*p != ':') continue;
        p++;
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (*p != '{') continue;
        jcur c = { p };
        out[0] = 0;
        int r = find_key_anywhere(&c, key, out, outcap, 0);
        if (r == 1) return 0;
    }
    out[0] = 0;
    return -1;
}
