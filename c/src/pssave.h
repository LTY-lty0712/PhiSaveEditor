/* pssave.h - Phigros 云存档（game_record.dat）的完整数据模型
 *
 * 与 phisave/model.py 一一对应：
 *   ZIP 内每个条目 = [1 字节版本号] + AES-256-CBC(明文)
 *   bool 位打包 / varshort / nib 半字节合并 / keylist / reclist 的 _extra 保留
 */
#ifndef PSSAVE_H
#define PSSAVE_H

#include <stddef.h>
#include <stdint.h>

#define PS_NDIFF 5
#define PS_NENTRY 5

/* 条目下标 */
enum {
    PS_E_GAMEKEY = 0,
    PS_E_GAMEPROGRESS = 1,
    PS_E_SETTINGS = 2,
    PS_E_USER = 3,
    PS_E_GAMERECORD = 4
};

extern const char *PS_ENTRY_ORDER[PS_NENTRY];
extern const char *PS_DIFF_NAMES[PS_NDIFF];   /* EZ HD IN AT Legacy */

/* ---------------------------- 成绩 ---------------------------- */

typedef struct {
    int present;
    int32_t score;
    float acc;
} ps_level;

typedef struct {
    char *name;
    int unlock;          /* 5 位掩码 */
    int fc;              /* 5 位掩码 */
    ps_level lv[PS_NDIFF];
    uint8_t *extra;      /* 条目尾部的未知字节 */
    int extra_len;
} ps_record;

/* ------------------------- 收藏 / Key ------------------------- */

typedef struct {
    char *name;
    int type;            /* 5 位掩码 */
    uint8_t *flags;
    int nflags;
} ps_key;

typedef struct {
    int version;
    ps_key *keys;
    int nkeys;
    int lanotaReadKeys;              /* 6 位 */
    int camelliaReadKey;
    int sideStory4BeginReadKey;
    int oldScoreClearedV390;
    uint8_t *extra;
    int extra_len;
} ps_keydata;

/* --------------------------- 进度 ---------------------------- */

typedef struct {
    int version;

    /* base */
    int isFirstRun;
    int legacyChapterFinished;
    int alreadyShowCollectionTip;
    int alreadyShowAutoUnlockINTip;
    char *completed;
    int songUpdateInfo;
    int challengeModeRank;
    int money[5];
    int unlockFlagOfSpasmodic;       /* 4 位 */
    int unlockFlagOfIgallta;         /* 4 位 */
    int unlockFlagOfRharil;          /* 4 位 */
    int flagOfSongRecordKey;         /* 8 位 */

    /* v2 */
    int randomVersionUnlocked;       /* 6 位 */

    /* v3 */
    int chapter8UnlockBegin;
    int chapter8UnlockSecondPhase;
    int chapter8Passed;
    int chapter8SongUnlocked;        /* 6 位 */

    /* v4 */
    int flagOfSongRecordKeyTakumi;   /* 3 位 */

    /* v5 */
    int chapter9UnlockBegin;
    int chapter9SecretChallengePendingLifeUnlock;
    int chapter9SongUnlocked;        /* 6 位 */
    int chapter9SecretChallengeLifeTier;
    int chapter9SecretChallengeSelectedLifeTier;
    char *chapter9SecretPassword;

    /* v6 */
    int chapter9Phase2SongUnlocked;  /* 6 位 */
    int chapter9Phase2Begin;
    int chapter9Phase2Passed;
    int c9BaselineChallengeReached;
    int chapter9Phase2Step;

    uint8_t *extra;
    int extra_len;
} ps_progress;

/* --------------------------- 战绩 ---------------------------- */

typedef struct {
    int version;
    ps_record *records;
    int nrecords;
    uint8_t *extra;
    int extra_len;
} ps_recdata;

/* --------------------------- 设置 ---------------------------- */

typedef struct {
    int version;
    int chordSupport;
    int fcAPIndicator;
    int enableHitSound;
    int lowResolutionMode;
    char *deviceName;
    float bright;
    float musicVolume;
    float effectVolume;
    float hitSoundVolume;
    float soundOffset;
    float noteScale;
    uint8_t *extra;
    int extra_len;
} ps_settings;

/* --------------------------- 资料 ---------------------------- */

typedef struct {
    int version;
    int showPlayerId;
    char *selfIntro;
    char *avatar;
    char *background;
    uint8_t *extra;
    int extra_len;
} ps_user;

/* --------------------------- 整个存档 ------------------------ */

typedef struct {
    char *name;
    uint8_t *data;
    size_t size;
} ps_extrafile;

typedef struct {
    ps_progress progress;
    ps_keydata keys;
    ps_recdata rec;
    ps_settings settings;
    ps_user user;

    ps_extrafile *extra_files;
    int nextra;

    /* 解析失败的条目：原样保留，导出时按原字节写回 */
    uint8_t *raw_blob[PS_NENTRY];
    size_t raw_len[PS_NENTRY];
    int raw_failed[PS_NENTRY];
    char raw_err[PS_NENTRY][256];

    uint8_t *original;           /* 打开时的原始字节，用于「原始备份」 */
    size_t original_len;
    char *filename;

    char *warnings[64];
    int nwarnings;
} ps_save;

/* 生命周期 */
ps_save *ps_save_open(const uint8_t *data, size_t len, const char *filename);
ps_save *ps_save_open_file(const char *path);
int ps_save_build(const ps_save *s, uint8_t **out, size_t *outlen);
int ps_save_write_file(const ps_save *s, const char *path);
void ps_save_free(ps_save *s);

/* 单条目编解码（供测试与增量校验） */
int ps_entry_decode(int which, const uint8_t *blob, size_t len, ps_save *s, char *err, size_t errlen);
int ps_entry_encode(int which, const ps_save *s, uint8_t **out, size_t *outlen);

#endif
