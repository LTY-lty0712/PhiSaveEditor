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

/* ------------------------------------------------------------------ */
/* 曲库缓存（与 Python 版共用 ~/.phisave/songs.csv）                   */
/* ------------------------------------------------------------------ */

typedef struct {
    int from_cache;         /* 1 = 用的是导入的缓存，0 = 内置表 */
    int rows;               /* 当前生效的曲目数 */
    char path[1024];        /* 缓存文件路径（UTF-8） */
    char url[512];          /* 上次导入的来源 */
    long long installed_at; /* 上次导入的 Unix 时间，0 表示未知 */
} ps_meta_status;

/* 重新加载：有缓存就用缓存（路径同 Python 版：$PHISAVE_HOME 或 ~/.phisave）。
   缓存读坏了或一首都没解析出来时退回内置表，不会让程序起不来。
   返回 1 表示用上了缓存。 */
int ps_meta_reload(void);

/* 当前生效的曲目数 / 是否来自缓存 */
int ps_meta_count(void);
int ps_meta_from_cache(void);

/* 当前生效曲库的第 i 首（0 <= i < ps_meta_count()），越界返回 NULL */
const ps_song *ps_meta_at(int i);

/* 按 id 查当前曲库下标（会先 normalize），找不到返回 -1 */
int ps_meta_index(const char *name);

/* 当前状态，给界面显示用 */
void ps_meta_get_status(ps_meta_status *st);

/* 导入一份新的 songs.csv。url 可以是 http(s)://、file:// 或本地路径。
   输入可以是 songs.csv，也可以是 phi-plugin 的 info.csv（TSV，自动转列）。
   整份校验通过才写缓存（缺列 / 定数非数字 / id 重复 / 条数过少都拒绝）。
   成功返回导入的曲目数，失败返回 -1 并把原因写进 err。 */
int ps_meta_install(const char *url, char *err, int errlen);

/* 自动获取最新曲库：按内置候选来源（jsDelivr / GitHub raw / fastly）依次尝试，
   第一个成功的装上并返回曲目数；全部失败返回 -1，err 里带每个来源的失败原因。
   环境变量 PHISAVE_META_SOURCES（分号分隔）可覆盖候选列表（测试 / 镜像用）。 */
int ps_meta_install_latest(char *err, int errlen);

/* 删除缓存退回内置表。1 = 删掉了东西，0 = 本来就没有，-1 = 失败 */
int ps_meta_reset(char *err, int errlen);

/* 只解析校验文本、不碰磁盘（测试用）。成功返回 0，曲目写进 *out / *outn，
   调用方负责用 ps_meta_free_songs() 释放。 */
int ps_meta_parse_csv(const char *text, size_t len, ps_song **out, int *outn,
                      char *err, int errlen);

/* 释放 ps_meta_parse_csv() 返回的数组 */
void ps_meta_free_songs(ps_song *arr, int n);

#endif
