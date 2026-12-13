/* psaes.h - AES-256-CBC + PKCS#7，供 Phigros 存档条目使用
 *
 * 与 Python 版 phisave/aes.py 完全等价：
 *   KEY / IV 固定，加密结果必须逐字节一致。
 */
#ifndef PSAES_H
#define PSAES_H

#include <stddef.h>
#include <stdint.h>

/* Phigros 客户端内置的固定密钥 */
extern const uint8_t PSAES_KEY[32];
extern const uint8_t PSAES_IV[16];

/* 加密：自动做 PKCS#7 填充。成功返回 0，*out 由调用方 free()。 */
int psaes_encrypt(const uint8_t *in, size_t len, uint8_t **out, size_t *outlen);

/* 解密：会校验并去除 PKCS#7 填充。填充非法时返回 -1。 */
int psaes_decrypt(const uint8_t *in, size_t len, uint8_t **out, size_t *outlen);

/* 底层单块接口，测试用 */
typedef struct {
    uint8_t rk[240];
    int nr;
} psaes_ctx;

void psaes_init(psaes_ctx *ctx, const uint8_t key[32]);
void psaes_encrypt_block(const psaes_ctx *ctx, const uint8_t in[16], uint8_t out[16]);
void psaes_decrypt_block(const psaes_ctx *ctx, const uint8_t in[16], uint8_t out[16]);

#endif
