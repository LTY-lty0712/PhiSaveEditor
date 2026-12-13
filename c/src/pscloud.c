/* pscloud.c - 重建云端 summary（与 cloud.py 的 rebuild_summary 等价） */
#include "pscloud.h"

#include <stdlib.h>
#include <string.h>

#include "pscodec.h"
#include "pscrypto.h"
#include "psmeta.h"

int ps_build_summary_b64(const char *old_b64, ps_save *s, char *out, int cap)
{
    if (!s || !out || cap < 8) return -1;
    out[0] = 0;

    int save_version = 81;
    int game_version = 0;
    int challenge = 0;
    char avatar[256] = "";
    int counts[4][3] = { {0} };     /* EZ/HD/IN/AT → [总数, FC, Φ] */

    /* 1) 解析旧 summary，保留版本号与头像 */
    if (old_b64 && old_b64[0]) {
        size_t blen = strlen(old_b64);
        uint8_t *raw = (uint8_t *)malloc(blen);
        if (raw) {
            int n = ps_base64_decode(old_b64, raw, (int)blen);
            if (n > 0) {
                psreader r;
                psr_init(&r, raw, (size_t)n);
                save_version = psr_u8(&r);
                challenge = psr_u16(&r);
                (void)psr_f32(&r);
                game_version = psr_varshort(&r);
                char *av = psr_str(&r, NULL);
                if (av) {
                    strncpy(avatar, av, sizeof(avatar) - 1);
                    free(av);
                }
                for (int d = 0; d < 4; d++)
                    for (int k = 0; k < 3; k++) (void)psr_u16(&r);
            }
            free(raw);
        }
    }

    /* 2) 用当前存档重算 */
    float rks = ps_meta_compute_rks(&s->rec);
    if (s->progress.challengeModeRank > 0)
        challenge = s->progress.challengeModeRank;
    if (s->user.avatar && s->user.avatar[0])
        strncpy(avatar, s->user.avatar, sizeof(avatar) - 1);

    for (int i = 0; i < s->rec.nrecords; i++) {
        const ps_record *rec = &s->rec.records[i];
        for (int k = 0; k < 4; k++) {
            if (!rec->lv[k].present) continue;
            counts[k][0]++;
            if ((rec->fc >> k) & 1) counts[k][1]++;
            if (rec->lv[k].acc >= 100.0f) counts[k][2]++;
        }
    }

    /* 3) 重新序列化 */
    pswriter w;
    psw_init(&w);
    psw_u8(&w, save_version);
    psw_u16(&w, challenge);
    psw_f32(&w, rks);
    psw_varshort(&w, game_version);
    psw_str(&w, avatar);
    for (int d = 0; d < 4; d++)
        for (int k = 0; k < 3; k++) psw_u16(&w, counts[d][k]);

    if (w.oom) { psw_free(&w); return -1; }

    size_t blen2 = 0;
    uint8_t *body = psw_take(&w, &blen2);
    int rc = ps_base64_encode(body, blen2, out, cap);
    free(body);
    return (rc > 0) ? 0 : -1;
}
