/* t_sign.c - 用假凭证验证签名请求的服务端反应 */
#include <stdio.h>
#include <string.h>
#include "pscrypto.h"
#include "pshttp.h"
#include "psjson.h"

static int mac_auth(const char *kid, const char *mac_key, const char *method,
                    const char *url, char *out, int cap)
{
    const char *rest = strstr(url, "://") + 3;
    const char *slash = strchr(rest, '/');
    char host[256];
    size_t hlen = (size_t)(slash - rest);
    memcpy(host, rest, hlen); host[hlen] = 0;
    const char *uri = slash;

    long ts = 1700000000L;
    int nonce = 12345;
    char normalized[1024];
    snprintf(normalized, sizeof(normalized), "%ld\n%d\n%s\n%s\n%s\n443\n\n",
             ts, nonce, method, uri, host);

    uint8_t d[20]; char b64[64];
    ps_hmac_sha1((const uint8_t*)mac_key, strlen(mac_key),
                 (const uint8_t*)normalized, strlen(normalized), d);
    ps_base64_encode(d, 20, b64, sizeof(b64));

    printf("normalized:/n%s/n", normalized);
    printf("mac=%s\n", b64);
    snprintf(out, (size_t)cap, "MAC id=\"%s\",ts=\"%ld\",nonce=\"%d\",mac=\"%s\"",
             kid, ts, nonce, b64);
    return 0;
}

int main(void)
{
    char url[] = "https://open.tapapis.cn/account/profile/v1?client_id=rAK3FfdieFob2Nn8Am";
    char auth[1024];
    mac_auth("fakekid", "fakekey", "GET", url, auth, sizeof(auth));

    char hdr[1200];
    snprintf(hdr, sizeof(hdr), "Authorization: %s", auth);

    ps_http r; char err[512] = "";
    int rc = ps_http_do("GET", url, NULL, 0, NULL, hdr, &r, err, sizeof(err));
    printf("\nrc=%d status=%d err=%s\n", rc, r.status, err);
    printf("body: %.*s\n", (int)(r.len > 400 ? 400 : r.len), r.body ? r.body : "");
    ps_http_free(&r);
    return 0;
}
