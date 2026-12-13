/* pssave.c - 存档数据模型的解析与重建 */
#include "pssave.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "psaes.h"
#include "pscodec.h"
#include "pszip.h"

const char *PS_ENTRY_ORDER[PS_NENTRY] = {
    "gameKey", "gameProgress", "settings", "user", "gameRecord"
};
const char *PS_DIFF_NAMES[PS_NDIFF] = { "EZ", "HD", "IN", "AT", "Legacy" };

#define MAX_VER_KEY 3
#define MAX_VER_PROGRESS 6
#define MAX_VER_RECORD 1
#define MAX_VER_SETTINGS 1
#define MAX_VER_USER 1

/* ------------------------------------------------------------------ */
/* 小工具                                                             */
/* ------------------------------------------------------------------ */

static char *dup_str(const char *s)
{
    if (!s) s = "";
    size_t n = strlen(s);
    char *p = (char *)malloc(n + 1);
    if (p) memcpy(p, s, n + 1);
    return p;
}

static void set_str(char **dst, const char *src)
{
    free(*dst);
    *dst = dup_str(src ? src : "");
}

static void *xmemdup(const void *p, size_t n)
{
    if (!n) return NULL;
    void *q = malloc(n);
    if (q) memcpy(q, p, n);
    return q;
}

/* 把 reader 剩下的字节收进 extra */
static void grab_extra(psreader *r, uint8_t **extra, int *extra_len)
{
    size_t rem = psr_remaining(r);
    if (rem == 0) return;
    uint8_t *p = psr_take(r, rem);
    if (p) {
        *extra = p;
        *extra_len = (int)rem;
    }
}

/* 版本归一到已知范围（用于选择 schema） */
static int norm_ver(int ver, int maxver)
{
    if (ver > maxver) return maxver;
    if (ver < 1) return 1;
    return ver;
}

/* ------------------------------------------------------------------ */
/* gameProgress                                                       */
/* ------------------------------------------------------------------ */

static void parse_progress(ps_progress *p, const uint8_t *plain, size_t len, int ver)
{
    memset(p, 0, sizeof(*p));
    p->version = ver;
    p->completed = dup_str("");
    p->chapter9SecretPassword = dup_str("");

    int v = norm_ver(ver, MAX_VER_PROGRESS);
    psreader r;
    psr_init(&r, plain, len);

    p->isFirstRun = psr_bool(&r);
    p->legacyChapterFinished = psr_bool(&r);
    p->alreadyShowCollectionTip = psr_bool(&r);
    p->alreadyShowAutoUnlockINTip = psr_bool(&r);
    set_str(&p->completed, psr_str(&r, NULL));
    p->songUpdateInfo = psr_u8(&r);
    p->challengeModeRank = psr_u16(&r);
    for (int i = 0; i < 5; i++) p->money[i] = psr_varshort(&r);
    p->unlockFlagOfSpasmodic = psr_u8(&r);
    p->unlockFlagOfIgallta = psr_u8(&r);
    p->unlockFlagOfRharil = psr_u8(&r);
    p->flagOfSongRecordKey = psr_u8(&r);

    if (v >= 2) p->randomVersionUnlocked = psr_u8(&r);

    if (v >= 3) {
        p->chapter8UnlockBegin = psr_bool(&r);
        p->chapter8UnlockSecondPhase = psr_bool(&r);
        p->chapter8Passed = psr_bool(&r);
        p->chapter8SongUnlocked = psr_u8(&r);
    }
    if (v >= 4) p->flagOfSongRecordKeyTakumi = psr_u8(&r);

    if (v >= 5) {
        p->chapter9UnlockBegin = psr_bool(&r);
        p->chapter9SecretChallengePendingLifeUnlock = psr_bool(&r);
        p->chapter9SongUnlocked = psr_u8(&r);
        int b = psr_u8(&r);
        p->chapter9SecretChallengeLifeTier = b & 0x0F;
        p->chapter9SecretChallengeSelectedLifeTier = (b >> 4) & 0x0F;
        set_str(&p->chapter9SecretPassword, psr_str(&r, NULL));
    }
    if (v >= 6) {
        p->chapter9Phase2SongUnlocked = psr_u8(&r);
        p->chapter9Phase2Begin = psr_bool(&r);
        p->chapter9Phase2Passed = psr_bool(&r);
        p->c9BaselineChallengeReached = psr_bool(&r);
        p->chapter9Phase2Step = psr_u8(&r);
    }

    if (!r.err) grab_extra(&r, &p->extra, &p->extra_len);
}

static int build_progress(const ps_progress *p, uint8_t **out, size_t *outlen)
{
    int ver = p->version;
    int v = norm_ver(ver, MAX_VER_PROGRESS);
    if (ver < 1) ver = 1;

    pswriter w;
    psw_init(&w);

    psw_bool(&w, p->isFirstRun);
    psw_bool(&w, p->legacyChapterFinished);
    psw_bool(&w, p->alreadyShowCollectionTip);
    psw_bool(&w, p->alreadyShowAutoUnlockINTip);
    psw_str(&w, p->completed);
    psw_u8(&w, p->songUpdateInfo);
    psw_u16(&w, p->challengeModeRank);
    for (int i = 0; i < 5; i++) psw_varshort(&w, p->money[i]);
    psw_u8(&w, p->unlockFlagOfSpasmodic);
    psw_u8(&w, p->unlockFlagOfIgallta);
    psw_u8(&w, p->unlockFlagOfRharil);
    psw_u8(&w, p->flagOfSongRecordKey);

    if (v >= 2) psw_u8(&w, p->randomVersionUnlocked);
    if (v >= 3) {
        psw_bool(&w, p->chapter8UnlockBegin);
        psw_bool(&w, p->chapter8UnlockSecondPhase);
        psw_bool(&w, p->chapter8Passed);
        psw_u8(&w, p->chapter8SongUnlocked);
    }
    if (v >= 4) psw_u8(&w, p->flagOfSongRecordKeyTakumi);
    if (v >= 5) {
        psw_bool(&w, p->chapter9UnlockBegin);
        psw_bool(&w, p->chapter9SecretChallengePendingLifeUnlock);
        psw_u8(&w, p->chapter9SongUnlocked);
        int b = (p->chapter9SecretChallengeLifeTier & 0x0F)
              | ((p->chapter9SecretChallengeSelectedLifeTier & 0x0F) << 4);
        psw_u8(&w, b);
        psw_str(&w, p->chapter9SecretPassword);
    }
    if (v >= 6) {
        psw_u8(&w, p->chapter9Phase2SongUnlocked);
        psw_bool(&w, p->chapter9Phase2Begin);
        psw_bool(&w, p->chapter9Phase2Passed);
        psw_bool(&w, p->c9BaselineChallengeReached);
        psw_u8(&w, p->chapter9Phase2Step);
    }

    if (p->extra && p->extra_len > 0) psw_raw(&w, p->extra, (size_t)p->extra_len);

    if (w.oom) { psw_free(&w); return -1; }
    uint8_t *body = psw_take(&w, outlen);
    uint8_t *enc = NULL;
    size_t enclen = 0;
    if (psaes_encrypt(body, *outlen, &enc, &enclen) != 0) { free(body); return -1; }
    free(body);

    uint8_t *blob = (uint8_t *)malloc(enclen + 1);
    if (!blob) { free(enc); return -1; }
    blob[0] = (uint8_t)ver;
    memcpy(blob + 1, enc, enclen);
    free(enc);

    *out = blob;
    *outlen = enclen + 1;
    return 0;
}

/* ------------------------------------------------------------------ */
/* gameKey                                                            */
/* ------------------------------------------------------------------ */

static void parse_keydata(ps_keydata *k, const uint8_t *plain, size_t len, int ver)
{
    memset(k, 0, sizeof(*k));
    k->version = ver;

    int v = norm_ver(ver, MAX_VER_KEY);
    psreader r;
    psr_init(&r, plain, len);

    int count = psr_varshort(&r);
    if (count < 0) count = 0;
    if (count > 20000) { r.err = 1; count = 0; }

    k->keys = (ps_key *)calloc((size_t)count ? (size_t)count : 1, sizeof(ps_key));
    k->nkeys = 0;
    if (!k->keys) { r.err = 1; return; }

    for (int i = 0; i < count && !r.err; i++) {
        ps_key *item = &k->keys[i];
        item->name = psr_str(&r, NULL);
        int length = psr_u8(&r);
        size_t start = r.pos;
        item->type = psr_u8(&r) & 0x1F;

        int nflags = length - 1;
        if (nflags < 0) nflags = 0;
        if (nflags > 4096) { r.err = 1; break; }
        if (nflags > 0) {
            item->flags = (uint8_t *)malloc((size_t)nflags);
            if (!item->flags) { r.err = 1; break; }
            for (int j = 0; j < nflags; j++) item->flags[j] = (uint8_t)psr_u8(&r);
            item->nflags = nflags;
        }
        size_t got = r.pos - start;
        if ((size_t)length > got) {
            uint8_t *skip = psr_take(&r, (size_t)length - got);
            free(skip);
        }
        k->nkeys = i + 1;
    }

    if (!r.err) {
        k->lanotaReadKeys = psr_u8(&r);
        if (v >= 2) k->camelliaReadKey = psr_u8(&r);
        if (v >= 3) {
            k->sideStory4BeginReadKey = psr_u8(&r);
            k->oldScoreClearedV390 = psr_u8(&r);
        }
        grab_extra(&r, &k->extra, &k->extra_len);
    }
}

static int build_keydata(const ps_keydata *k, uint8_t **out, size_t *outlen)
{
    int ver = k->version;
    int v = norm_ver(ver, MAX_VER_KEY);
    if (ver < 1) ver = 1;

    pswriter w;
    psw_init(&w);

    psw_varshort(&w, k->nkeys);
    for (int i = 0; i < k->nkeys; i++) {
        const ps_key *item = &k->keys[i];
        psw_str(&w, item->name);
        psw_u8(&w, 1 + item->nflags);
        psw_u8(&w, item->type & 0x1F);
        for (int j = 0; j < item->nflags; j++) psw_u8(&w, item->flags[j]);
    }
    psw_u8(&w, k->lanotaReadKeys);
    if (v >= 2) psw_u8(&w, k->camelliaReadKey);
    if (v >= 3) {
        psw_u8(&w, k->sideStory4BeginReadKey);
        psw_u8(&w, k->oldScoreClearedV390);
    }
    if (k->extra && k->extra_len > 0) psw_raw(&w, k->extra, (size_t)k->extra_len);

    if (w.oom) { psw_free(&w); return -1; }
    uint8_t *body = psw_take(&w, outlen);
    uint8_t *enc = NULL;
    size_t enclen = 0;
    if (psaes_encrypt(body, *outlen, &enc, &enclen) != 0) { free(body); return -1; }
    free(body);

    uint8_t *blob = (uint8_t *)malloc(enclen + 1);
    if (!blob) { free(enc); return -1; }
    blob[0] = (uint8_t)ver;
    memcpy(blob + 1, enc, enclen);
    free(enc);
    *out = blob;
    *outlen = enclen + 1;
    return 0;
}

/* ------------------------------------------------------------------ */
/* gameRecord                                                         */
/* ------------------------------------------------------------------ */

static void parse_recdata(ps_recdata *d, const uint8_t *plain, size_t len, int ver)
{
    memset(d, 0, sizeof(*d));
    d->version = ver;

    psreader r;
    psr_init(&r, plain, len);

    int count = psr_varshort(&r);
    if (count < 0) count = 0;
    if (count > 20000) { r.err = 1; count = 0; }

    d->records = (ps_record *)calloc((size_t)count ? (size_t)count : 1, sizeof(ps_record));
    d->nrecords = 0;
    if (!d->records) { r.err = 1; return; }

    for (int i = 0; i < count && !r.err; i++) {
        ps_record *rec = &d->records[i];
        rec->name = psr_str(&r, NULL);
        int size = psr_u8(&r);
        size_t start = r.pos;

        rec->unlock = psr_u8(&r) & 0x1F;
        rec->fc = psr_u8(&r) & 0x1F;

        for (int k = 0; k < PS_NDIFF; k++) {
            if ((rec->unlock >> k) & 1) {
                rec->lv[k].present = 1;
                rec->lv[k].score = psr_i32(&r);
                rec->lv[k].acc = psr_f32(&r);
            }
        }

        size_t used = r.pos - start;
        if ((size_t)size > used) {
            size_t ex = (size_t)size - used;
            rec->extra = psr_take(&r, ex);
            rec->extra_len = (int)ex;
        } else if ((size_t)size < used) {
            r.err = 1;      /* 长度异常，交给上层原样保留 */
        }
        d->nrecords = i + 1;
    }

    if (!r.err) grab_extra(&r, &d->extra, &d->extra_len);
}

static int build_recdata(const ps_recdata *d, uint8_t **out, size_t *outlen)
{
    int ver = d->version;
    if (ver < 1) ver = 1;

    pswriter w;
    psw_init(&w);

    psw_varshort(&w, d->nrecords);
    for (int i = 0; i < d->nrecords; i++) {
        const ps_record *rec = &d->records[i];
        psw_str(&w, rec->name);

        pswriter body;
        psw_init(&body);

        int unlock = rec->unlock & 0x1F;
        int fc = rec->fc & 0x1F;
        for (int k = 0; k < PS_NDIFF; k++) {
            if (rec->lv[k].present) unlock |= (1 << k);
            else unlock &= ~(1 << k);
        }
        psw_u8(&body, unlock);
        psw_u8(&body, fc);
        for (int k = 0; k < PS_NDIFF; k++) {
            if ((unlock >> k) & 1) {
                psw_i32(&body, rec->lv[k].present ? rec->lv[k].score : 0);
                psw_f32(&body, rec->lv[k].present ? rec->lv[k].acc : 0.0f);
            }
        }

        size_t blen = 0;
        uint8_t *bbuf = psw_take(&body, &blen);
        size_t total = blen + (size_t)rec->extra_len;
        psw_u8(&w, (int)(total > 255 ? 255 : total));
        psw_raw(&w, bbuf, blen);
        if (rec->extra_len > 0 && rec->extra) psw_raw(&w, rec->extra, (size_t)rec->extra_len);
        free(bbuf);
    }
    if (d->extra && d->extra_len > 0) psw_raw(&w, d->extra, (size_t)d->extra_len);

    if (w.oom) { psw_free(&w); return -1; }
    uint8_t *body = psw_take(&w, outlen);
    uint8_t *enc = NULL;
    size_t enclen = 0;
    if (psaes_encrypt(body, *outlen, &enc, &enclen) != 0) { free(body); return -1; }
    free(body);

    uint8_t *blob = (uint8_t *)malloc(enclen + 1);
    if (!blob) { free(enc); return -1; }
    blob[0] = (uint8_t)ver;
    memcpy(blob + 1, enc, enclen);
    free(enc);
    *out = blob;
    *outlen = enclen + 1;
    return 0;
}

/* ------------------------------------------------------------------ */
/* settings                                                           */
/* ------------------------------------------------------------------ */

static void parse_settings(ps_settings *s, const uint8_t *plain, size_t len, int ver)
{
    memset(s, 0, sizeof(*s));
    s->version = ver;
    s->deviceName = dup_str("");

    psreader r;
    psr_init(&r, plain, len);

    s->chordSupport = psr_bool(&r);
    s->fcAPIndicator = psr_bool(&r);
    s->enableHitSound = psr_bool(&r);
    s->lowResolutionMode = psr_bool(&r);
    set_str(&s->deviceName, psr_str(&r, NULL));
    s->bright = psr_f32(&r);
    s->musicVolume = psr_f32(&r);
    s->effectVolume = psr_f32(&r);
    s->hitSoundVolume = psr_f32(&r);
    s->soundOffset = psr_f32(&r);
    s->noteScale = psr_f32(&r);

    if (!r.err) grab_extra(&r, &s->extra, &s->extra_len);
}

static int build_settings(const ps_settings *s, uint8_t **out, size_t *outlen)
{
    int ver = s->version;
    if (ver < 1) ver = 1;

    pswriter w;
    psw_init(&w);

    psw_bool(&w, s->chordSupport);
    psw_bool(&w, s->fcAPIndicator);
    psw_bool(&w, s->enableHitSound);
    psw_bool(&w, s->lowResolutionMode);
    psw_str(&w, s->deviceName);
    psw_f32(&w, s->bright);
    psw_f32(&w, s->musicVolume);
    psw_f32(&w, s->effectVolume);
    psw_f32(&w, s->hitSoundVolume);
    psw_f32(&w, s->soundOffset);
    psw_f32(&w, s->noteScale);
    if (s->extra && s->extra_len > 0) psw_raw(&w, s->extra, (size_t)s->extra_len);

    if (w.oom) { psw_free(&w); return -1; }
    uint8_t *body = psw_take(&w, outlen);
    uint8_t *enc = NULL;
    size_t enclen = 0;
    if (psaes_encrypt(body, *outlen, &enc, &enclen) != 0) { free(body); return -1; }
    free(body);

    uint8_t *blob = (uint8_t *)malloc(enclen + 1);
    if (!blob) { free(enc); return -1; }
    blob[0] = (uint8_t)ver;
    memcpy(blob + 1, enc, enclen);
    free(enc);
    *out = blob;
    *outlen = enclen + 1;
    return 0;
}

/* ------------------------------------------------------------------ */
/* user                                                               */
/* ------------------------------------------------------------------ */

static void parse_user(ps_user *u, const uint8_t *plain, size_t len, int ver)
{
    memset(u, 0, sizeof(*u));
    u->version = ver;
    u->selfIntro = dup_str("");
    u->avatar = dup_str("");
    u->background = dup_str("");

    psreader r;
    psr_init(&r, plain, len);

    u->showPlayerId = psr_bool(&r);
    set_str(&u->selfIntro, psr_str(&r, NULL));
    set_str(&u->avatar, psr_str(&r, NULL));
    set_str(&u->background, psr_str(&r, NULL));

    if (!r.err) grab_extra(&r, &u->extra, &u->extra_len);
}

static int build_user(const ps_user *u, uint8_t **out, size_t *outlen)
{
    int ver = u->version;
    if (ver < 1) ver = 1;

    pswriter w;
    psw_init(&w);

    psw_bool(&w, u->showPlayerId);
    psw_str(&w, u->selfIntro);
    psw_str(&w, u->avatar);
    psw_str(&w, u->background);
    if (u->extra && u->extra_len > 0) psw_raw(&w, u->extra, (size_t)u->extra_len);

    if (w.oom) { psw_free(&w); return -1; }
    uint8_t *body = psw_take(&w, outlen);
    uint8_t *enc = NULL;
    size_t enclen = 0;
    if (psaes_encrypt(body, *outlen, &enc, &enclen) != 0) { free(body); return -1; }
    free(body);

    uint8_t *blob = (uint8_t *)malloc(enclen + 1);
    if (!blob) { free(enc); return -1; }
    blob[0] = (uint8_t)ver;
    memcpy(blob + 1, enc, enclen);
    free(enc);
    *out = blob;
    *outlen = enclen + 1;
    return 0;
}

/* ------------------------------------------------------------------ */
/* 条目调度                                                           */
/* ------------------------------------------------------------------ */

static int decode_entry(int which, const uint8_t *blob, size_t len, ps_save *s, char *err, size_t errlen)
{
    if (len < 2) {
        if (err) snprintf(err, errlen, "%s 长度异常", PS_ENTRY_ORDER[which]);
        return -1;
    }
    int ver = blob[0];
    uint8_t *plain = NULL;
    size_t plen = 0;
    if (psaes_decrypt(blob + 1, len - 1, &plain, &plen) != 0) {
        if (err) snprintf(err, errlen, "%s AES 解密失败（密钥或数据不正确）", PS_ENTRY_ORDER[which]);
        return -1;
    }

    switch (which) {
    case PS_E_GAMEPROGRESS: parse_progress(&s->progress, plain, plen, ver); break;
    case PS_E_GAMEKEY:      parse_keydata(&s->keys, plain, plen, ver); break;
    case PS_E_SETTINGS:     parse_settings(&s->settings, plain, plen, ver); break;
    case PS_E_USER:         parse_user(&s->user, plain, plen, ver); break;
    case PS_E_GAMERECORD:   parse_recdata(&s->rec, plain, plen, ver); break;
    default: break;
    }
    free(plain);
    return 0;
}

int ps_entry_decode(int which, const uint8_t *blob, size_t len, ps_save *s, char *err, size_t errlen)
{
    return decode_entry(which, blob, len, s, err, errlen);
}

int ps_entry_encode(int which, const ps_save *s, uint8_t **out, size_t *outlen)
{
    switch (which) {
    case PS_E_GAMEPROGRESS: return build_progress(&s->progress, out, outlen);
    case PS_E_GAMEKEY:      return build_keydata(&s->keys, out, outlen);
    case PS_E_SETTINGS:     return build_settings(&s->settings, out, outlen);
    case PS_E_USER:         return build_user(&s->user, out, outlen);
    case PS_E_GAMERECORD:   return build_recdata(&s->rec, out, outlen);
    default: return -1;
    }
}

/* ------------------------------------------------------------------ */
/* 打开 / 构建                                                        */
/* ------------------------------------------------------------------ */

static int cmp_entry(const char *name)
{
    for (int i = 0; i < PS_NENTRY; i++)
        if (strcmp(name, PS_ENTRY_ORDER[i]) == 0) return i;
    return -1;
}

static void add_warning(ps_save *s, const char *fmt, ...);

#include <stdarg.h>

static void add_warning(ps_save *s, const char *fmt, ...)
{
    if (s->nwarnings >= 64) return;
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    s->warnings[s->nwarnings++] = dup_str(buf);
}

ps_save *ps_save_open(const uint8_t *data, size_t len, const char *filename)
{
    ps_save *s = (ps_save *)calloc(1, sizeof(ps_save));
    if (!s) return NULL;

    s->original = (uint8_t *)xmemdup(data, len);
    s->original_len = len;
    s->filename = dup_str(filename ? filename : "game_record.dat");
    s->progress.completed = dup_str("");
    s->progress.chapter9SecretPassword = dup_str("");
    s->settings.deviceName = dup_str("");
    s->user.selfIntro = dup_str("");
    s->user.avatar = dup_str("");
    s->user.background = dup_str("");

    ps_zip_entry *ents = NULL;
    int n = 0;
    if (ps_zip_read(data, len, &ents, &n) != 0) {
        add_warning(s, "不是有效的 ZIP 存档。请确认文件是 game_record.dat（云存档），而不是本地缓存。");
        return s;
    }

    int found = 0;
    for (int i = 0; i < n; i++) {
        const char *base = strrchr(ents[i].name, '/');
        base = base ? base + 1 : ents[i].name;
        int which = cmp_entry(base);
        if (which >= 0) {
            found |= (1 << which);
            if (decode_entry(which, ents[i].data, ents[i].size, s, s->raw_err[which],
                             sizeof(s->raw_err[which])) != 0) {
                s->raw_failed[which] = 1;
                s->raw_blob[which] = (uint8_t *)xmemdup(ents[i].data, ents[i].size);
                s->raw_len[which] = ents[i].size;
                add_warning(s, "%s 无法解析，已原样保留（不会修改该条目）", PS_ENTRY_ORDER[which]);
            } else {
                s->raw_err[which][0] = 0;
            }
        } else {
            s->extra_files = (ps_extrafile *)realloc(
                s->extra_files, sizeof(ps_extrafile) * (size_t)(s->nextra + 1));
            if (s->extra_files) {
                s->extra_files[s->nextra].name = dup_str(ents[i].name);
                s->extra_files[s->nextra].data = (uint8_t *)xmemdup(ents[i].data, ents[i].size);
                s->extra_files[s->nextra].size = ents[i].size;
                s->nextra++;
            }
        }
    }
    ps_zip_free(ents, n);

    for (int i = 0; i < PS_NENTRY; i++) {
        if (!(found & (1 << i))) {
            add_warning(s, "存档缺少条目：%s", PS_ENTRY_ORDER[i]);
        }
    }

    /* 未知版本 / 未知尾部字节提示 */
    if (s->progress.version > MAX_VER_PROGRESS && !s->raw_failed[PS_E_GAMEPROGRESS])
        add_warning(s, "gameProgress 版本 %d 高于本工具已知版本，尾部数据将原样保留", s->progress.version);
    if (s->keys.version > MAX_VER_KEY && !s->raw_failed[PS_E_GAMEKEY])
        add_warning(s, "gameKey 版本 %d 高于本工具已知版本，尾部数据将原样保留", s->keys.version);
    if (s->progress.extra_len > 0)
        add_warning(s, "gameProgress 含有未知字段（%d 字节），已保留", s->progress.extra_len);
    if (s->keys.extra_len > 0)
        add_warning(s, "gameKey 含有未知字段（%d 字节），已保留", s->keys.extra_len);
    if (s->rec.extra_len > 0)
        add_warning(s, "gameRecord 含有未知字段（%d 字节），已保留", s->rec.extra_len);

    return s;
}

ps_save *ps_save_open_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return NULL; }
    uint8_t *buf = (uint8_t *)malloc((size_t)n);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, (size_t)n, f);
    fclose(f);
    if (got != (size_t)n) { free(buf); return NULL; }

    const char *base = strrchr(path, '\\');
    if (!base) base = strrchr(path, '/');
    base = base ? base + 1 : path;

    ps_save *s = ps_save_open(buf, got, base);
    free(buf);
    return s;
}

int ps_save_build(const ps_save *s, uint8_t **out, size_t *outlen)
{
    ps_zip_entry ents[PS_NENTRY];
    memset(ents, 0, sizeof(ents));

    for (int i = 0; i < PS_NENTRY; i++) {
        ents[i].name = (char *)PS_ENTRY_ORDER[i];
        if (s->raw_failed[i] && s->raw_blob[i]) {
            ents[i].data = (uint8_t *)xmemdup(s->raw_blob[i], s->raw_len[i]);
            ents[i].size = s->raw_len[i];
        } else {
            uint8_t *blob = NULL;
            size_t blen = 0;
            if (ps_entry_encode(i, s, &blob, &blen) != 0) {
                for (int k = 0; k < i; k++) free(ents[k].data);
                return -1;
            }
            ents[i].data = blob;
            ents[i].size = blen;
        }
    }

    int rc = ps_zip_write(ents, PS_NENTRY, out, outlen);
    for (int i = 0; i < PS_NENTRY; i++) free(ents[i].data);
    return rc;
}

int ps_save_write_file(const ps_save *s, const char *path)
{
    uint8_t *buf = NULL;
    size_t len = 0;
    if (ps_save_build(s, &buf, &len) != 0) return -1;
    FILE *f = fopen(path, "wb");
    if (!f) { free(buf); return -1; }
    size_t wr = fwrite(buf, 1, len, f);
    fclose(f);
    free(buf);
    return wr == len ? 0 : -1;
}

/* ------------------------------------------------------------------ */
/* 释放                                                               */
/* ------------------------------------------------------------------ */

static void free_progress(ps_progress *p)
{
    free(p->completed);
    free(p->chapter9SecretPassword);
    free(p->extra);
}

static void free_keydata(ps_keydata *k)
{
    for (int i = 0; i < k->nkeys; i++) {
        free(k->keys[i].name);
        free(k->keys[i].flags);
    }
    free(k->keys);
    free(k->extra);
}

static void free_recdata(ps_recdata *d)
{
    for (int i = 0; i < d->nrecords; i++) {
        free(d->records[i].name);
        free(d->records[i].extra);
    }
    free(d->records);
    free(d->extra);
}

static void free_settings(ps_settings *s)
{
    free(s->deviceName);
    free(s->extra);
}

static void free_user(ps_user *u)
{
    free(u->selfIntro);
    free(u->avatar);
    free(u->background);
    free(u->extra);
}

void ps_save_free(ps_save *s)
{
    if (!s) return;
    free_progress(&s->progress);
    free_keydata(&s->keys);
    free_recdata(&s->rec);
    free_settings(&s->settings);
    free_user(&s->user);

    for (int i = 0; i < s->nextra; i++) {
        free(s->extra_files[i].name);
        free(s->extra_files[i].data);
    }
    free(s->extra_files);

    for (int i = 0; i < PS_NENTRY; i++) free(s->raw_blob[i]);
    free(s->original);
    free(s->filename);
    for (int i = 0; i < s->nwarnings; i++) free(s->warnings[i]);
    free(s);
}
