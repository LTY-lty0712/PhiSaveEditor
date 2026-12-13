/* psdiff.h - 对比当前存档与打开时的原始状态，生成改动清单 */
#ifndef PSDIFF_H
#define PSDIFF_H

#include "pssave.h"

typedef struct {
    char **lines;
    int count;
    int cap;
} ps_diff;

void ps_diff_init(ps_diff *d);
void ps_diff_free(ps_diff *d);
void ps_diff_add(ps_diff *d, const char *fmt, ...);

/* 用 base 和 cur 对比，结果写入 out。返回改动条数。 */
int ps_save_diff(ps_save *base, ps_save *cur, ps_diff *out);

#endif
