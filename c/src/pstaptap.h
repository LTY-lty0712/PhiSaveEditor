/* pstaptap.h - TapTap 设备码登录 + LeanCloud 云存档读写（国服/国际服） */
#ifndef PSTAPTAP_H
#define PSTAPTAP_H

#include <stddef.h>

typedef struct {
    char device_code[256];
    char user_code[64];
    char verify_url[512];
    char qr_url[512];
    int interval;
    int expires_in;
    char device_id[64];
    int intl;              /* 0 国服 1 国际服 */
} ps_tap_code;

/* 下载时记录的云端信息，上传时要用 */
#define PS_MAX_SAVES 8

typedef struct {
    char save_object_id[64];              /* 主记录（最新一条） */
    char save_object_ids[PS_MAX_SAVES][64]; /* 全部记录，上传时逐条更新 */
    int  n_save_ids;
    char user_object_id[64];
    char file_object_id[64];
    char summary_b64[1024];    /* 原始 summary（base64） */
    char updated_at[64];
    int  song_count;           /* 下载时云端的曲目数，上传前校验用 */
    int  key_count;            /* 下载时云端的 Key 数 */
} ps_cloud_meta;

/* 打开调试日志（写 cloud_debug.log），传 0 关闭 */
void ps_taptap_set_debug(int on);

/* 申请设备码。成功 0 */
int ps_tap_request_code(ps_tap_code *out, int intl, char *err, int errlen);

/* 轮询一次：0=拿到凭证，1=继续等待，-1=失败 */
int ps_tap_poll_once(const ps_tap_code *c, char *token_json, int cap,
                     char *err, int errlen);

/* 用凭证换 sessionToken */
int ps_tap_session(const char *token_json, int intl,
                   char *session, int cap, char *nick, int nickcap,
                   char *err, int errlen);

/* 下载云存档 */
int ps_cloud_download(const char *session, int intl,
                      unsigned char **data, size_t *len, ps_cloud_meta *meta,
                      char *nick, int nickcap, char *err, int errlen);

/* 上传存档：summary_b64 传 NULL 表示沿用云端原有的 summary */
int ps_cloud_upload(const char *session, int intl, const ps_cloud_meta *meta,
                    const unsigned char *data, size_t len,
                    const char *summary_b64, char *err, int errlen,
                    char *out_url, int urlcap);

#endif
