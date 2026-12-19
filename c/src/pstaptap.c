/* pstaptap.c - TapTap OAuth 设备码 + LeanCloud 云存档读写 */
#include "pstaptap.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "pscrypto.h"
#include "pshttp.h"
#include "psjson.h"

typedef struct {
    const char *client_id;
    const char *app_key;
    const char *accounts;
    const char *open_api;
    const char *lc;
} tap_cfg;

static const tap_cfg CFG[2] = {
    {   /* 国服 */
        "rAK3FfdieFob2Nn8Am",
        "Qr9AEqtuoSVS3zeD6iVbM4ZC0AtkJcQ89tywVyi0",
        "https://accounts.tapapis.cn",
        "https://open.tapapis.cn",
        "https://rak3ffdi.cloud.tds1.tapapis.cn"
    },
    {   /* 国际服 */
        "kviehleldgxsagpozb",
        "tG9CTm0LDD736k9HMM9lBZrbeBGRmUkjSfNLDNib",
        "https://accounts.tapapis.com",
        "https://open.tapapis.com",
        "https://kviehlel.cloud.ap-sg.tapapis.com"
    },
};

static int g_debug = 0;

void ps_taptap_set_debug(int on)
{
    g_debug = on;
    ps_http_debug = on;
    if (on) {
        FILE *f = fopen("cloud_debug.log", "w");
        if (f) { fprintf(f, "== PhiSave cloud debug ==\n"); fclose(f); }
    }
}

static void logf_(const char *fmt, ...)
{
    if (!g_debug) return;
    FILE *f = fopen("cloud_debug.log", "a");
    if (!f) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fprintf(f, "\n");
    fclose(f);
}

static void set_err(char *err, int errlen, const char *msg)
{
    if (err && errlen > 0) {
        strncpy(err, msg, (size_t)errlen - 1);
        err[errlen - 1] = 0;
    }
}

static void gen_device_id(char *out, int cap)
{
    static const char hex[] = "0123456789abcdef";
    srand((unsigned)(GetTickCount() ^ (unsigned)time(NULL)));
    int n = cap - 1;
    if (n > 32) n = 32;
    for (int i = 0; i < n; i++) out[i] = hex[rand() & 15];
    out[n] = 0;
}

static long long now_ms(void)
{
    return (long long)time(NULL) * 1000;
}

static void lc_sign(const tap_cfg *cfg, char *out, int cap)
{
    char buf[160];
    long long ts = now_ms();
    snprintf(buf, sizeof(buf), "%lld%s", ts, cfg->app_key);
    char hash[33];
    ps_md5_hex((const uint8_t *)buf, strlen(buf), hash);
    snprintf(out, (size_t)cap, "%s,%lld", hash, ts);
}

/* MAC 签名头 */
static int mac_auth(const char *kid, const char *mac_key, const char *algo,
                    const char *method, const char *url, char *out, int cap)
{
    if (algo && *algo && strcmp(algo, "hmac-sha-1") != 0) {
        logf_("mac_auth: unsupported algo %s", algo);
        return -1;
    }

    const char *rest = strstr(url, "://");
    if (!rest) return -1;
    rest += 3;
    const char *slash = strchr(rest, '/');
    if (!slash) return -1;

    char host[256];
    size_t hlen = (size_t)(slash - rest);
    if (hlen >= sizeof(host)) hlen = sizeof(host) - 1;
    memcpy(host, rest, hlen);
    host[hlen] = 0;

    const char *uri = slash;
    long ts = (long)time(NULL);
    int nonce = rand();

    char normalized[1600];
    snprintf(normalized, sizeof(normalized), "%ld\n%d\n%s\n%s\n%s\n443\n\n",
             ts, nonce, method, uri, host);

    uint8_t digest[20];
    ps_hmac_sha1((const uint8_t *)mac_key, strlen(mac_key),
                 (const uint8_t *)normalized, strlen(normalized), digest);

    char b64[64];
    ps_base64_encode(digest, 20, b64, sizeof(b64));

    logf_("MAC normalized:\n%s", normalized);
    logf_("MAC digest=%s", b64);

    snprintf(out, (size_t)cap,
             "MAC id=\"%s\",ts=\"%ld\",nonce=\"%d\",mac=\"%s\"",
             kid, ts, nonce, b64);
    return 0;
}

/* ------------------------------------------------------------------ */
/* 设备码                                                             */
/* ------------------------------------------------------------------ */

int ps_tap_request_code(ps_tap_code *out, int intl, char *err, int errlen)
{
    const tap_cfg *cfg = &CFG[intl ? 1 : 0];
    memset(out, 0, sizeof(*out));
    out->intl = intl ? 1 : 0;
    gen_device_id(out->device_id, sizeof(out->device_id));
    strcpy(out->verify_url, intl ? "https://accounts.taptap.com/device"
                                 : "https://accounts.taptap.cn/device");

    char info[128];
    snprintf(info, sizeof(info), "{\"device_id\":\"%s\"}", out->device_id);
    char einfo[256];
    ps_url_encode(info, einfo, sizeof(einfo));

    char body[512];
    snprintf(body, sizeof(body),
             "client_id=%s&response_type=device_code&scope=public_profile"
             "&version=2.1&platform=unity&info=%s",
             cfg->client_id, einfo);

    char url[256];
    snprintf(url, sizeof(url), "%s/oauth2/v1/device/code", cfg->accounts);

    ps_http r;
    if (ps_http_do("POST", url, body, strlen(body),
                   "application/x-www-form-urlencoded", NULL, &r, err, errlen) != 0) {
        logf_("device/code 网络失败");
        return -1;
    }

    logf_("device/code HTTP %d: %.*s", r.status, (int)(r.len > 600 ? 600 : (int)r.len),
          r.body ? r.body : "");

    int ok = 0;
    if (r.status == 200) {
        if (ps_json_get(r.body, "device_code", out->device_code, sizeof(out->device_code)) == 0 &&
            ps_json_get(r.body, "user_code", out->user_code, sizeof(out->user_code)) == 0) {
            char tmp[512];
            if (ps_json_get(r.body, "verification_url", tmp, sizeof(tmp)) == 0)
                strncpy(out->verify_url, tmp, sizeof(out->verify_url) - 1);
            if (ps_json_get(r.body, "qrcode_url", out->qr_url, sizeof(out->qr_url)) != 0) {
                snprintf(out->qr_url, sizeof(out->qr_url),
                         "%s?qrcode=1&user_code=%s", out->verify_url, out->user_code);
            }
            char num[32];
            out->interval = (ps_json_get(r.body, "interval", num, sizeof(num)) == 0) ? atoi(num) : 2;
            out->expires_in = (ps_json_get(r.body, "expires_in", num, sizeof(num)) == 0) ? atoi(num) : 300;
            if (out->interval < 2) out->interval = 2;
            ok = 1;
        }
    }

    if (!ok) {
        char e[256] = "";
        ps_json_get(r.body, "error_description", e, sizeof(e));
        if (!e[0]) ps_json_get(r.body, "msg", e, sizeof(e));
        if (!e[0]) snprintf(e, sizeof(e), "HTTP %d", r.status);
        char msg[400];
        snprintf(msg, sizeof(msg), "申请授权码失败：%s", e);
        set_err(err, errlen, msg);
        ps_http_free(&r);
        return -1;
    }

    ps_http_free(&r);
    return 0;
}

int ps_tap_poll_once(const ps_tap_code *c, char *token_json, int cap,
                     char *err, int errlen)
{
    const tap_cfg *cfg = &CFG[c->intl ? 1 : 0];

    char info[128];
    snprintf(info, sizeof(info), "{\"device_id\":\"%s\"}", c->device_id);
    char einfo[256];
    ps_url_encode(info, einfo, sizeof(einfo));

    char body[512];
    snprintf(body, sizeof(body),
             "grant_type=device_token&client_id=%s&secret_type=hmac-sha-1"
             "&code=%s&version=1.0&platform=unity&info=%s",
             cfg->client_id, c->device_code, einfo);

    char url[256];
    snprintf(url, sizeof(url), "%s/oauth2/v1/token", cfg->accounts);

    ps_http r;
    if (ps_http_do("POST", url, body, strlen(body),
                   "application/x-www-form-urlencoded", NULL, &r, err, errlen) != 0)
        return -1;

    int result = -1;
    char code[128] = "";
    ps_json_get(r.body, "error", code, sizeof(code));

    if (code[0] == 0) {
        char kid[1024] = "";
        if (ps_json_get(r.body, "kid", kid, sizeof(kid)) == 0 && kid[0]) {
            int n = (int)r.len;
            if (n >= cap) n = cap - 1;
            memcpy(token_json, r.body, (size_t)n);
            token_json[n] = 0;
            result = 0;
            logf_("token OK kid=%s", kid);
        } else {
            set_err(err, errlen, "授权响应缺少凭证字段");
            logf_("token 缺 kid: %.*s", (int)(r.len > 400 ? 400 : (int)r.len),
                  r.body ? r.body : "");
        }
    } else if (strcmp(code, "authorization_pending") == 0 ||
               strcmp(code, "authorization_waiting") == 0 ||
               strcmp(code, "slow_down") == 0) {
        result = 1;
    } else if (strcmp(code, "expired_token") == 0) {
        set_err(err, errlen, "授权码已过期，请重新获取");
    } else if (strcmp(code, "access_denied") == 0) {
        set_err(err, errlen, "你取消了授权");
    } else {
        char desc[256] = "";
        ps_json_get(r.body, "error_description", desc, sizeof(desc));
        char msg[400];
        snprintf(msg, sizeof(msg), "授权失败：%s %s", code, desc);
        set_err(err, errlen, msg);
        logf_("token error %s %s", code, desc);
    }

    ps_http_free(&r);
    return result;
}

/* ------------------------------------------------------------------ */
/* 换 sessionToken                                                    */
/* ------------------------------------------------------------------ */

int ps_tap_session(const char *token_json, int intl, char *session, int cap,
                   char *nick, int nickcap, char *err, int errlen)
{
    const tap_cfg *cfg = &CFG[intl ? 1 : 0];
    session[0] = 0;
    if (nick && nickcap > 0) nick[0] = 0;

    char kid[1024] = "", mac_key[512] = "", algo[64] = "hmac-sha-1", scope[256] = "";
    if (ps_json_get(token_json, "kid", kid, sizeof(kid)) != 0 ||
        ps_json_get(token_json, "mac_key", mac_key, sizeof(mac_key)) != 0) {
        set_err(err, errlen, "授权凭证不完整");
        logf_("session: token 缺少 kid/mac_key");
        return -1;
    }
    ps_json_get(token_json, "mac_algorithm", algo, sizeof(algo));
    ps_json_get(token_json, "scope", scope, sizeof(scope));

    logf_("session: kid=%s mac_key_len=%d algo=%s scope=%s",
          kid, (int)strlen(mac_key), algo, scope);

    int has_profile = (strstr(scope, "public_profile") != NULL);
    char purl[512];
    snprintf(purl, sizeof(purl), "%s/account/%s/v1?client_id=%s",
             cfg->open_api, has_profile ? "profile" : "basic-info", cfg->client_id);

    char auth[2400];
    if (mac_auth(kid, mac_key, algo, "GET", purl, auth, sizeof(auth)) != 0) {
        set_err(err, errlen, "签名算法不支持（需要 hmac-sha-1）");
        return -1;
    }

    char hdr[2600];
    snprintf(hdr, sizeof(hdr), "Authorization: %s", auth);
    logf_("profile GET %s", purl);

    ps_http pr;
    if (ps_http_do("GET", purl, NULL, 0, NULL, hdr, &pr, err, errlen) != 0)
        return -1;

    logf_("profile HTTP %d: %.*s", pr.status, (int)(pr.len > 600 ? 600 : (int)pr.len),
          pr.body ? pr.body : "");

    if (pr.status != 200) {
        char detail[256] = "";
        ps_json_get(pr.body, "error_description", detail, sizeof(detail));
        if (!detail[0]) ps_json_get(pr.body, "msg", detail, sizeof(detail));
        char msg[400];
        snprintf(msg, sizeof(msg), "获取 TapTap 资料失败（HTTP %d）%s%s",
                 pr.status, detail[0] ? "：" : "", detail);
        set_err(err, errlen, msg);
        ps_http_free(&pr);
        return -1;
    }

    char profile_data[4096] = "";
    if (ps_json_raw(pr.body, "data", profile_data, sizeof(profile_data)) != 0 ||
        profile_data[0] != '{') {
        set_err(err, errlen, "资料响应格式异常");
        ps_http_free(&pr);
        return -1;
    }
    if (nick && nickcap > 0) {
        if (ps_json_get(pr.body, "name", nick, nickcap) != 0)
            ps_json_get(pr.body, "nickname", nick, nickcap);
    }
    ps_http_free(&pr);

    char token_data[4096] = "";
    if (ps_json_raw(token_json, "data", token_data, sizeof(token_data)) != 0 ||
        token_data[0] != '{') {
        set_err(err, errlen, "授权凭证格式异常");
        return -1;
    }

    size_t need = strlen(profile_data) + strlen(token_data) + 128;
    char *payload = (char *)malloc(need);
    if (!payload) {
        set_err(err, errlen, "内存不足");
        return -1;
    }

    size_t plen = strlen(profile_data);
    while (plen > 1 && (profile_data[plen - 1] == '}' || profile_data[plen - 1] == ' ' ||
                        profile_data[plen - 1] == '\n' || profile_data[plen - 1] == '\r'))
        plen--;
    size_t tstart = 0;
    while (token_data[tstart] == '{' || token_data[tstart] == ' ') tstart++;
    size_t tend = strlen(token_data);
    while (tend > tstart && (token_data[tend - 1] == '}' || token_data[tend - 1] == ' ' ||
                             token_data[tend - 1] == '\n' || token_data[tend - 1] == '\r'))
        tend--;

    snprintf(payload, need, "{\"authData\":{\"taptap\":{%.*s,%.*s}}}",
             (int)plen - 1, profile_data + 1,
             (int)(tend - tstart), token_data + tstart);

    char sign[160];
    lc_sign(cfg, sign, sizeof(sign));
    char hdr2[300];
    snprintf(hdr2, sizeof(hdr2), "X-LC-Id: %s\r\nX-LC-Sign: %s", cfg->client_id, sign);

    char lcurl[256];
    snprintf(lcurl, sizeof(lcurl), "%s/1.1/users", cfg->lc);

    ps_http ur;
    int rc = ps_http_do("POST", lcurl, payload, strlen(payload),
                        "application/json", hdr2, &ur, err, errlen);
    free(payload);
    if (rc != 0) return -1;

    logf_("users HTTP %d: %.*s", ur.status, (int)(ur.len > 600 ? 600 : (int)ur.len),
          ur.body ? ur.body : "");

    int ok = 0;
    if (ur.status == 200 || ur.status == 201) {
        if (ps_json_get(ur.body, "sessionToken", session, cap) == 0 && session[0]) {
            if (nick && nickcap > 0) {
                char n2[256];
                if (ps_json_get(ur.body, "nickname", n2, sizeof(n2)) == 0 && n2[0])
                    strncpy(nick, n2, (size_t)nickcap - 1);
            }
            ok = 1;
        }
    }

    if (!ok) {
        char detail[256] = "";
        ps_json_get(ur.body, "error", detail, sizeof(detail));
        char msg[400];
        snprintf(msg, sizeof(msg), "换取存档凭证失败（HTTP %d）%s%s",
                 ur.status, detail[0] ? "：" : "", detail);
        set_err(err, errlen, msg);
    }
    ps_http_free(&ur);
    return ok ? 0 : -1;
}

/* ------------------------------------------------------------------ */
/* 下载                                                               */
/* ------------------------------------------------------------------ */

int ps_cloud_download(const char *session, int intl,
                      unsigned char **data, size_t *len, ps_cloud_meta *meta,
                      char *nick, int nickcap, char *err, int errlen)
{
    const tap_cfg *cfg = &CFG[intl ? 1 : 0];
    *data = NULL;
    *len = 0;
    if (meta) memset(meta, 0, sizeof(*meta));

    char hdr[1100];
    snprintf(hdr, sizeof(hdr),
             "X-LC-Id: %s\r\nX-LC-Key: %s\r\nX-LC-Session: %s",
             cfg->client_id, cfg->app_key, session);

    char url[256];
    snprintf(url, sizeof(url), "%s/1.1/users/me", cfg->lc);

    ps_http me;
    if (ps_http_do("GET", url, NULL, 0, NULL, hdr, &me, err, errlen) != 0)
        return -1;
    if (me.status != 200) {
        char msg[256];
        snprintf(msg, sizeof(msg), "登录状态无效（HTTP %d），请重新登录", me.status);
        set_err(err, errlen, msg);
        ps_http_free(&me);
        return -1;
    }

    char uid[128] = "";
    ps_json_get(me.body, "objectId", uid, sizeof(uid));
    if (!uid[0]) {
        set_err(err, errlen, "无法读取账号 ID");
        ps_http_free(&me);
        return -1;
    }
    if (nick && nickcap > 0) {
        if (ps_json_get(me.body, "nickname", nick, nickcap) != 0)
            ps_json_get(me.body, "username", nick, nickcap);
    }
    ps_http_free(&me);

    if (meta) strncpy(meta->user_object_id, uid, sizeof(meta->user_object_id) - 1);

    char where[512];
    snprintf(where, sizeof(where),
             "{\"user\":{\"__type\":\"Pointer\",\"className\":\"_User\",\"objectId\":\"%s\"}}", uid);
    char ewhere[1600];
    ps_url_encode(where, ewhere, sizeof(ewhere));

    char qurl[2048];
    snprintf(qurl, sizeof(qurl),
             "%s/1.1/classes/_GameSave?skip=0&limit=100&order=-updatedAt"
             "&where=%s&include=cover,gameFile",
             cfg->lc, ewhere);

    ps_http q;
    if (ps_http_do("GET", qurl, NULL, 0, NULL, hdr, &q, err, errlen) != 0)
        return -1;

    logf_("gamesave HTTP %d: %.*s", q.status, (int)(q.len > 900 ? 900 : (int)q.len),
          q.body ? q.body : "");

    if (q.status != 200) {
        char msg[256];
        snprintf(msg, sizeof(msg), "查询云端存档失败（HTTP %d）", q.status);
        set_err(err, errlen, msg);
        ps_http_free(&q);
        return -1;
    }

    char furl[2048] = "";
    if (ps_json_get(q.body, "url", furl, sizeof(furl)) != 0 || !furl[0]) {
        /* 登录成功但账号还没有云端存档：不算失败。把 user id 带回去，
           用户点上传时直接用 POST 新建一条 _GameSave（与 Python 版一致）。 */
        if (meta) {
            meta->save_object_id[0] = 0;
            meta->n_save_ids = 0;
            meta->summary_b64[0] = 0;
            meta->updated_at[0] = 0;
        }
        ps_http_free(&q);
        return 1;
    }

    {
        /* 每个记录对象里都有一个 gameFile，据此统计记录条数 */
        int cnt = 0;
        const char *scan = q.body;
        while (cnt < 99 && (scan = strstr(scan, "\"gameFile\"")) != NULL) {
            cnt++;
            scan += 10;
        }
        logf_("gamesave 记录数 = %d", cnt);
    }

    if (meta) {
        /* 必须取 results[0] 的第一层字段：gameFile 里也有 objectId，
           用递归搜索会拿到 _File 的 id，PUT _GameSave 就会 404 */
        ps_json_get_direct(q.body, "objectId", meta->save_object_id, sizeof(meta->save_object_id));
        meta->n_save_ids = 1;
        strncpy(meta->save_object_ids[0], meta->save_object_id,
                sizeof(meta->save_object_ids[0]) - 1);
        ps_json_get_direct(q.body, "summary", meta->summary_b64, sizeof(meta->summary_b64));
        ps_json_get_direct(q.body, "updatedAt", meta->updated_at, sizeof(meta->updated_at));
    }
    ps_http_free(&q);

    ps_http f;
    if (ps_http_do("GET", furl, NULL, 0, NULL, NULL, &f, err, errlen) != 0)
        return -1;
    if (f.status != 200 || f.len < 32) {
        char msg[256];
        snprintf(msg, sizeof(msg), "下载存档失败（HTTP %d，%d 字节）", f.status, (int)f.len);
        set_err(err, errlen, msg);
        ps_http_free(&f);
        return -1;
    }

    unsigned char *buf = (unsigned char *)malloc(f.len);
    if (!buf) {
        set_err(err, errlen, "内存不足");
        ps_http_free(&f);
        return -1;
    }
    memcpy(buf, f.body, f.len);
    *data = buf;
    *len = f.len;
    ps_http_free(&f);
    return 0;
}

/* ------------------------------------------------------------------ */
/* 上传                                                               */
/* ------------------------------------------------------------------ */

int ps_cloud_upload(const char *session, int intl, const ps_cloud_meta *meta,
                    const unsigned char *data, size_t len,
                    const char *summary_b64, char *err, int errlen,
                    char *out_url, int urlcap,
                    char *out_save_id, int idcap)
{
    if (out_url && urlcap > 0) out_url[0] = 0;
    if (out_save_id && idcap > 0) out_save_id[0] = 0;
    const tap_cfg *cfg = &CFG[intl ? 1 : 0];
    int creating = meta && !meta->save_object_id[0];
    logf_("upload begin: save=%s user=%s intl=%d size=%d create=%d",
          meta ? meta->save_object_id : "(null)",
          meta ? meta->user_object_id : "(null)", intl, (int)len, creating);
    if (!meta || !meta->user_object_id[0]) {
        set_err(err, errlen, "缺少云端账号信息，请先登录");
        return -1;
    }

    uint8_t md5v[16];
    char md5hex[33];
    ps_md5(data, len, md5v);
    ps_md5_hex(data, len, md5hex);

    size_t tokcap = len + 4096;
    char *tokbody = (char *)malloc(tokcap);
    if (!tokbody) { set_err(err, errlen, "内存不足"); return -1; }
    snprintf(tokbody, tokcap,
             "{\"name\":\".save\",\"__type\":\"File\","
             "\"ACL\":{\"%s\":{\"read\":true,\"write\":true}},"
             "\"prefix\":\"gamesaves\","
             "\"metaData\":{\"_checksum\":\"%s\",\"prefix\":\"gamesaves\",\"size\":%d}}",
             meta->user_object_id, md5hex, (int)len);

    char sign[160];
    lc_sign(cfg, sign, sizeof(sign));
    char hdr[400];
    snprintf(hdr, sizeof(hdr), "X-LC-Id: %s\r\nX-LC-Sign: %s\r\nX-LC-Session: %s",
             cfg->client_id, sign, session);

    char url[256];
    snprintf(url, sizeof(url), "%s/1.1/fileTokens", cfg->lc);

    ps_http tr;
    if (ps_http_do("POST", url, tokbody, strlen(tokbody), "application/json",
                   hdr, &tr, err, errlen) != 0) {
        free(tokbody);
        return -1;
    }
    free(tokbody);

    logf_("fileTokens HTTP %d: %.*s", tr.status, (int)(tr.len > 600 ? 600 : (int)tr.len),
          tr.body ? tr.body : "");

    if (tr.status != 200 && tr.status != 201) {
        char msg[300];
        snprintf(msg, sizeof(msg), "申请上传凭证失败（HTTP %d）", tr.status);
        set_err(err, errlen, msg);
        ps_http_free(&tr);
        return -1;
    }

    char bucket[128] = "", key[512] = "", uptoken[2048] = "", upload_url[512] = "";
    char file_obj[64] = "", file_url[1024] = "";
    ps_json_get(tr.body, "url", file_url, sizeof(file_url));
    ps_json_get(tr.body, "bucket", bucket, sizeof(bucket));
    ps_json_get(tr.body, "key", key, sizeof(key));
    ps_json_get(tr.body, "token", uptoken, sizeof(uptoken));
    ps_json_get(tr.body, "upload_url", upload_url, sizeof(upload_url));
    ps_json_get(tr.body, "objectId", file_obj, sizeof(file_obj));
    ps_http_free(&tr);

    if (!bucket[0] || !key[0] || !uptoken[0] || !upload_url[0] || !file_obj[0]) {
        set_err(err, errlen, "上传凭证字段缺失");
        return -1;
    }

    /* 2) 创建分片上传 */
    char key_b64[1024];
    ps_base64_encode((const uint8_t *)key, strlen(key), key_b64, sizeof(key_b64));
    char ekey[1400], ebucket[256];
    ps_url_encode(key_b64, ekey, sizeof(ekey));
    ps_url_encode(bucket, ebucket, sizeof(ebucket));

    size_t ub = strlen(upload_url);
    while (ub > 0 && upload_url[ub - 1] == '/') upload_url[--ub] = 0;

    char obj[2600];
    snprintf(obj, sizeof(obj), "%s/buckets/%s/objects/%s", upload_url, ebucket, ekey);

    char upauth[2200];
    snprintf(upauth, sizeof(upauth), "Authorization: UpToken %s", uptoken);

    char uurl[2800];
    snprintf(uurl, sizeof(uurl), "%s/uploads", obj);

    ps_http cr;
    if (ps_http_do("POST", uurl, "", 0, "application/octet-stream",
                   upauth, &cr, err, errlen) != 0)
        return -1;
    if (cr.status != 200) {
        char msg[300];
        snprintf(msg, sizeof(msg), "创建上传任务失败（HTTP %d）", cr.status);
        set_err(err, errlen, msg);
        ps_http_free(&cr);
        return -1;
    }
    char upload_id[256] = "";
    ps_json_get(cr.body, "uploadId", upload_id, sizeof(upload_id));
    ps_http_free(&cr);
    if (!upload_id[0]) {
        set_err(err, errlen, "上传任务 ID 缺失");
        return -1;
    }

    /* 3) 上传数据块 */
    char purl[3000];
    snprintf(purl, sizeof(purl), "%s/uploads/%s/1", obj, upload_id);

    ps_http pr;
    if (ps_http_do("PUT", purl, data, len, "application/octet-stream",
                   upauth, &pr, err, errlen) != 0)
        return -1;
    if (pr.status != 200) {
        char msg[300];
        snprintf(msg, sizeof(msg), "上传数据失败（HTTP %d）", pr.status);
        set_err(err, errlen, msg);
        ps_http_free(&pr);
        return -1;
    }
    char etag[128] = "";
    ps_json_get(pr.body, "etag", etag, sizeof(etag));
    ps_http_free(&pr);

    /* 4) 完成分片 */
    char parts[512];
    snprintf(parts, sizeof(parts), "{\"parts\":[{\"partNumber\":1,\"etag\":\"%s\"}]}", etag);

    char furl2[3000];
    snprintf(furl2, sizeof(furl2), "%s/uploads/%s", obj, upload_id);

    ps_http fr;
    if (ps_http_do("POST", furl2, parts, strlen(parts), "application/json",
                   upauth, &fr, err, errlen) != 0)
        return -1;
    if (fr.status != 200) {
        char msg[300];
        snprintf(msg, sizeof(msg), "完成上传失败（HTTP %d）", fr.status);
        set_err(err, errlen, msg);
        ps_http_free(&fr);
        return -1;
    }
    ps_http_free(&fr);

    /* 5) 通知 LeanCloud */
    char keyhex[1100];
    int hi = 0;
    for (const char *p = key; *p && hi < 1098; p++) {
        uint8_t b = (uint8_t)*p;
        static const char hx[] = "0123456789ABCDEF";
        keyhex[hi++] = hx[b >> 4];
        keyhex[hi++] = hx[b & 15];
    }
    keyhex[hi] = 0;

    char cb[1300];
    snprintf(cb, sizeof(cb), "{\"result\":true,\"token\":\"%s\"}", keyhex);

    char curl[256];
    snprintf(curl, sizeof(curl), "%s/1.1/fileCallback", cfg->lc);

    ps_http cbr;
    if (ps_http_do("POST", curl, cb, strlen(cb), "application/json",
                   hdr, &cbr, err, errlen) != 0)
        return -1;
    logf_("fileCallback HTTP %d: %.*s", cbr.status,
          (int)(cbr.len > 300 ? 300 : (int)cbr.len), cbr.body ? cbr.body : "");
    ps_http_free(&cbr);

    /* 6) 更新 _GameSave */
    char now[64];
    {
        time_t t = time(NULL);
        struct tm tmv;
        gmtime_s(&tmv, &t);
        strftime(now, sizeof(now), "%Y-%m-%dT%H:%M:%S.000Z", &tmv);
    }

    const char *sum = summary_b64 ? summary_b64 : meta->summary_b64;
    size_t pcap = strlen(sum) + 4096;
    char *pbody = (char *)malloc(pcap);
    if (!pbody) { set_err(err, errlen, "内存不足"); return -1; }

    snprintf(pbody, pcap,
             "{\"summary\":\"%s\",\"modifiedAt\":{\"__type\":\"Date\",\"iso\":\"%s\"},"
             "\"gameFile\":{\"__type\":\"Pointer\",\"className\":\"_File\",\"objectId\":\"%s\"},"
             "\"ACL\":{\"%s\":{\"read\":true,\"write\":true}},"
             "\"user\":{\"__type\":\"Pointer\",\"className\":\"_User\",\"objectId\":\"%s\"}}",
             sum[0] ? sum : "",
             now, file_obj,
             meta->user_object_id, meta->user_object_id);

    char surl[256];
    ps_http sr;
    char new_id[64] = "";
    int ok = 0;

    if (!creating) {
        /* 已有记录：PUT 更新 */
        snprintf(surl, sizeof(surl), "%s/1.1/classes/_GameSave/%s",
                 cfg->lc, meta->save_object_id);
        logf_("upload PUT body: %.*s", (int)(strlen(pbody) > 400 ? 400 : strlen(pbody)), pbody);

        int rc = ps_http_do("PUT", surl, pbody, strlen(pbody), "application/json",
                            hdr, &sr, err, errlen);
        free(pbody);
        if (rc != 0) return -1;

        logf_("upload PUT HTTP %d: %.*s", sr.status, (int)(sr.len > 400 ? 400 : (int)sr.len),
              sr.body ? sr.body : "");

        ok = (sr.status == 200);
        if (!ok) {
            char msg[300];
            snprintf(msg, sizeof(msg), "更新云存档记录失败（HTTP %d）", sr.status);
            set_err(err, errlen, msg);
        }
        ps_http_free(&sr);
    } else {
        /* 云端没有记录：POST 新建一条。字段与 PUT 完全一致（同 Python 版 cloud.upload） */
        snprintf(surl, sizeof(surl), "%s/1.1/classes/_GameSave", cfg->lc);
        logf_("upload POST body: %.*s", (int)(strlen(pbody) > 400 ? 400 : strlen(pbody)), pbody);

        int rc = ps_http_do("POST", surl, pbody, strlen(pbody), "application/json",
                            hdr, &sr, err, errlen);
        free(pbody);
        if (rc != 0) return -1;

        logf_("upload POST HTTP %d: %.*s", sr.status, (int)(sr.len > 400 ? 400 : (int)sr.len),
              sr.body ? sr.body : "");

        ok = (sr.status == 200 || sr.status == 201);
        if (!ok) {
            char msg[300];
            snprintf(msg, sizeof(msg), "新建云存档记录失败（HTTP %d）", sr.status);
            set_err(err, errlen, msg);
        } else {
            ps_json_get(sr.body, "objectId", new_id, sizeof(new_id));
            if (!new_id[0]) {
                ok = 0;
                set_err(err, errlen, "新建云存档记录失败：响应里没有 objectId");
            }
        }
        ps_http_free(&sr);
    }

    /* 7) 回读校验：把刚上传的文件下载回来比 MD5。
       指针这时候已经切过去了，校验失败说明云端可能是坏档，必须报错让用户重传，
       不能假装成功（Python 版 cloud.upload() 有同样的检查）。 */
    if (ok && file_url[0]) {
        ps_http vr;
        if (ps_http_do("GET", file_url, NULL, 0, NULL, hdr, &vr, err, errlen) != 0) {
            ok = 0;
        } else {
            if (vr.status != 200) {
                char msg[300];
                snprintf(msg, sizeof(msg), "回读校验失败：下载新文件返回 HTTP %d", vr.status);
                set_err(err, errlen, msg);
                ok = 0;
            } else {
                char back[33];
                ps_md5_hex((const uint8_t *)vr.body, vr.len, back);
                if (vr.len != len || strcmp(back, md5hex) != 0) {
                    char msg[300];
                    snprintf(msg, sizeof(msg),
                             "回读校验失败：云端 %d 字节 / 本地 %d 字节，MD5 不一致",
                             (int)vr.len, (int)len);
                    set_err(err, errlen, msg);
                    ok = 0;
                } else {
                    logf_("upload verify OK: %d bytes md5=%s", (int)len, md5hex);
                }
            }
            ps_http_free(&vr);
        }
    } else if (ok) {
        logf_("upload verify skipped: 服务端未返回文件 URL");
    }

    if (ok && out_url && urlcap > 0 && file_url[0]) {
        strncpy(out_url, file_url, (size_t)urlcap - 1);
        out_url[urlcap - 1] = 0;
    }
    if (ok && creating && out_save_id && idcap > 0) {
        strncpy(out_save_id, new_id, (size_t)idcap - 1);
        out_save_id[idcap - 1] = 0;
    }
    return ok ? 0 : -1;
}
