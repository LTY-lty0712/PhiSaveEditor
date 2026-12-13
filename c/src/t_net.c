#include <stdio.h>
#include <string.h>
#include "pscrypto.h"
#include "psjson.h"
#include "pstaptap.h"

static void hex(const unsigned char *d, int n, char *out) {
    static const char h[] = "0123456789abcdef";
    for (int i = 0; i < n; i++) { out[i*2] = h[d[i]>>4]; out[i*2+1] = h[d[i]&15]; }
    out[n*2] = 0;
}

int main(void)
{
    char buf[256];

    ps_md5_hex((const unsigned char*)"abc", 3, buf);
    printf("md5(abc)      %s  %s\n", buf,
           strcmp(buf, "900150983cd24fb0d6963f7d28e17f72") == 0 ? "OK" : "FAIL");

    unsigned char s1[20]; char h1[64];
    ps_sha1((const unsigned char*)"abc", 3, s1); hex(s1, 20, h1);
    printf("sha1(abc)     %s  %s\n", h1,
           strcmp(h1, "a9993e364706816aba3e25717850c26c9cd0d89d") == 0 ? "OK" : "FAIL");

    ps_sha1((const unsigned char*)"", 0, s1); hex(s1, 20, h1);
    printf("sha1('')      %s  %s\n", h1,
           strcmp(h1, "da39a3ee5e6b4b0d3255bfef95601890afd80709") == 0 ? "OK" : "FAIL");

    unsigned char hm[20]; char hh[64];
    ps_hmac_sha1((const unsigned char*)"key", 3,
                 (const unsigned char*)"The quick brown fox jumps over the lazy dog", 43, hm);
    hex(hm, 20, hh);
    printf("hmac-sha1     %s  %s\n", hh,
           strcmp(hh, "de7c9b85b8b78aa6bc8a7a36f70a90701c9db4d9") == 0 ? "OK" : "FAIL");

    char b64[64];
    ps_base64_encode((const unsigned char*)"abc", 3, b64, sizeof(b64));
    printf("base64(abc)   %s  %s\n", b64, strcmp(b64, "YWJj") == 0 ? "OK" : "FAIL");

    const char *js = "{\"data\":{\"error\":\"authorization_pending\",\"kid\":\"K1\"},\"success\":false}";
    ps_json_get(js, "error", buf, sizeof(buf));
    printf("json error    %s  %s\n", buf, strcmp(buf, "authorization_pending") == 0 ? "OK" : "FAIL");
    ps_json_get(js, "kid", buf, sizeof(buf));
    printf("json kid      %s  %s\n", buf, strcmp(buf, "K1") == 0 ? "OK" : "FAIL");
    ps_json_raw(js, "data", buf, sizeof(buf));
    printf("json raw      %s\n", buf);

    printf("\n--- 真实设备码请求 ---\n");
    ps_tap_code code; char err[512] = "";
    if (ps_tap_request_code(&code, err, sizeof(err)) == 0) {
        printf("user_code     %s\n", code.user_code);
        printf("verify_url    %s\n", code.verify_url);
        printf("qr_url        %s\n", code.qr_url);
        printf("interval      %d\n", code.interval);
        printf("expires_in    %d\n", code.expires_in);
        printf("device_id     %s\n", code.device_id);

        int r = ps_tap_poll_once(&code, buf, sizeof(buf), err, sizeof(err));
        printf("poll          r=%d err=%s\n", r, err);
    } else {
        printf("FAILED: %s\n", err);
    }
    return 0;
}
