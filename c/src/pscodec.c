/* pscodec.c - 二进制读写原语 */
#include "pscodec.h"

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Reader                                                             */
/* ------------------------------------------------------------------ */

void psr_init(psreader *r, const uint8_t *data, size_t len)
{
    r->data = data;
    r->len = len;
    r->pos = 0;
    r->bit = 0;
    r->bitval = 0;
    r->err = 0;
}

void psr_seek(psreader *r, size_t pos)
{
    r->pos = pos;
    r->bit = 0;
}

void psr_align(psreader *r) { r->bit = 0; }

static int need(psreader *r, size_t n)
{
    if (r->pos + n > r->len) { r->err = 1; return 0; }
    return 1;
}

int psr_u8(psreader *r)
{
    psr_align(r);
    if (!need(r, 1)) return 0;
    return r->data[r->pos++];
}

int psr_u16(psreader *r)
{
    psr_align(r);
    if (!need(r, 2)) return 0;
    int v = r->data[r->pos] | (r->data[r->pos + 1] << 8);
    r->pos += 2;
    return v;
}

int32_t psr_i32(psreader *r)
{
    psr_align(r);
    if (!need(r, 4)) return 0;
    uint32_t v = (uint32_t)r->data[r->pos]
               | ((uint32_t)r->data[r->pos + 1] << 8)
               | ((uint32_t)r->data[r->pos + 2] << 16)
               | ((uint32_t)r->data[r->pos + 3] << 24);
    r->pos += 4;
    return (int32_t)v;
}

float psr_f32(psreader *r)
{
    psr_align(r);
    if (!need(r, 4)) return 0.0f;
    uint32_t v = (uint32_t)r->data[r->pos]
               | ((uint32_t)r->data[r->pos + 1] << 8)
               | ((uint32_t)r->data[r->pos + 2] << 16)
               | ((uint32_t)r->data[r->pos + 3] << 24);
    r->pos += 4;
    float f;
    memcpy(&f, &v, 4);
    return f;
}

int psr_bool(psreader *r)
{
    if (r->bit == 0) {
        if (!need(r, 1)) return 0;
        r->bitval = r->data[r->pos++];
    }
    int v = (r->bitval >> r->bit) & 1;
    r->bit = (r->bit + 1) & 7;
    return v;
}

int psr_varshort(psreader *r)
{
    psr_align(r);
    if (!need(r, 1)) return 0;
    uint8_t b0 = r->data[r->pos];
    if (b0 & 0x80) {
        if (!need(r, 2)) return 0;
        uint8_t b1 = r->data[r->pos + 1];
        r->pos += 2;
        return (b0 & 0x7F) | (b1 << 7);
    }
    r->pos += 1;
    return b0;
}

char *psr_str(psreader *r, size_t *outlen)
{
    int n = psr_varshort(r);
    if (r->err || n < 0) { if (outlen) *outlen = 0; return NULL; }
    if (!need(r, (size_t)n)) { if (outlen) *outlen = 0; return NULL; }
    char *s = (char *)malloc((size_t)n + 1);
    if (!s) { r->err = 1; if (outlen) *outlen = 0; return NULL; }
    memcpy(s, r->data + r->pos, (size_t)n);
    s[n] = 0;
    r->pos += (size_t)n;
    if (outlen) *outlen = (size_t)n;
    return s;
}

uint8_t *psr_take(psreader *r, size_t n)
{
    psr_align(r);
    if (!need(r, n)) return NULL;
    uint8_t *p = (uint8_t *)malloc(n ? n : 1);
    if (!p) { r->err = 1; return NULL; }
    memcpy(p, r->data + r->pos, n);
    r->pos += n;
    return p;
}

size_t psr_remaining(const psreader *r)
{
    return (r->pos <= r->len) ? (r->len - r->pos) : 0;
}

/* ------------------------------------------------------------------ */
/* Writer                                                             */
/* ------------------------------------------------------------------ */

static int w_reserve(pswriter *w, size_t n)
{
    if (w->oom) return 0;
    if (w->len + n <= w->cap) return 1;
    size_t cap = w->cap ? w->cap : 256;
    while (cap < w->len + n) cap *= 2;
    uint8_t *np = (uint8_t *)realloc(w->p, cap);
    if (!np) { w->oom = 1; return 0; }
    w->p = np;
    w->cap = cap;
    return 1;
}

void psw_init(pswriter *w)
{
    memset(w, 0, sizeof(*w));
    w->bit_index = (size_t)-1;
}

void psw_free(pswriter *w)
{
    free(w->p);
    memset(w, 0, sizeof(*w));
    w->bit_index = (size_t)-1;
}

void psw_align(pswriter *w) { w->bit = 0; }

void psw_u8(pswriter *w, int v)
{
    psw_align(w);
    if (!w_reserve(w, 1)) return;
    w->p[w->len++] = (uint8_t)(v & 0xFF);
}

void psw_u16(pswriter *w, int v)
{
    psw_align(w);
    if (!w_reserve(w, 2)) return;
    w->p[w->len++] = (uint8_t)(v & 0xFF);
    w->p[w->len++] = (uint8_t)((v >> 8) & 0xFF);
}

void psw_i32(pswriter *w, int32_t v)
{
    psw_align(w);
    if (!w_reserve(w, 4)) return;
    uint32_t u = (uint32_t)v;
    w->p[w->len++] = (uint8_t)(u & 0xFF);
    w->p[w->len++] = (uint8_t)((u >> 8) & 0xFF);
    w->p[w->len++] = (uint8_t)((u >> 16) & 0xFF);
    w->p[w->len++] = (uint8_t)((u >> 24) & 0xFF);
}

void psw_f32(pswriter *w, float f)
{
    uint32_t u;
    memcpy(&u, &f, 4);
    psw_i32(w, (int32_t)u);
}

void psw_bool(pswriter *w, int v)
{
    if (w->bit == 0) {
        if (!w_reserve(w, 1)) return;
        w->p[w->len++] = 0;
        w->bit_index = w->len - 1;
    }
    if (v && w->bit_index != (size_t)-1)
        w->p[w->bit_index] |= (uint8_t)(1u << w->bit);
    w->bit = (w->bit + 1) & 7;
}

void psw_varshort(pswriter *w, int v)
{
    psw_align(w);
    if (v < 0) v = 0;
    if (v > 0x7FFF) v = 0x7FFF;
    if (v < 0x80) {
        if (!w_reserve(w, 1)) return;
        w->p[w->len++] = (uint8_t)v;
    } else {
        if (!w_reserve(w, 2)) return;
        w->p[w->len++] = (uint8_t)((v & 0x7F) | 0x80);
        w->p[w->len++] = (uint8_t)(v >> 7);
    }
}

void psw_str(pswriter *w, const char *s)
{
    if (!s) s = "";
    size_t n = strlen(s);
    psw_varshort(w, (int)n);
    psw_raw(w, s, n);
}

void psw_raw(pswriter *w, const void *p, size_t n)
{
    psw_align(w);
    if (!n) return;
    if (!w_reserve(w, n)) return;
    memcpy(w->p + w->len, p, n);
    w->len += n;
}

uint8_t *psw_take(pswriter *w, size_t *len)
{
    uint8_t *p = w->p;
    *len = w->len;
    w->p = NULL;
    w->len = w->cap = 0;
    return p;
}
