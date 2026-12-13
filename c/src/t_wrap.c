/* t_wrap.c - 验证 deflate stored 块包装 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 复制一份实现用于独立验证 */
static unsigned char *wrap(const unsigned char *data, unsigned long len, unsigned long *out_len)
{
    unsigned long blocks = (len + 65534) / 65535;
    if (blocks == 0) blocks = 1;
    unsigned long cap = len + blocks * 5 + 16;
    unsigned char *out = (unsigned char *)malloc(cap);
    if (!out) return NULL;

    unsigned long o = 0, pos = 0;
    for (;;) {
        unsigned long chunk = len - pos;
        if (chunk > 65535) chunk = 65535;
        int final = (pos + chunk >= len);

        out[o++] = (unsigned char)(final ? 1 : 0);
        out[o++] = (unsigned char)(chunk & 0xFF);
        out[o++] = (unsigned char)((chunk >> 8) & 0xFF);
        unsigned short nlen = (unsigned short)(~chunk);
        out[o++] = (unsigned char)(nlen & 0xFF);
        out[o++] = (unsigned char)((nlen >> 8) & 0xFF);
        if (chunk) memcpy(out + o, data + pos, chunk);
        o += chunk;
        pos += chunk;
        if (final) break;
    }
    *out_len = o;
    return out;
}

int main(int argc, char **argv)
{
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *buf = malloc((size_t)n);
    fread(buf, 1, (size_t)n, f);
    fclose(f);

    unsigned long clen = 0;
    unsigned char *c = wrap(buf, (unsigned long)n, &clen);

    FILE *g = fopen(argv[2], "wb");
    fwrite(c, 1, clen, g);
    fclose(g);
    printf("in=%ld out=%lu\n", n, clen);
    free(buf); free(c);
    return 0;
}
