/* psdiff.c - 存档改动清单 */
#include "psdiff.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "psmeta.h"

void ps_diff_init(ps_diff *d)
{
    d->lines = NULL;
    d->count = 0;
    d->cap = 0;
}

void ps_diff_free(ps_diff *d)
{
    for (int i = 0; i < d->count; i++) free(d->lines[i]);
    free(d->lines);
    d->lines = NULL;
    d->count = d->cap = 0;
}

void ps_diff_add(ps_diff *d, const char *fmt, ...)
{
    if (d->count >= d->cap) {
        int nc = d->cap ? d->cap * 2 : 32;
        char **nl = (char **)realloc(d->lines, sizeof(char *) * (size_t)nc);
        if (!nl) return;
        d->lines = nl;
        d->cap = nc;
    }
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    size_t n = strlen(buf);
    char *s = (char *)malloc(n + 1);
    if (!s) return;
    memcpy(s, buf, n + 1);
    d->lines[d->count++] = s;
}

static const char *yn(int v) { return v ? "是" : "否"; }

static void diff_int(ps_diff *out, const char *label, int a, int b)
{
    if (a != b) ps_diff_add(out, "%s：%d → %d", label, a, b);
}

static void diff_bool(ps_diff *out, const char *label, int a, int b)
{
    if (a != b) ps_diff_add(out, "%s：%s → %s", label, yn(a), yn(b));
}

static void diff_str(ps_diff *out, const char *label, const char *a, const char *b)
{
    if (!a) a = "";
    if (!b) b = "";
    if (strcmp(a, b) != 0)
        ps_diff_add(out, "%s：「%s」→「%s」", label, a, b);
}

static void diff_float(ps_diff *out, const char *label, float a, float b)
{
    if (a != b) ps_diff_add(out, "%s：%.4f → %.4f", label, (double)a, (double)b);
}

/* ------------------------------------------------------------------ */

int ps_save_diff(ps_save *base, ps_save *cur, ps_diff *out)
{
    if (!base || !cur || !out) return 0;

    /* ---------- gameProgress ---------- */
    ps_progress *p0 = &base->progress, *p1 = &cur->progress;

    diff_bool(out, "首次运行标记", p0->isFirstRun, p1->isFirstRun);
    diff_bool(out, "旧版章节已通关", p0->legacyChapterFinished, p1->legacyChapterFinished);
    diff_str(out, "已通关章节", p0->completed, p1->completed);
    diff_int(out, "课题分", p0->challengeModeRank, p1->challengeModeRank);
    diff_int(out, "单曲解锁位", p0->flagOfSongRecordKey, p1->flagOfSongRecordKey);
    diff_int(out, "Spasmodic 解锁", p0->unlockFlagOfSpasmodic, p1->unlockFlagOfSpasmodic);
    diff_int(out, "Igallta 解锁", p0->unlockFlagOfIgallta, p1->unlockFlagOfIgallta);
    diff_int(out, "Rrhar'il 解锁", p0->unlockFlagOfRharil, p1->unlockFlagOfRharil);

    for (int i = 0; i < 5; i++)
        if (p0->money[i] != p1->money[i]) {
            char lb[64];
            snprintf(lb, sizeof(lb), "货币 %d", i);
            diff_int(out, lb, p0->money[i], p1->money[i]);
        }

    diff_bool(out, "第八章 · 已入场", p0->chapter8UnlockBegin, p1->chapter8UnlockBegin);
    diff_bool(out, "第八章 · 第二阶段", p0->chapter8UnlockSecondPhase, p1->chapter8UnlockSecondPhase);
    diff_bool(out, "第八章 · 已通关", p0->chapter8Passed, p1->chapter8Passed);
    diff_int(out, "第八章 · 曲目解锁位", p0->chapter8SongUnlocked, p1->chapter8SongUnlocked);

    diff_bool(out, "第九章 · 已入场", p0->chapter9UnlockBegin, p1->chapter9UnlockBegin);
    diff_int(out, "第九章 · 曲目解锁位", p0->chapter9SongUnlocked, p1->chapter9SongUnlocked);
    diff_int(out, "第九章 · 生命档位", p0->chapter9SecretChallengeLifeTier,
             p1->chapter9SecretChallengeLifeTier);
    diff_int(out, "第九章 · 选用档位", p0->chapter9SecretChallengeSelectedLifeTier,
             p1->chapter9SecretChallengeSelectedLifeTier);
    diff_str(out, "第九章 · 密码", p0->chapter9SecretPassword, p1->chapter9SecretPassword);

    diff_bool(out, "第九章里层 · 已入场", p0->chapter9Phase2Begin, p1->chapter9Phase2Begin);
    diff_bool(out, "第九章里层 · 已通关", p0->chapter9Phase2Passed, p1->chapter9Phase2Passed);
    diff_bool(out, "第九章里层 · 基础挑战", p0->c9BaselineChallengeReached, p1->c9BaselineChallengeReached);
    diff_int(out, "第九章里层 · 曲目解锁位", p0->chapter9Phase2SongUnlocked, p1->chapter9Phase2SongUnlocked);
    diff_int(out, "第九章里层 · 剧情阶段", p0->chapter9Phase2Step, p1->chapter9Phase2Step);

    /* ---------- gameKey ---------- */
    int type_changed = 0, flag_changed = 0, only_in_cur = 0;
    for (int i = 0; i < cur->keys.nkeys; i++) {
        ps_key *k1 = &cur->keys.keys[i];
        ps_key *k0 = NULL;
        for (int j = 0; j < base->keys.nkeys; j++) {
            if (base->keys.keys[j].name && k1->name &&
                strcmp(base->keys.keys[j].name, k1->name) == 0) {
                k0 = &base->keys.keys[j];
                break;
            }
        }
        if (!k0) { only_in_cur++; continue; }

        if (k0->type != k1->type) type_changed++;
        if (k0->nflags != k1->nflags) {
            flag_changed++;
        } else {
            for (int j = 0; j < k0->nflags; j++)
                if (k0->flags[j] != k1->flags[j]) { flag_changed++; break; }
        }
    }
    if (type_changed)
        ps_diff_add(out, "Key 解锁状态：%d 个 Key 的类型位发生变化", type_changed);
    if (flag_changed)
        ps_diff_add(out, "Key flags：%d 个 Key 的计数发生变化", flag_changed);

    /* ---------- gameRecord ---------- */
    int rec_changed = 0;
    int shown = 0;

    int nmin = base->rec.nrecords < cur->rec.nrecords ? base->rec.nrecords : cur->rec.nrecords;
    for (int i = 0; i < nmin; i++) {
        ps_record *r0 = &base->rec.records[i];
        ps_record *r1 = &cur->rec.records[i];
        if (!r0->name || !r1->name || strcmp(r0->name, r1->name) != 0) continue;

        for (int k = 0; k < PS_NDIFF; k++) {
            int p0 = r0->lv[k].present, p1 = r1->lv[k].present;
            if (!p0 && !p1) continue;
            if (p0 == p1 && r0->lv[k].score == r1->lv[k].score && r0->lv[k].acc == r1->lv[k].acc) continue;
            rec_changed++;
            if (shown < 20) {
                char nm[128];
                strncpy(nm, r1->name, sizeof(nm) - 1);
                nm[sizeof(nm) - 1] = 0;
                size_t L = strlen(nm);
                if (L > 2 && nm[L - 2] == '.' && nm[L - 1] == '0') nm[L - 2] = 0;

                char oldv[64], newv[64];
                if (p0)
                    snprintf(oldv, sizeof(oldv), "%d / %.2f%%", r0->lv[k].score, (double)r0->lv[k].acc);
                else
                    strcpy(oldv, "未游玩");
                if (p1)
                    snprintf(newv, sizeof(newv), "%d / %.2f%%", r1->lv[k].score, (double)r1->lv[k].acc);
                else
                    strcpy(newv, "已清除");

                ps_diff_add(out, "成绩 [%s %s]：%s → %s", nm, PS_DIFF_NAMES[k], oldv, newv);
                shown++;
            }
        }
        if (r0->fc != r1->fc) rec_changed++;
    }

    /* 新增的记录（曲库里之前没玩过的歌）追加在末尾；删除则倒着数 */
    if (cur->rec.nrecords > base->rec.nrecords) {
        for (int i = nmin; i < cur->rec.nrecords; i++) {
            rec_changed++;
            if (shown < 20) {
                char nm[128];
                strncpy(nm, cur->rec.records[i].name ? cur->rec.records[i].name : "?", sizeof(nm) - 1);
                nm[sizeof(nm) - 1] = 0;
                size_t L = strlen(nm);
                if (L > 2 && nm[L - 2] == '.' && nm[L - 1] == '0') nm[L - 2] = 0;

                char detail[256] = "";
                const ps_record *nr = &cur->rec.records[i];
                for (int k = 0; k < PS_NDIFF; k++) {
                    if (!nr->lv[k].present) continue;
                    char part[64];
                    snprintf(part, sizeof(part), "%s%s %d / %.2f%%", detail[0] ? " · " : "",
                             PS_DIFF_NAMES[k], nr->lv[k].score, (double)nr->lv[k].acc);
                    size_t dl = strlen(detail);
                    strncat(detail, part, sizeof(detail) - dl - 1);
                }
                if (detail[0])
                    ps_diff_add(out, "新增成绩记录 [%s]：%s", nm, detail);
                else
                    ps_diff_add(out, "新增成绩记录 [%s]", nm);
                shown++;
            }
        }
    } else if (cur->rec.nrecords < base->rec.nrecords) {
        int removed = base->rec.nrecords - cur->rec.nrecords;
        rec_changed += removed;
        if (shown < 20) {
            ps_diff_add(out, "删除了 %d 条成绩记录", removed);
            shown++;
        }
    }
    if (rec_changed > shown)
        ps_diff_add(out, "…… 另有 %d 条成绩改动未列出", rec_changed - shown);

    /* ---------- settings ---------- */
    ps_settings *s0 = &base->settings, *s1 = &cur->settings;
    diff_bool(out, "和弦支持", s0->chordSupport, s1->chordSupport);
    diff_bool(out, "FC/AP 指示", s0->fcAPIndicator, s1->fcAPIndicator);
    diff_bool(out, "打击音效", s0->enableHitSound, s1->enableHitSound);
    diff_bool(out, "低分辨率", s0->lowResolutionMode, s1->lowResolutionMode);
    diff_str(out, "设备名", s0->deviceName, s1->deviceName);
    diff_float(out, "亮度", s0->bright, s1->bright);
    diff_float(out, "音乐音量", s0->musicVolume, s1->musicVolume);
    diff_float(out, "音效音量", s0->effectVolume, s1->effectVolume);
    diff_float(out, "打击音音量", s0->hitSoundVolume, s1->hitSoundVolume);
    diff_float(out, "音画偏移", s0->soundOffset, s1->soundOffset);
    diff_float(out, "按键缩放", s0->noteScale, s1->noteScale);

    /* ---------- user ---------- */
    ps_user *u0 = &base->user, *u1 = &cur->user;
    diff_bool(out, "显示玩家 ID", u0->showPlayerId, u1->showPlayerId);
    diff_str(out, "签名", u0->selfIntro, u1->selfIntro);
    diff_str(out, "头像", u0->avatar, u1->avatar);
    diff_str(out, "背景", u0->background, u1->background);

    /* ---------- RKS 变化 ---------- */
    float r0 = ps_meta_compute_rks(&base->rec);
    float r1 = ps_meta_compute_rks(&cur->rec);
    if (r0 != r1)
        ps_diff_add(out, "RKS（重算）：%.4f → %.4f", (double)r0, (double)r1);

    return out->count;
}
