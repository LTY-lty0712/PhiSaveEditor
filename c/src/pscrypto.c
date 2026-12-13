/* pscrypto.c - MD5 / SHA1 / HMAC-SHA1 / Base64 */
#include "pscrypto.h"

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* MD5                                                                */
/* ------------------------------------------------------------------ */

typedef struct {
    uint32_t a, b, c, d;
    uint64_t len;
    uint8_t buf[64];
} md5_ctx;

static const uint32_t MD5_K[64] = {
    0xd76aa478,0xe8c7b756,0x242070db,0xc1bdceee,0xf57c0faf,0x4787c62a,0xa8304613,0xfd469501,
    0x698098d8,0x8b44f7af,0xffff5bb1,0x895cd7be,0x6b901122,0xfd987193,0xa679438e,0x49b40821,
    0xf61e2562,0xc040b340,0x265e5a51,0xe9b6c7aa,0xd62f105d,0x02441453,0xd8a1e681,0xe7d3fbc8,
    0x21e1cde6,0xc33707d6,0xf4d50d87,0x455a14ed,0xa9e3e905,0xfcefa3f8,0x676f02d9,0x8d2a4c8a,
    0xfffa3942,0x8771f681,0x6d9d6122,0xfde5380c,0xa4beea44,0x4bdecfa9,0xf6bb4b60,0xbebfbc70,
    0x289b7ec6,0xeaa127fa,0xd4ef3085,0x04881d05,0xd9d4d039,0xe6db99e5,0x1fa27cf8,0xc4ac5665,
    0xf4292244,0x432aff97,0xab9423a7,0xfc93a039,0x655b59c3,0x8f0ccc92,0xffeff47d,0x85845dd1,
    0x6fa87e4f,0xfe2ce6e0,0xa3014314,0x4e0811a1,0xf7537e82,0xbd3af235,0x2ad7d2bb,0xeb86d391,
};

static const uint8_t MD5_S[64] = {
    7,12,17,22, 7,12,17,22, 7,12,17,22, 7,12,17,22,
    5, 9,14,20, 5, 9,14,20, 5, 9,14,20, 5, 9,14,20,
    4,11,16,23, 4,11,16,23, 4,11,16,23, 4,11,16,23,
    6,10,15,21, 6,10,15,21, 6,10,15,21, 6,10,15,21,
};

#define ROTL32(x, n) (((x) << (n)) | ((x) >> (32 - (n))))

static void md5_block(md5_ctx *c, const uint8_t *p)
{
    uint32_t m[16];
    for (int i = 0; i < 16; i++)
        m[i] = (uint32_t)p[i * 4] | ((uint32_t)p[i * 4 + 1] << 8)
             | ((uint32_t)p[i * 4 + 2] << 16) | ((uint32_t)p[i * 4 + 3] << 24);

    uint32_t a = c->a, b = c->b, cc = c->c, d = c->d;
    for (int i = 0; i < 64; i++) {
        uint32_t f;
        int g;
        if (i < 16) { f = (b & cc) | (~b & d); g = i; }
        else if (i < 32) { f = (d & b) | (~d & cc); g = (5 * i + 1) & 15; }
        else if (i < 48) { f = b ^ cc ^ d; g = (3 * i + 5) & 15; }
        else { f = cc ^ (b | ~d); g = (7 * i) & 15; }

        uint32_t tmp = d;
        d = cc;
        cc = b;
        b = b + ROTL32(a + f + MD5_K[i] + m[g], MD5_S[i]);
        a = tmp;
    }
    c->a += a; c->b += b; c->c += cc; c->d += d;
}

void ps_md5(const uint8_t *data, size_t len, uint8_t out[16])
{
    md5_ctx c;
    c.a = 0x67452301; c.b = 0xefcdab89; c.c = 0x98badcfe; c.d = 0x10325476;
    c.len = len;

    size_t full = len / 64;
    for (size_t i = 0; i < full; i++) md5_block(&c, data + i * 64);

    uint8_t tail[128];
    size_t rem = len % 64;
    memcpy(tail, data + full * 64, rem);
    tail[rem] = 0x80;
    size_t padlen = (rem < 56) ? 64 : 128;
    memset(tail + rem + 1, 0, padlen - rem - 1);

    uint64_t bits = (uint64_t)len * 8;
    for (int i = 0; i < 8; i++) tail[padlen - 8 + i] = (uint8_t)(bits >> (8 * i));

    md5_block(&c, tail);
    if (padlen == 128) md5_block(&c, tail + 64);

    uint32_t v[4] = { c.a, c.b, c.c, c.d };
    for (int i = 0; i < 4; i++) {
        out[i * 4] = (uint8_t)(v[i] & 0xFF);
        out[i * 4 + 1] = (uint8_t)((v[i] >> 8) & 0xFF);
        out[i * 4 + 2] = (uint8_t)((v[i] >> 16) & 0xFF);
        out[i * 4 + 3] = (uint8_t)((v[i] >> 24) & 0xFF);
    }
}

void ps_md5_hex(const uint8_t *data, size_t len, char out[33])
{
    uint8_t d[16];
    ps_md5(data, len, d);
    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < 16; i++) {
        out[i * 2] = hex[d[i] >> 4];
        out[i * 2 + 1] = hex[d[i] & 15];
    }
    out[32] = 0;
}

/* ------------------------------------------------------------------ */
/* SHA1                                                               */
/* ------------------------------------------------------------------ */

typedef struct {
    uint32_t h[5];
    uint64_t len;
    uint8_t buf[64];
} sha1_ctx;

static uint32_t sha1_rotl(uint32_t x, int n)
{
    return (x << n) | (x >> (32 - n));
}

static void sha1_block(sha1_ctx *c, const uint8_t *p)
{
    uint32_t w[80];
    for (int i = 0; i < 16; i++)
        w[i] = ((uint32_t)p[i * 4] << 24) | ((uint32_t)p[i * 4 + 1] << 16)
             | ((uint32_t)p[i * 4 + 2] << 8) | (uint32_t)p[i * 4 + 3];
    for (int i = 16; i < 80; i++)
        w[i] = sha1_rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);

    uint32_t a = c->h[0], b = c->h[1], cc = c->h[2], d = c->h[3], e = c->h[4];
    for (int i = 0; i < 80; i++) {
        uint32_t f, k;
        if (i < 20) { f = (b & cc) | (~b & d); k = 0x5A827999; }
        else if (i < 40) { f = b ^ cc ^ d; k = 0x6ED9EBA1; }
        else if (i < 60) { f = (b & cc) | (b & d) | (cc & d); k = 0x8F1BBCDC; }
        else { f = b ^ cc ^ d; k = 0xCA62C1D6; }

        uint32_t tmp = sha1_rotl(a, 5) + f + e + k + w[i];
        e = d; d = cc; cc = sha1_rotl(b, 30); b = a; a = tmp;
    }
    c->h[0] += a; c->h[1] += b; c->h[2] += cc; c->h[3] += d; c->h[4] += e;
}

void ps_sha1(const uint8_t *data, size_t len, uint8_t out[20])
{
    sha1_ctx c;
    c.h[0] = 0x67452301; c.h[1] = 0xEFCDAB89; c.h[2] = 0x98BADCFE;
    c.h[3] = 0x10325476; c.h[4] = 0xC3D2E1F0;
    c.len = len;

    size_t full = len / 64;
    for (size_t i = 0; i < full; i++) sha1_block(&c, data + i * 64);

    uint8_t tail[128];
    size_t rem = len % 64;
    memcpy(tail, data + full * 64, rem);
    tail[rem] = 0x80;
    size_t padlen = (rem < 56) ? 64 : 128;
    memset(tail + rem + 1, 0, padlen - rem - 1);

    uint64_t bits = (uint64_t)len * 8;
    for (int i = 0; i < 8; i++) tail[padlen - 1 - i] = (uint8_t)(bits >> (8 * i));

    sha1_block(&c, tail);
    if (padlen == 128) sha1_block(&c, tail + 64);

    for (int i = 0; i < 5; i++) {
        out[i * 4] = (uint8_t)(c.h[i] >> 24);
        out[i * 4 + 1] = (uint8_t)(c.h[i] >> 16);
        out[i * 4 + 2] = (uint8_t)(c.h[i] >> 8);
        out[i * 4 + 3] = (uint8_t)c.h[i];
    }
}

void ps_hmac_sha1(const uint8_t *key, size_t keylen,
                  const uint8_t *msg, size_t msglen,
                  uint8_t out[20])
{
    uint8_t k[64];
    memset(k, 0, sizeof(k));
    if (keylen > 64) ps_sha1(key, keylen, k);
    else memcpy(k, key, keylen);

    uint8_t ipad[64], opad[64];
    for (int i = 0; i < 64; i++) {
        ipad[i] = (uint8_t)(k[i] ^ 0x36);
        opad[i] = (uint8_t)(k[i] ^ 0x5C);
    }

    uint8_t *inner = (uint8_t *)malloc(64 + msglen);
    if (!inner) return;
    memcpy(inner, ipad, 64);
    memcpy(inner + 64, msg, msglen);
    uint8_t ih[20];
    ps_sha1(inner, 64 + msglen, ih);
    free(inner);

    uint8_t outer[64 + 20];
    memcpy(outer, opad, 64);
    memcpy(outer + 64, ih, 20);
    ps_sha1(outer, 84, out);
}

/* ------------------------------------------------------------------ */
/* Base64                                                             */
/* ------------------------------------------------------------------ */

int ps_base64_encode(const uint8_t *data, size_t len, char *out, int outcap)
{
    static const char tbl[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t need = ((len + 2) / 3) * 4;
    if ((int)need + 1 > outcap) return -1;

    size_t o = 0;
    for (size_t i = 0; i < len; i += 3) {
        uint32_t v = (uint32_t)data[i] << 16;
        if (i + 1 < len) v |= (uint32_t)data[i + 1] << 8;
        if (i + 2 < len) v |= data[i + 2];

        out[o++] = tbl[(v >> 18) & 0x3F];
        out[o++] = tbl[(v >> 12) & 0x3F];
        out[o++] = (i + 1 < len) ? tbl[(v >> 6) & 0x3F] : '=';
        out[o++] = (i + 2 < len) ? tbl[v & 0x3F] : '=';
    }
    out[o] = 0;
    return (int)o;
}

int ps_base64_decode(const char *s, uint8_t *out, int outcap)
{
    static int8_t tbl_init = 0;
    static int8_t tbl[256];
    if (!tbl_init) {
        for (int i = 0; i < 256; i++) tbl[i] = -1;
        const char *a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (int i = 0; a[i]; i++) tbl[(unsigned char)a[i]] = (int8_t)i;
        tbl_init = 1;
    }

    int o = 0;
    int buf = 0, bits = 0;
    for (const char *p = s; *p; p++) {
        if (*p == '=' || *p == '\n' || *p == '\r') continue;
        int v = tbl[(unsigned char)*p];
        if (v < 0) return -1;
        buf = (buf << 6) | v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (o >= outcap) return -1;
            out[o++] = (uint8_t)((buf >> bits) & 0xFF);
        }
    }
    return o;
}
