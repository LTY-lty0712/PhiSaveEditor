/* pscodec.h - Phigros 存档的二进制读写原语
 *
 * 与 phisave/codec.py 严格等价：
 *   - 整数小端
 *   - varshort：低 7 位 + 最高位续位（1~2 字节）
 *   - string：varshort 字节长度 + UTF-8
 *   - bool 按位打包，从最低位开始，每 8 个一组；遇到非 bool 字段立即结束当前组
 */
#ifndef PSCODEC_H
#define PSCODEC_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    const uint8_t *data;
    size_t len;
    size_t pos;
    int bit;
    uint8_t bitval;
    int err;
} psreader;

typedef struct {
    uint8_t *p;
    size_t len, cap;
    int bit;
    size_t bit_index;
    int oom;
} pswriter;

void psr_init(psreader *r, const uint8_t *data, size_t len);
void psr_seek(psreader *r, size_t pos);
void psr_align(psreader *r);   /* 结束当前位组（该字节已在首次读位时消耗） */
int  psr_u8(psreader *r);
int  psr_u16(psreader *r);
int32_t psr_i32(psreader *r);
float psr_f32(psreader *r);
int  psr_bool(psreader *r);
int  psr_varshort(psreader *r);
char *psr_str(psreader *r, size_t *outlen);   /* malloc，调用方 free */
uint8_t *psr_take(psreader *r, size_t n);     /* malloc，调用方 free */
size_t psr_remaining(const psreader *r);

void psw_init(pswriter *w);
void psw_free(pswriter *w);
void psw_align(pswriter *w);
void psw_u8(pswriter *w, int v);
void psw_u16(pswriter *w, int v);
void psw_i32(pswriter *w, int32_t v);
void psw_f32(pswriter *w, float v);
void psw_bool(pswriter *w, int v);
void psw_varshort(pswriter *w, int v);
void psw_str(pswriter *w, const char *s);
void psw_raw(pswriter *w, const void *p, size_t n);
/* 交出缓冲所有权（调用方 free），writer 置空 */
uint8_t *psw_take(pswriter *w, size_t *len);

#endif
