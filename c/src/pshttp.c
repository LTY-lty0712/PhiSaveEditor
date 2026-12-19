/* pshttp.c - WinHTTP 封装 */
#include "pshttp.h"

#include <windows.h>
#include <winhttp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int ps_http_debug = 0;
int ps_http_timeout_ms = 0;

static wchar_t *to_wide(const char *s)
{
    if (!s) return NULL;
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 0) return NULL;
    wchar_t *w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)n);
    if (w) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}

void ps_url_encode(const char *s, char *out, int outcap)
{
    static const char hex[] = "0123456789ABCDEF";
    int o = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        unsigned char c = *p;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            if (o + 1 < outcap) out[o++] = (char)c;
        } else {
            if (o + 3 < outcap) {
                out[o++] = '%';
                out[o++] = hex[c >> 4];
                out[o++] = hex[c & 15];
            }
        }
    }
    if (o < outcap) out[o] = 0;
    else if (outcap > 0) out[outcap - 1] = 0;
}

void ps_http_free(ps_http *r)
{
    if (!r) return;
    free(r->body);
    r->body = NULL;
    r->len = 0;
    r->status = 0;
}

static void set_err(char *err, int errlen, const char *fmt, ...)
{
    if (!err || errlen <= 0) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, (size_t)errlen, fmt, ap);
    va_end(ap);
}

int ps_http_do(const char *method, const char *url,
               const void *body, size_t bodylen,
               const char *content_type,
               const char *extra_headers,
               ps_http *out, char *err, int errlen)
{
    out->status = 0;
    out->body = NULL;
    out->len = 0;

    wchar_t *wurl = to_wide(url);
    wchar_t *wmethod = to_wide(method);
    if (!wurl || !wmethod) {
        free(wurl); free(wmethod);
        set_err(err, errlen, "URL 编码失败");
        return -1;
    }

    /* 手动拆分 URL：保证请求用的 path 与签名时算的 uri 完全一致。
       WinHttpCrackUrl 会把 path 和 query 分开，拼回去时容易多一个 '?'。 */
    const char *p_scheme = strstr(url, "://");
    if (!p_scheme) {
        free(wurl); free(wmethod);
        set_err(err, errlen, "URL 缺少协议头");
        return -1;
    }
    const char *p_host = p_scheme + 3;
    const char *p_slash = strchr(p_host, '/');

    char host_a[256];
    const char *path_a;
    if (p_slash) {
        size_t n = (size_t)(p_slash - p_host);
        if (n >= sizeof(host_a)) n = sizeof(host_a) - 1;
        memcpy(host_a, p_host, n);
        host_a[n] = 0;
        path_a = p_slash;
    } else {
        strncpy(host_a, p_host, sizeof(host_a) - 1);
        host_a[sizeof(host_a) - 1] = 0;
        path_a = "/";
    }

    /* 支持 host:port 形式（本地服务、非标准端口的数据源会用到） */
    int port_override = 0;
    char *colon = strrchr(host_a, ':');
    if (colon && colon[1]) {
        port_override = atoi(colon + 1);
        if (port_override > 0 && port_override < 65536) *colon = 0;
        else port_override = 0;
    }

    wchar_t host[256] = L"";
    wchar_t path[4096] = L"";
    MultiByteToWideChar(CP_UTF8, 0, host_a, -1, host, 256);
    MultiByteToWideChar(CP_UTF8, 0, path_a, -1, path, 4096);

    int https = (strncmp(url, "https://", 8) == 0);
    unsigned short port = (unsigned short)(port_override > 0 ? port_override
                                                             : (https ? 443 : 80));

    if (ps_http_debug) {
        FILE *lf = fopen("cloud_debug.log", "a");
        if (lf) {
            fprintf(lf, "HTTP %s host=%s port=%u path=%s\n", method, host_a, port, path_a);
            fclose(lf);
        }
    }
    free(wurl);

    HINTERNET ses = WinHttpOpen(L"PhiSave/1.0",
                                WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) {
        free(wmethod);
        set_err(err, errlen, "WinHttpOpen 失败（%lu）", GetLastError());
        return -1;
    }
    if (ps_http_timeout_ms > 0) {
        WinHttpSetTimeouts(ses, ps_http_timeout_ms, ps_http_timeout_ms,
                           ps_http_timeout_ms, ps_http_timeout_ms);
    }

    HINTERNET con = WinHttpConnect(ses, host, port, 0);
    if (!con) {
        WinHttpCloseHandle(ses);
        free(wmethod);
        set_err(err, errlen, "连接 %ls 失败（%lu）", host, GetLastError());
        return -1;
    }

    DWORD flags = https ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET req = WinHttpOpenRequest(con, wmethod, path, NULL,
                                       WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    free(wmethod);
    if (!req) {
        WinHttpCloseHandle(con);
        WinHttpCloseHandle(ses);
        set_err(err, errlen, "创建请求失败（%lu）", GetLastError());
        return -1;
    }

    WinHttpAddRequestHeaders(req, L"User-Agent: LeanCloud-CSharp-SDK/1.0.3",
                             (DWORD)-1L, WINHTTP_ADDREQ_FLAG_ADD);
    WinHttpAddRequestHeaders(req, L"Accept: application/json",
                             (DWORD)-1L, WINHTTP_ADDREQ_FLAG_ADD);

    if (content_type && *content_type) {
        wchar_t *wct = to_wide(content_type);
        if (wct) {
            wchar_t hdr[512];
            swprintf(hdr, 512, L"Content-Type: %ls", wct);
            WinHttpAddRequestHeaders(req, hdr, (DWORD)-1L, WINHTTP_ADDREQ_FLAG_ADD);
            free(wct);
        }
    }
    if (extra_headers && *extra_headers) {
        wchar_t *wh = to_wide(extra_headers);
        if (wh) {
            WinHttpAddRequestHeaders(req, wh, (DWORD)-1L, WINHTTP_ADDREQ_FLAG_ADD);
            free(wh);
        }
    }

    BOOL ok = WinHttpSendRequest(req,
        WINHTTP_NO_ADDITIONAL_HEADERS, 0,
        (LPVOID)body, (DWORD)bodylen, (DWORD)bodylen, 0);
    if (!ok) {
        set_err(err, errlen, "发送请求失败（%lu）", GetLastError());
        goto cleanup;
    }
    if (!WinHttpReceiveResponse(req, NULL)) {
        set_err(err, errlen, "接收响应失败（%lu）", GetLastError());
        goto cleanup;
    }

    DWORD status = 0, slen = sizeof(status);
    WinHttpQueryHeaders(req,
        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX, &status, &slen, WINHTTP_NO_HEADER_INDEX);
    out->status = (int)status;

    /* 先取 Content-Length，用于校验是否读全 */
    DWORD expect = 0, esz = sizeof(expect);
    WinHttpQueryHeaders(req,
        WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX, &expect, &esz, WINHTTP_NO_HEADER_INDEX);

    /* 读响应体 */
    size_t cap = 4096, len = 0;
    char *buf = (char *)malloc(cap);
    if (!buf) {
        set_err(err, errlen, "内存不足");
        goto cleanup;
    }
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(req, &avail)) {
            free(buf); buf = NULL;
            set_err(err, errlen, "读取响应失败（%lu）", GetLastError());
            goto cleanup;
        }
        if (avail == 0) break;
        if (len + avail + 1 > cap) {
            while (len + avail + 1 > cap) cap *= 2;
            char *nb = (char *)realloc(buf, cap);
            if (!nb) { free(buf); buf = NULL; set_err(err, errlen, "内存不足"); goto cleanup; }
            buf = nb;
        }
        DWORD got = 0;
        if (!WinHttpReadData(req, buf + len, avail, &got)) {
            free(buf); buf = NULL;
            set_err(err, errlen, "读取数据失败（%lu）", GetLastError());
            goto cleanup;
        }
        if (got == 0) break;
        len += got;
    }
    buf[len] = 0;

    if (expect > 0 && len != expect) {
        free(buf); buf = NULL;
        char msg[160];
        snprintf(msg, sizeof(msg), "响应不完整（%zu / %lu 字节）", len, (unsigned long)expect);
        set_err(err, errlen, msg);
        goto cleanup;
    }
    out->body = buf;
    out->len = len;

cleanup:
    WinHttpCloseHandle(req);
    WinHttpCloseHandle(con);
    WinHttpCloseHandle(ses);
    return out->body ? 0 : -1;
}
