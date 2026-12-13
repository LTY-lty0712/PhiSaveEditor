/* t_edit.c - 修改字段后导出，供 Python 侧验证 */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "pssave.h"

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "usage: t_edit in.dat out.dat\n"); return 1; }
    ps_save *s = ps_save_open_file(argv[1]);
    if (!s) { fprintf(stderr, "open failed\n"); return 1; }

    /* 做一组可验证的改动 */
    s->progress.money[4] = 9999;
    s->progress.challengeModeRank = 777;
    s->progress.chapter8Passed = 0;
    s->progress.chapter9Phase2Step = 2;
    free(s->user.selfIntro);
    s->user.selfIntro = strdup("C 版写入测试");
    s->settings.musicVolume = 0.25f;

    /* 改一条成绩：第一首 EZ 分数 */
    if (s->rec.nrecords > 0 && s->rec.records[0].lv[0].present) {
        s->rec.records[0].lv[0].score = 123456;
        s->rec.records[0].lv[0].acc = 88.88f;
    }
    /* 改一个 Key 的 flags */
    if (s->keys.nkeys > 0) {
        s->keys.keys[0].type = 0x1F;
        if (s->keys.keys[0].nflags < 5) {
            s->keys.keys[0].flags = realloc(s->keys.keys[0].flags, 5);
            for (int i = s->keys.keys[0].nflags; i < 5; i++) s->keys.keys[0].flags[i] = 1;
            s->keys.keys[0].nflags = 5;
        }
    }

    if (ps_save_write_file(s, argv[2]) != 0) { fprintf(stderr, "write failed\n"); return 2; }
    printf("modified save written: %s\n", argv[2]);
    ps_save_free(s);
    return 0;
}
