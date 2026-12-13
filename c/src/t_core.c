/* t_core.c - 核心库自检：解出 demo 存档的 5 个条目并打印摘要 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "psaes.h"
#include "pszip.h"

static uint8_t *read_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = (uint8_t *)malloc((size_t)n);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return NULL; }
    fclose(f);
    *len = (size_t)n;
    return buf;
}

int main(int argc, char **argv)
{
    const char *path = (argc > 1) ? argv[1] : "samples/demo_game_record.dat";
    size_t len = 0;
    uint8_t *raw = read_file(path, &len);
    if (!raw) { fprintf(stderr, "cannot open %s\n", path); return 1; }

    printf("file   %s (%zu bytes)\n", path, len);

    ps_zip_entry *ents = NULL;
    int n = 0;
    if (ps_zip_read(raw, len, &ents, &n) != 0) {
        fprintf(stderr, "ZIP 解析失败\n");
        return 2;
    }
    printf("entries %d\n\n", n);

    for (int i = 0; i < n; i++) {
        printf("--- %s ---\n", ents[i].name);
        printf("  blob   %zu bytes\n", ents[i].size);
        if (ents[i].size < 2) { printf("  (too short)\n"); continue; }

        unsigned ver = ents[i].data[0];
        uint8_t *plain = NULL;
        size_t plen = 0;
        int rc = psaes_decrypt(ents[i].data + 1, ents[i].size - 1, &plain, &plen);
        if (rc != 0) {
            printf("  AES 解密失败\n");
            continue;
        }
        printf("  ver    %u\n", ver);
        printf("  plain  %zu bytes\n", plen);
        /* 打印前 32 字节 hex，方便和 Python 对拍 */
        printf("  head   ");
        for (size_t k = 0; k < plen && k < 32; k++) printf("%02x", plain[k]);
        printf("\n");
        uint32_t crc_p = ps_crc32(plain, plen);
        uint32_t crc_c = ps_crc32(ents[i].data, ents[i].size);
        printf("  crc    plain=%08x blob=%08x\n", crc_p, crc_c);
        free(plain);
    }

    ps_zip_free(ents, n);
    free(raw);
    return 0;
}
