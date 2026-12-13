/* pshttp.h - WinHTTP 极简封装（只支持 https） */
#ifndef PSHTTP_H
#define PSHTTP_H

#include <stddef.h>

typedef struct {
    int status;
    char *body;
    size_t len;
} ps_http;

/* 返回 0 表示请求完成（无论 HTTP 状态码），-1 表示网络/参数错误 */
int ps_http_do(const char *method, const char *url,
               const void *body, size_t bodylen,
               const char *content_type,
               const char *extra_headers,
               ps_http *out, char *err, int errlen);

void ps_http_free(ps_http *r);

extern int ps_http_debug;

/* URL 百分号编码（用于 query），out 需足够大 */
void ps_url_encode(const char *s, char *out, int outcap);

#endif
