/* pszip.h - 最小 ZIP 读写（读支持 deflate/stored，写使用 stored）
 *
 * Phigros 存档是标准 ZIP，条目内容是 AES 密文，本身已不可压缩，
 * 所以写出时用 stored 与 deflate 体积相近，却能省掉一整套压缩器。
 */
#ifndef PSZIP_H
#define PSZIP_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    char *name;       /* UTF-8 / ASCII 文件名 */
    uint8_t *data;    /* 解压后的内容 */
    size_t size;
} ps_zip_entry;

/* 读取 ZIP。成功返回 0，*out 由 ps_zip_free 释放。 */
int ps_zip_read(const uint8_t *buf, size_t len, ps_zip_entry **out, int *out_count);

/* 写出 ZIP（stored）。成功返回 0，*out 由调用方 free()。 */
int ps_zip_write(const ps_zip_entry *entries, int count, uint8_t **out, size_t *outlen);

void ps_zip_free(ps_zip_entry *entries, int count);

/* 单独暴露给测试 */
uint32_t ps_crc32(const uint8_t *data, size_t len);

#endif
