/* psmeta.h - 曲目元数据与 RKS 计算 */
#ifndef PSMETA_H
#define PSMETA_H

#include <stddef.h>
#include "pssave.h"

typedef struct {
    const char *id;
    const char *name;
    const char *composer;
    float diff[4];      /* EZ HD IN AT，-1 表示该难度不存在 */
} ps_song;

extern const ps_song PS_SONGS[];
extern const int PS_SONG_COUNT;

/* 去掉存档里的 ".0" 后缀 */
void ps_meta_normalize(const char *name, char *out, size_t outlen);

/* 按 id 查找（会先 normalize），找不到返回 NULL */
const ps_song *ps_meta_find(const char *name);

/* 某首曲子某难度的定数，未找到返回 -1 */
float ps_meta_constant(const char *name, int diff_index);

/* 单谱 RKS：const * ((acc-55)/45)^2，acc < 70 记 0 */
float ps_meta_song_rks(float acc, float constant);

/* 整份成绩的 RKS：Φ + Best19，除以 20 */
float ps_meta_compute_rks(const ps_recdata *rec);

typedef struct {
    int charts;
    int phi;
    int fc;
    int ap;
} ps_stats;

void ps_meta_stats(const ps_recdata *rec, ps_stats *out);

#endif
