/* t_save.c - 存档层自检：解析 -> 重建 -> 与原始 blob 逐条目比对 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pssave.h"
#include "pszip.h"

int main(int argc, char **argv)
{
    const char *path = (argc > 1) ? argv[1] : "../samples/demo_game_record.dat";
    ps_save *s = ps_save_open_file(path);
    if (!s) { fprintf(stderr, "cannot open %s\n", path); return 1; }

    printf("== 基本 ==\n");
    printf("file      %s\n", s->filename);
    printf("versions  prog=%d key=%d rec=%d set=%d user=%d\n",
           s->progress.version, s->keys.version, s->rec.version,
           s->settings.version, s->user.version);
    printf("records   %d\n", s->rec.nrecords);
    printf("keys      %d\n", s->keys.nkeys);
    printf("warnings  %d\n", s->nwarnings);
    for (int i = 0; i < s->nwarnings; i++) printf("  ! %s\n", s->warnings[i]);

    printf("\n== 关键字段 ==\n");
    printf("completed            %s\n", s->progress.completed);
    printf("challengeModeRank    %d\n", s->progress.challengeModeRank);
    printf("money                %d %d %d %d %d\n",
           s->progress.money[0], s->progress.money[1], s->progress.money[2],
           s->progress.money[3], s->progress.money[4]);
    printf("ch8 begin/second/pass %d/%d/%d songs=%d\n",
           s->progress.chapter8UnlockBegin, s->progress.chapter8UnlockSecondPhase,
           s->progress.chapter8Passed, s->progress.chapter8SongUnlocked);
    printf("ch9 begin=%d songs=%d tier=%d sel=%d pass=%s\n",
           s->progress.chapter9UnlockBegin, s->progress.chapter9SongUnlocked,
           s->progress.chapter9SecretChallengeLifeTier,
           s->progress.chapter9SecretChallengeSelectedLifeTier,
           s->progress.chapter9SecretPassword);
    printf("ch9p2 begin=%d pass=%d step=%d songs=%d\n",
           s->progress.chapter9Phase2Begin, s->progress.chapter9Phase2Passed,
           s->progress.chapter9Phase2Step, s->progress.chapter9Phase2SongUnlocked);
    printf("settings device      %s\n", s->settings.deviceName);
    printf("settings bright/vol  %.4f %.4f %.4f %.4f off=%.4f scale=%.4f\n",
           s->settings.bright, s->settings.musicVolume, s->settings.effectVolume,
           s->settings.hitSoundVolume, s->settings.soundOffset, s->settings.noteScale);
    printf("user selfIntro       %s\n", s->user.selfIntro);
    printf("user avatar          %s\n", s->user.avatar);
    printf("user background      %s\n", s->user.background);

    printf("\n== 重建比对 ==\n");
    ps_zip_entry *ents = NULL;
    int n = 0;
    if (ps_zip_read(s->original, s->original_len, &ents, &n) != 0) {
        printf("原始 ZIP 读不出来\n");
        ps_save_free(s);
        return 2;
    }

    int all_ok = 1;
    for (int i = 0; i < PS_NENTRY; i++) {
        const char *name = PS_ENTRY_ORDER[i];
        uint8_t *blob = NULL;
        size_t blen = 0;
        if (ps_entry_encode(i, s, &blob, &blen) != 0) {
            printf("  %-13s 构建失败\n", name);
            all_ok = 0;
            continue;
        }
        /* 找原始 */
        const uint8_t *orig = NULL;
        size_t olen = 0;
        for (int k = 0; k < n; k++) {
            const char *base = strrchr(ents[k].name, '/');
            base = base ? base + 1 : ents[k].name;
            if (strcmp(base, name) == 0) { orig = ents[k].data; olen = ents[k].size; break; }
        }
        if (!orig) {
            printf("  %-13s 原始中缺失\n", name);
            all_ok = 0;
            free(blob);
            continue;
        }
        int same = (olen == blen) && (memcmp(orig, blob, blen) == 0);
        printf("  %-13s orig=%zu rebuilt=%zu crc=%08x/%08x %s\n",
               name, olen, blen,
               ps_crc32(orig, olen), ps_crc32(blob, blen),
               same ? "OK" : "差异");
        if (!same) all_ok = 0;
        free(blob);
    }
    ps_zip_free(ents, n);

    printf("\n== 整体重打包 ==\n");
    uint8_t *packed = NULL;
    size_t plen = 0;
    if (ps_save_build(s, &packed, &plen) == 0) {
        printf("  zip %zu bytes\n", plen);
        ps_save *s2 = ps_save_open(packed, plen, "roundtrip.dat");
        if (s2) {
            printf("  二次解析 records=%d keys=%d warnings=%d\n",
                   s2->rec.nrecords, s2->keys.nkeys, s2->nwarnings);
            int stable = (s2->rec.nrecords == s->rec.nrecords)
                      && (s2->keys.nkeys == s->keys.nkeys)
                      && (s2->progress.challengeModeRank == s->progress.challengeModeRank);
            printf("  幂等性 %s\n", stable ? "OK" : "失败");
            if (!stable) all_ok = 0;
            ps_save_free(s2);
        }
        free(packed);
    } else {
        printf("  打包失败\n");
        all_ok = 0;
    }

    printf("\n结论: %s\n", all_ok ? "全部一致" : "存在差异");
    ps_save_free(s);
    return all_ok ? 0 : 3;
}
