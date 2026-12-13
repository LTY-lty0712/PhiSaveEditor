/* pscrypto.h - MD5 / SHA1 / HMAC-SHA1 / Base64（TapTap 签名所需） */
#ifndef PSCRYPTO_H
#define PSCRYPTO_H

#include <stddef.h>
#include <stdint.h>

/* MD5：输出 16 字节 */
void ps_md5(const uint8_t *data, size_t len, uint8_t out[16]);
/* 输出小写十六进制（33 字节含结尾 0） */
void ps_md5_hex(const uint8_t *data, size_t len, char out[33]);

/* SHA1：输出 20 字节 */
void ps_sha1(const uint8_t *data, size_t len, uint8_t out[20]);

/* HMAC-SHA1：输出 20 字节 */
void ps_hmac_sha1(const uint8_t *key, size_t keylen,
                  const uint8_t *msg, size_t msglen,
                  uint8_t out[20]);

/* Base64 编码，返回写入长度（不含结尾 0） */
int ps_base64_encode(const uint8_t *data, size_t len, char *out, int outcap);

/* Base64 解码，返回写入字节数；失败返回 -1 */
int ps_base64_decode(const char *s, uint8_t *out, int outcap);

#endif
