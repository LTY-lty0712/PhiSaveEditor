/* pszip.c - ZIP 容器读写 + raw DEFLATE 解压
 *
 * 读：EOCD -> 中央目录 -> local header -> inflate / stored
 * 写：stored（method 0），带正确 CRC32
 */
#include "pszip.h"

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* CRC32                                                              */
/* ------------------------------------------------------------------ */

static uint32_t crc_table[256];
static int crc_ready = 0;

static void crc_init(void)
{
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++)
            c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        crc_table[i] = c;
    }
    crc_ready = 1;
}

uint32_t ps_crc32(const uint8_t *data, size_t len)
{
    if (!crc_ready) crc_init();
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++)
        c = crc_table[(c ^ data[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

/* ------------------------------------------------------------------ */
/* 动态字节缓冲                                                       */
/* ------------------------------------------------------------------ */

typedef struct {
    uint8_t *p;
    size_t len, cap;
    int oom;
} dbuf;

static void dbuf_init(dbuf *b) { b->p = NULL; b->len = b->cap = 0; b->oom = 0; }

static int dbuf_reserve(dbuf *b, size_t need)
{
    if (b->oom) return -1;
    if (b->len + need <= b->cap) return 0;
    size_t cap = b->cap ? b->cap : 256;
    while (cap < b->len + need) cap *= 2;
    uint8_t *np = (uint8_t *)realloc(b->p, cap);
    if (!np) { b->oom = 1; return -1; }
    b->p = np;
    b->cap = cap;
    return 0;
}

static int dbuf_put(dbuf *b, const void *src, size_t n)
{
    if (dbuf_reserve(b, n)) return -1;
    memcpy(b->p + b->len, src, n);
    b->len += n;
    return 0;
}

static int dbuf_byte(dbuf *b, uint8_t v)
{
    if (dbuf_reserve(b, 1)) return -1;
    b->p[b->len++] = v;
    return 0;
}

/* ------------------------------------------------------------------ */
/* INFLATE (RFC 1951)                                                 */
/* ------------------------------------------------------------------ */

typedef struct {
    const uint8_t *src;
    size_t len, pos;
    uint32_t bitbuf;
    int bitcnt;
    int err;
    dbuf *out;
} istate;

static uint32_t ibits(istate *s, int need)
{
    while (s->bitcnt < need) {
        if (s->pos >= s->len) { s->err = 1; return 0; }
        s->bitbuf |= (uint32_t)s->src[s->pos++] << s->bitcnt;
        s->bitcnt += 8;
    }
    uint32_t v = s->bitbuf & ((1u << need) - 1);
    s->bitbuf >>= need;
    s->bitcnt -= need;
    return v;
}

static void ialign(istate *s)
{
    s->bitbuf = 0;
    s->bitcnt = 0;
}

typedef struct {
    uint16_t counts[16];
    uint16_t symbols[288];
} huff;

static void huff_build(huff *h, const uint8_t *lengths, int n)
{
    memset(h->counts, 0, sizeof(h->counts));
    for (int i = 0; i < n; i++) h->counts[lengths[i]]++;
    h->counts[0] = 0;

    uint16_t offs[16];
    offs[0] = 0;
    offs[1] = 0;
    for (int i = 1; i < 15; i++) offs[i + 1] = (uint16_t)(offs[i] + h->counts[i]);
    for (int i = 0; i < n; i++)
        if (lengths[i]) h->symbols[offs[lengths[i]]++] = (uint16_t)i;
}

static int huff_decode(istate *s, const huff *h)
{
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= 15; len++) {
        if (s->err) return -1;
        code |= (int)ibits(s, 1);
        int count = h->counts[len];
        if (code - first < count) return h->symbols[index + (code - first)];
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    return -1;
}

static const uint16_t len_base[29] = {
    3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258
};
static const uint8_t len_extra[29] = {
    0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0
};
static const uint16_t dist_base[30] = {
    1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,
    257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
};
static const uint8_t dist_extra[30] = {
    0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,
    7,7,8,8,9,9,10,10,11,11,12,12,13,13
};

static int inflate_codes(istate *s, const huff *lit, const huff *dst)
{
    for (;;) {
        int sym = huff_decode(s, lit);
        if (sym < 0) return -1;
        if (sym < 256) {
            if (dbuf_byte(s->out, (uint8_t)sym)) return -1;
        } else if (sym == 256) {
            return 0;
        } else {
            sym -= 257;
            if (sym >= 29) return -1;
            size_t length = len_base[sym] + ibits(s, len_extra[sym]);
            int dsym = huff_decode(s, dst);
            if (dsym < 0 || dsym >= 30) return -1;
            size_t dist = dist_base[dsym] + ibits(s, dist_extra[dsym]);
            if (dist > s->out->len) return -1;
            if (dbuf_reserve(s->out, length)) return -1;
            size_t from = s->out->len - dist;
            for (size_t i = 0; i < length; i++)
                s->out->p[s->out->len + i] = s->out->p[from + i];
            s->out->len += length;
        }
        if (s->err) return -1;
    }
}

static int inflate_stored(istate *s)
{
    ialign(s);
    if (s->pos + 4 > s->len) return -1;
    uint16_t n = (uint16_t)(s->src[s->pos] | (s->src[s->pos + 1] << 8));
    s->pos += 4; /* 跳过 LEN 和 NLEN */
    if (s->pos + n > s->len) return -1;
    if (dbuf_put(s->out, s->src + s->pos, n)) return -1;
    s->pos += n;
    return 0;
}

static int inflate_fixed(istate *s)
{
    static huff lit, dst;
    static int built = 0;
    if (!built) {
        uint8_t lengths[288];
        int i = 0;
        for (; i < 144; i++) lengths[i] = 8;
        for (; i < 256; i++) lengths[i] = 9;
        for (; i < 280; i++) lengths[i] = 7;
        for (; i < 288; i++) lengths[i] = 8;
        huff_build(&lit, lengths, 288);
        for (i = 0; i < 30; i++) lengths[i] = 5;
        huff_build(&dst, lengths, 30);
        built = 1;
    }
    return inflate_codes(s, &lit, &dst);
}

static int inflate_dynamic(istate *s)
{
    static const uint8_t order[19] = {
        16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15
    };
    int hlit = (int)ibits(s, 5) + 257;
    int hdist = (int)ibits(s, 5) + 1;
    int hclen = (int)ibits(s, 4) + 4;
    if (hlit > 286 || hdist > 30) return -1;

    uint8_t cl[19];
    memset(cl, 0, sizeof(cl));
    for (int i = 0; i < hclen; i++) cl[order[i]] = (uint8_t)ibits(s, 3);

    huff clh;
    huff_build(&clh, cl, 19);

    uint8_t lengths[288 + 30];
    memset(lengths, 0, sizeof(lengths));
    int n = 0;
    while (n < hlit + hdist) {
        int sym = huff_decode(s, &clh);
        if (sym < 0) return -1;
        if (sym < 16) {
            lengths[n++] = (uint8_t)sym;
        } else if (sym == 16) {
            if (n == 0) return -1;
            uint8_t prev = lengths[n - 1];
            int rep = 3 + (int)ibits(s, 2);
            if (n + rep > hlit + hdist) return -1;
            while (rep--) lengths[n++] = prev;
        } else if (sym == 17) {
            int rep = 3 + (int)ibits(s, 3);
            if (n + rep > hlit + hdist) return -1;
            while (rep--) lengths[n++] = 0;
        } else {
            int rep = 11 + (int)ibits(s, 7);
            if (n + rep > hlit + hdist) return -1;
            while (rep--) lengths[n++] = 0;
        }
        if (s->err) return -1;
    }

    huff lit, dst;
    huff_build(&lit, lengths, hlit);
    huff_build(&dst, lengths + hlit, hdist);
    return inflate_codes(s, &lit, &dst);
}

static int inflate_raw(const uint8_t *src, size_t len, dbuf *out)
{
    istate s;
    memset(&s, 0, sizeof(s));
    s.src = src;
    s.len = len;
    s.out = out;

    int last = 0;
    while (!last) {
        if (s.err) return -1;
        last = (int)ibits(&s, 1);
        int type = (int)ibits(&s, 2);
        int rc;
        if (type == 0) rc = inflate_stored(&s);
        else if (type == 1) rc = inflate_fixed(&s);
        else if (type == 2) rc = inflate_dynamic(&s);
        else return -1;
        if (rc != 0 || s.err) return -1;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* ZIP 读                                                             */
/* ------------------------------------------------------------------ */

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint16_t rd16(const uint8_t *p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}
static void wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFF); p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF); p[3] = (uint8_t)((v >> 24) & 0xFF);
}
static void wr16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFF); p[1] = (uint8_t)((v >> 8) & 0xFF);
}

int ps_zip_read(const uint8_t *buf, size_t len, ps_zip_entry **out, int *out_count)
{
    *out = NULL;
    *out_count = 0;
    if (!buf || len < 22) return -1;

    /* 找 EOCD */
    size_t eocd = (size_t)-1;
    size_t start = (len > 65557) ? len - 65557 : 0;
    for (size_t i = len - 22 + 1; i-- > start;) {
        if (rd32(buf + i) == 0x06054b50u) { eocd = i; break; }
    }
    if (eocd == (size_t)-1) return -1;

    uint16_t count = rd16(buf + eocd + 10);
    uint32_t cd_size = rd32(buf + eocd + 12);
    uint32_t cd_off = rd32(buf + eocd + 16);
    if (count == 0) return -1;
    if ((size_t)cd_off + cd_size > len) return -1;

    ps_zip_entry *arr = (ps_zip_entry *)calloc(count, sizeof(ps_zip_entry));
    if (!arr) return -1;

    size_t p = cd_off;
    int ok = 0;
    for (int i = 0; i < count; i++) {
        if (p + 46 > len || rd32(buf + p) != 0x02014b50u) break;
        uint16_t method = rd16(buf + p + 10);
        uint32_t csize = rd32(buf + p + 20);
        uint32_t usize = rd32(buf + p + 24);
        uint16_t nlen = rd16(buf + p + 28);
        uint16_t elen = rd16(buf + p + 30);
        uint16_t clen = rd16(buf + p + 32);
        uint32_t lho = rd32(buf + p + 42);
        if (p + 46 + nlen > len) break;

        char *name = (char *)malloc(nlen + 1);
        if (!name) break;
        memcpy(name, buf + p + 46, nlen);
        name[nlen] = 0;

        /* local header */
        if ((size_t)lho + 30 > len || rd32(buf + lho) != 0x04034b50u) { free(name); break; }
        uint16_t lnlen = rd16(buf + lho + 26);
        uint16_t lelen = rd16(buf + lho + 28);
        size_t dstart = (size_t)lho + 30 + lnlen + lelen;
        if (dstart + csize > len) { free(name); break; }

        uint8_t *data = NULL;
        size_t dsize = 0;
        if (method == 0) {
            data = (uint8_t *)malloc(csize ? csize : 1);
            if (!data) { free(name); break; }
            memcpy(data, buf + dstart, csize);
            dsize = csize;
        } else if (method == 8) {
            dbuf b;
            dbuf_init(&b);
            if (inflate_raw(buf + dstart, csize, &b) != 0 || b.oom) {
                free(b.p); free(name); break;
            }
            data = b.p ? b.p : (uint8_t *)malloc(1);
            dsize = b.len;
        } else {
            free(name);
            break;
        }

        (void)usize;
        arr[i].name = name;
        arr[i].data = data;
        arr[i].size = dsize;
        p += 46 + nlen + elen + clen;
        ok = i + 1;
    }

    if (ok != count) {
        ps_zip_free(arr, ok);
        return -1;
    }
    *out = arr;
    *out_count = count;
    return 0;
}

/* ------------------------------------------------------------------ */
/* ZIP 写（stored，与 Phigros 客户端一致）                            */
/* ------------------------------------------------------------------ */

int ps_zip_write(const ps_zip_entry *entries, int count, uint8_t **out, size_t *outlen)
{
    dbuf b;
    dbuf_init(&b);

    /* 每个条目的中央目录信息 */
    typedef struct { uint32_t crc, csize, usize, off; uint16_t nlen; } cinfo;
    cinfo *ci = (cinfo *)calloc((size_t)count, sizeof(cinfo));
    if (!ci) return -1;

    uint32_t offset = 0;
    for (int i = 0; i < count; i++) {
        const char *name = entries[i].name;
        uint16_t nlen = (uint16_t)strlen(name);
        uint32_t crc = ps_crc32(entries[i].data, entries[i].size);

        ci[i].crc = crc;
        ci[i].csize = (uint32_t)entries[i].size;
        ci[i].usize = (uint32_t)entries[i].size;
        ci[i].off = offset;
        ci[i].nlen = nlen;

        uint8_t hdr[30];
        memset(hdr, 0, sizeof(hdr));
        wr32(hdr + 0, 0x04034b50u);
        wr16(hdr + 4, 20);        /* version needed */
        wr16(hdr + 6, 0x0800);    /* UTF-8 名 */
        wr16(hdr + 8, 0);         /* stored —— 与游戏自己写出的格式一致 */
        wr16(hdr + 10, 0);        /* time 00:00 */
        wr16(hdr + 12, 0x5821);   /* date 2024-01-01 */
        wr32(hdr + 14, crc);
        wr32(hdr + 18, ci[i].csize);
        wr32(hdr + 22, ci[i].usize);
        wr16(hdr + 26, nlen);
        wr16(hdr + 28, 0);

        if (dbuf_put(&b, hdr, 30)) { free(ci); free(b.p); return -1; }
        if (dbuf_put(&b, name, nlen)) { free(ci); free(b.p); return -1; }
        if (entries[i].size && dbuf_put(&b, entries[i].data, entries[i].size)) {
            free(ci); free(b.p); return -1;
        }
        offset = (uint32_t)b.len;
    }

    uint32_t cd_start = (uint32_t)b.len;
    for (int i = 0; i < count; i++) {
        uint8_t hdr[46];
        memset(hdr, 0, sizeof(hdr));
        wr32(hdr + 0, 0x02014b50u);
        wr16(hdr + 4, 20);
        wr16(hdr + 6, 20);
        wr16(hdr + 8, 0x0800);
        wr16(hdr + 10, 0);        /* stored（与本地头保持一致） */
        wr16(hdr + 12, 0);
        wr16(hdr + 14, 0x5821);
        wr32(hdr + 16, ci[i].crc);
        wr32(hdr + 20, ci[i].csize);
        wr32(hdr + 24, ci[i].usize);
        wr16(hdr + 28, ci[i].nlen);
        wr16(hdr + 30, 0);
        wr16(hdr + 32, 0);
        wr16(hdr + 34, 0);
        wr16(hdr + 36, 0);
        wr32(hdr + 38, 0);
        wr32(hdr + 42, ci[i].off);

        if (dbuf_put(&b, hdr, 46)) { free(ci); free(b.p); return -1; }
        if (dbuf_put(&b, entries[i].name, ci[i].nlen)) { free(ci); free(b.p); return -1; }
    }
    uint32_t cd_size = (uint32_t)b.len - cd_start;

    uint8_t eocd[22];
    memset(eocd, 0, sizeof(eocd));
    wr32(eocd + 0, 0x06054b50u);
    wr16(eocd + 8, (uint16_t)count);
    wr16(eocd + 10, (uint16_t)count);
    wr32(eocd + 12, cd_size);
    wr32(eocd + 16, cd_start);
    if (dbuf_put(&b, eocd, 22)) { free(ci); free(b.p); return -1; }

    free(ci);
    *out = b.p;
    *outlen = b.len;
    return 0;
}

void ps_zip_free(ps_zip_entry *entries, int count)
{
    if (!entries) return;
    for (int i = 0; i < count; i++) {
        free(entries[i].name);
        free(entries[i].data);
    }
    free(entries);
}
