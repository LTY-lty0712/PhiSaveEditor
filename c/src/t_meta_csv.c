/* t_meta_csv.c - 曲库 CSV 解析 / 缓存导入回退 自检（不参与 GUI 编译）
   用法：在仓库根目录执行  t_meta_csv.exe [songs.csv 路径]
   会临时把 PHISAVE_HOME 指到 C:\Temp\phisave_meta_test，不碰真实缓存。 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "psmeta.h"

static int g_pass, g_fail;

#define CHECK(cond, msg)                                        \
    do {                                                        \
        if (cond) g_pass++;                                     \
        else { g_fail++; printf("FAIL %d: %s\n", __LINE__, msg); } \
    } while (0)

static char *slurp(const char *path, size_t *outlen)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0) { fclose(f); return NULL; }
    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[got] = 0;
    if (outlen) *outlen = got;
    return buf;
}

static int write_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    size_t n = strlen(text);
    int ok = fwrite(text, 1, n, f) == n;
    fclose(f);
    return ok ? 0 : -1;
}

/* 造一份 n 首的合法曲库；第一首固定叫 TestSong（IN=16.0，名字里带逗号和引号） */
static char *make_csv(int n, int with_bad)
{
    size_t cap = (size_t)n * 120 + 512;
    char *buf = (char *)malloc(cap);
    size_t len = 0;
    len += (size_t)snprintf(buf + len, cap - len,
                            "id,name,composer,EZ,HD,IN,AT\n");
    len += (size_t)snprintf(buf + len, cap - len,
                            "TestSong.Composer,\"Test, Song \"\"X\"\"\",Composer,5.0,11.0,16.0,\n");
    for (int i = 1; i < n; i++) {
        if (with_bad && i == 7) {
            len += (size_t)snprintf(buf + len, cap - len,
                                    "BadNum,Bad,Num,3.0,abc,12.0,\n");
        } else {
            len += (size_t)snprintf(buf + len, cap - len,
                                    "Song%03d,Song %d,Comp,%d.0,%d.5,%d.0,\n",
                                    i, i, 1 + i % 7, 6 + i % 7, 10 + i % 7);
        }
    }
    return buf;
}

/* 造一份 n 首的 phi-plugin info.csv（TSV）：列比 songs.csv 多，名字带尾随空格，
   第一首名字里带逗号和引号，第 0/5/10... 首有 AT */
static char *make_phi_tsv(int n)
{
    size_t cap = (size_t)n * 160 + 512;
    char *buf = (char *)malloc(cap);
    size_t len = 0;
    len += (size_t)snprintf(buf + len, cap - len,
                            "id\tsong\tcomposer\tillustrator\tEZC\tHDC\tINC\tATC\tEZ\tHD\tIN\tAT\n");
    len += (size_t)snprintf(buf + len, cap - len,
                            "PhiSong.Composer\tPhi, \"Song\" \tComp\tIllu\tE1\tH1\tI1\tA1\t4.5\t9.5\t14.7\t\n");
    for (int i = 1; i < n; i++) {
        len += (size_t)snprintf(buf + len, cap - len,
                                "Phi%03d\tPhi %d \tC%d\tI%d\tE%d\tH%d\tI%d\tA%d\t%d.0\t%d.5\t%d.0\t%s\n",
                                i, i, i, i, i, i, i, i,
                                1 + i % 7, 6 + i % 7, 10 + i % 7,
                                (i % 5 == 0) ? "17.4" : "");
    }
    return buf;
}

int main(int argc, char **argv)
{
    const char *csv = argc > 1 ? argv[1] : "phisave/data/songs.csv";
    const wchar_t *home = L"C:\\Temp\\phisave_meta_test";
    SetEnvironmentVariableW(L"PHISAVE_HOME", home);

    /* 清掉上次残留的缓存 */
    DeleteFileW(L"C:\\Temp\\phisave_meta_test\\songs.csv");
    DeleteFileW(L"C:\\Temp\\phisave_meta_test\\songs.json");
    DeleteFileW(L"C:\\Temp\\phisave_meta_test\\songs.csv.tmp");

    /* 1) 解析内置 songs.csv（含引号字段、逗号、"" 转义） */
    size_t len = 0;
    char *text = slurp(csv, &len);
    CHECK(text != NULL, "读不到 songs.csv");
    if (!text) return 1;

    ps_song *arr = NULL;
    int n = 0;
    char err[512] = "";
    CHECK(ps_meta_parse_csv(text, len, &arr, &n, err, sizeof(err)) == 0, err);
    CHECK(n == 332, "内置曲库应为 332 首");
    ps_song *dest = NULL;
    int dn = 0;
    for (int i = 0; i < n; i++) {
        if (!strcmp(arr[i].id, "DESTRUCTION321.Normal1zervsBrokenNerdz")) {
            CHECK(!strcmp(arr[i].name, "DESTRUCTION 3,2,1"), "引号里的逗号应保留在名字里");
        }
        if (!strcmp(arr[i].id, "WhatdoyouwantmorethanaHappyending.Apo11oHALOprogramft安月名莉子大瀬良あい")) {
            CHECK(strstr(arr[i].composer, "\"HALO\"") != NULL, "双引号转义应还原为单个引号");
        }
    }
    ps_meta_free_songs(arr, n);

    /* 2) 各种非法输入都要拒绝 */
    err[0] = 0;
    CHECK(ps_meta_parse_csv("id,name,EZ,HD\nA,B,1,2\n", 22, &dest, &dn, err, sizeof(err)) != 0,
          "缺 IN 列应拒绝");
    CHECK(strstr(err, "缺少必需的列") != NULL, "错误信息应提到缺列");

    char *bad = make_csv(60, 1);
    err[0] = 0;
    CHECK(ps_meta_parse_csv(bad, strlen(bad), &dest, &dn, err, sizeof(err)) != 0,
          "定数不是数字应拒绝");
    CHECK(strstr(err, "定数不是数字") != NULL, "错误信息应提到定数");
    free(bad);

    char *few = make_csv(10, 0);
    err[0] = 0;
    CHECK(ps_meta_parse_csv(few, strlen(few), &dest, &dn, err, sizeof(err)) != 0,
          "条数过少应拒绝");
    CHECK(strstr(err, "少于 50 首") != NULL, "错误信息应提到条数");
    free(few);

    char *dup = (char *)malloc(4096);
    strcpy(dup, "id,name,EZ,HD,IN,AT\n");
    for (int i = 0; i < 50; i++)
        strcat(dup, "Same.0,Same,1,2,3,\n");
    err[0] = 0;
    CHECK(ps_meta_parse_csv(dup, strlen(dup), &dest, &dn, err, sizeof(err)) != 0,
          "重复 id 应拒绝");
    CHECK(strstr(err, "重复的曲目 id") != NULL, "错误信息应提到重复");
    free(dup);

    CHECK(ps_meta_parse_csv("", 0, &dest, &dn, err, sizeof(err)) != 0, "空文件应拒绝");

    /* 3) 内置表在没缓存时生效 */
    CHECK(ps_meta_reload() == 0, "没缓存时应退回内置表");
    CHECK(ps_meta_from_cache() == 0, "from_cache 应为 0");
    CHECK(ps_meta_count() == 332, "内置 332 首");
    CHECK(ps_meta_find("ATHAZA.LeaF.0") != NULL, "内置表能查到 ATHAZA");
    /* 4.2.0 新增的三首（v1.13.0 补进内置表） */
    {
        const ps_song *a1 = ps_meta_find("WrittenLines.Iris.0");
        const ps_song *a2 = ps_meta_find("PierrotFixer.ルゼ.0");
        const ps_song *a3 = ps_meta_find("NeverSayGoodbye.黒魔.0");
        CHECK(a1 && a1->diff[2] > 14.69f && a1->diff[2] < 14.71f, "Written Lines IN 14.7");
        CHECK(a2 && a2->diff[2] > 16.59f && a2->diff[2] < 16.61f, "Pierrot Fixer IN 16.6");
        CHECK(a3 && a3->diff[3] > 17.39f && a3->diff[3] < 17.41f, "Never Say Goodbye AT 17.4");
    }

    /* 4) 从本地文件导入一份自定义曲库 */
    char *custom = make_csv(60, 0);
    const char *custom_path = "C:\\Temp\\phisave_meta_test_custom.csv";
    CHECK(write_file(custom_path, custom) == 0, "写测试 CSV 失败");
    free(custom);

    err[0] = 0;
    int got = ps_meta_install(custom_path, err, sizeof(err));
    CHECK(got == 60, err);
    CHECK(ps_meta_from_cache() == 1, "导入后应来自缓存");
    CHECK(ps_meta_count() == 60, "导入后 60 首");
    const ps_song *ts = ps_meta_find("TestSong.Composer.0");
    CHECK(ts != NULL, "应能查到导入的曲目");
    if (ts) {
        CHECK(!strcmp(ts->name, "Test, Song \"X\""), "带逗号和引号的曲名应原样保留");
        CHECK(ts->diff[2] > 15.99f && ts->diff[2] < 16.01f, "IN 定数应为 16.0");
        CHECK(ts->diff[3] < 0, "空的 AT 应为 -1");
    }
    CHECK(ps_meta_find("ATHAZA.LeaF.0") == NULL, "导入后内置曲目应不再生效");
    CHECK(ps_meta_find("Song007") != NULL, "应能查到第 7 首");

    ps_meta_status st;
    ps_meta_get_status(&st);
    CHECK(st.from_cache == 1 && st.rows == 60, "status 应反映缓存");
    CHECK(st.installed_at > 1600000000LL, "installed_at 应是合理时间戳");
    CHECK(strstr(st.url, "phisave_meta_test_custom.csv") != NULL, "url 应记录来源");

    /* 5) 导入坏文件失败，且不能破坏已有缓存 */
    char *bad2 = make_csv(60, 1);
    write_file("C:\\Temp\\phisave_meta_test_bad.csv", bad2);
    free(bad2);
    err[0] = 0;
    CHECK(ps_meta_install("C:\\Temp\\phisave_meta_test_bad.csv", err, sizeof(err)) < 0,
          "坏曲库应导入失败");
    CHECK(strstr(err, "定数不是数字") != NULL, "失败原因应可读");
    CHECK(ps_meta_count() == 60 && ps_meta_find("TestSong.Composer.0") != NULL,
          "失败的导入不应动到已有缓存");

    /* 6) 不存在的路径 */
    err[0] = 0;
    CHECK(ps_meta_install("C:\\Temp\\no_such_dir_xyz\\nope.csv", err, sizeof(err)) < 0,
          "不存在的文件应失败");
    CHECK(err[0] != 0, "应给出失败原因");

    /* 7) file:// 形式 */
    DeleteFileW(L"C:\\Temp\\phisave_meta_test\\songs.csv");
    ps_meta_reload();
    CHECK(ps_meta_from_cache() == 0, "删掉缓存应退回内置");
    err[0] = 0;
    CHECK(ps_meta_install("file:///C:/Temp/phisave_meta_test_custom.csv", err, sizeof(err)) == 60,
          err);
    CHECK(ps_meta_from_cache() == 1, "file:// 导入后应来自缓存");

    /* 8) reset 退回内置 */
    CHECK(ps_meta_reset(err, sizeof(err)) == 1, "reset 应删掉缓存");
    CHECK(ps_meta_from_cache() == 0, "reset 后应退回内置");
    CHECK(ps_meta_count() == 332, "reset 后 332 首");
    CHECK(ps_meta_find("TestSong.Composer.0") == NULL, "reset 后自定义曲目应消失");
    CHECK(ps_meta_find("ATHAZA.LeaF.0") != NULL, "reset 后内置曲目回来");
    CHECK(ps_meta_reset(err, sizeof(err)) == 0, "再 reset 应返回 0");

    /* 9) 缓存被改坏时自动退回内置表 */
    write_file("C:\\Temp\\phisave_meta_test\\songs.csv", "garbage\nnot a csv\n");
    CHECK(ps_meta_reload() == 0, "坏缓存应被忽略");
    CHECK(ps_meta_from_cache() == 0 && ps_meta_count() == 332, "坏缓存应退回内置表");
    DeleteFileW(L"C:\\Temp\\phisave_meta_test\\songs.csv");

    /* 10) RKS 用动态曲库算：只有 TestSong 一首有定数时 RKS 只来自它 */
    ps_recdata rec;
    memset(&rec, 0, sizeof(rec));
    rec.nrecords = 1;
    rec.records = (ps_record *)calloc(1, sizeof(ps_record));
    rec.records[0].name = (char *)"TestSong.Composer.0";
    rec.records[0].lv[2].present = 1;
    rec.records[0].lv[2].acc = 100.0f;
    rec.records[0].lv[2].score = 1000000;
    float rks_builtin = ps_meta_compute_rks(&rec);
    CHECK(rks_builtin == 0.0f, "内置表里没有 TestSong，RKS 应为 0");
    ps_meta_install(custom_path, err, sizeof(err));
    float rks_custom = ps_meta_compute_rks(&rec);
    /* Φ=16.0，Best19 里只有这一首 16.0 → (16 + 16) / 20 = 1.6 */
    CHECK(rks_custom > 1.599f && rks_custom < 1.601f, "导入后 RKS 应按新定数 16.0 算");
    free(rec.records);
    ps_meta_reset(err, sizeof(err));

    /* 11) phi-plugin 的 info.csv（TSV）也能导入：自动转成 songs.csv 列格式 */
    char *tsv = make_phi_tsv(60);
    const char *tsv_path = "C:\\Temp\\phisave_meta_test_phi.tsv";
    CHECK(write_file(tsv_path, tsv) == 0, "写测试 TSV 失败");
    free(tsv);
    err[0] = 0;
    CHECK(ps_meta_install(tsv_path, err, sizeof(err)) == 60, err);
    CHECK(ps_meta_from_cache() == 1 && ps_meta_count() == 60, "TSV 导入后应来自缓存");
    const ps_song *ps = ps_meta_find("PhiSong.Composer.0");
    CHECK(ps != NULL, "应能查到 TSV 导入的曲目");
    if (ps) {
        CHECK(!strcmp(ps->name, "Phi, \"Song\""), "TSV 曲名里的逗号和引号应保留");
        CHECK(!strcmp(ps->composer, "Comp"), "composer 列应映射");
        CHECK(ps->diff[0] > 4.49f && ps->diff[0] < 4.51f, "TSV EZ 4.5");
        CHECK(ps->diff[2] > 14.69f && ps->diff[2] < 14.71f, "TSV IN 14.7");
        CHECK(ps->diff[3] < 0, "TSV 空 AT 应为 -1");
    }
    const ps_song *ps5 = ps_meta_find("Phi005.0");
    CHECK(ps5 && ps5->diff[3] > 17.39f && ps5->diff[3] < 17.41f, "TSV AT 17.4 应保留");
    {
        size_t clen = 0;
        char *ctext = slurp("C:\\Temp\\phisave_meta_test\\songs.csv", &clen);
        CHECK(ctext && strncmp(ctext, "id,name,composer,illustrator,EZ,HD,IN,AT\n", 41) == 0,
              "缓存应存成 songs.csv 列格式");
        free(ctext);
    }
    ps_meta_reset(err, sizeof(err));

    /* 12) 自动获取最新：按 PHISAVE_META_SOURCES 顺序尝试，第一个成功就用 */
    SetEnvironmentVariableW(L"PHISAVE_META_SOURCES",
        L"C:\\Temp\\phisave_meta_test_bad.csv;C:\\Temp\\phisave_meta_test_phi.tsv");
    err[0] = 0;
    CHECK(ps_meta_install_latest(err, sizeof(err)) == 60, err);
    CHECK(ps_meta_from_cache() == 1 && ps_meta_count() == 60, "自动获取后应来自缓存");
    ps_meta_status st2;
    ps_meta_get_status(&st2);
    CHECK(strstr(st2.url, "phisave_meta_test_phi.tsv") != NULL, "应记录实际成功的来源");
    ps_meta_reset(err, sizeof(err));

    /* 全部来源都失败：报错里要能看到每个来源的原因，且不留下缓存 */
    SetEnvironmentVariableW(L"PHISAVE_META_SOURCES",
        L"C:\\Temp\\no_such_dir_xyz\\a.csv;C:\\Temp\\phisave_meta_test_bad.csv");
    err[0] = 0;
    CHECK(ps_meta_install_latest(err, sizeof(err)) < 0, "全部失败应报错");
    CHECK(strstr(err, "自动获取失败") != NULL, "错误信息应说明自动获取失败");
    CHECK(strstr(err, "a.csv") != NULL && strstr(err, "phisave_meta_test_bad.csv") != NULL,
          "错误信息应列出每个来源");
    CHECK(ps_meta_from_cache() == 0, "自动获取失败不应留下缓存");
    SetEnvironmentVariableW(L"PHISAVE_META_SOURCES", NULL);

    /* 不认识的 TSV 应拒绝 */
    write_file("C:\\Temp\\phisave_meta_test_notlib.tsv", "foo\tbar\tbaz\n1\t2\t3\n");
    err[0] = 0;
    CHECK(ps_meta_install("C:\\Temp\\phisave_meta_test_notlib.tsv", err, sizeof(err)) < 0,
          "无法识别的 TSV 应拒绝");
    CHECK(err[0] != 0, "应给出失败原因");

    DeleteFileW(L"C:\\Temp\\phisave_meta_test_custom.csv");
    DeleteFileW(L"C:\\Temp\\phisave_meta_test_bad.csv");
    DeleteFileW(L"C:\\Temp\\phisave_meta_test_phi.tsv");
    DeleteFileW(L"C:\\Temp\\phisave_meta_test_notlib.tsv");
    DeleteFileW(L"C:\\Temp\\phisave_meta_test\\songs.csv");
    DeleteFileW(L"C:\\Temp\\phisave_meta_test\\songs.json");
    SetEnvironmentVariableW(L"PHISAVE_HOME", NULL);
    free(text);

    printf("meta_csv: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
