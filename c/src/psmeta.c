/* psmeta.c - 曲目查找、RKS 计算与曲库缓存 */
#include "psmeta.h"
#include "pshttp.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>
#include <windows.h>

/* ------------------------------------------------------------------ */
/* 当前生效的曲库：默认是编译进去的 PS_SONGS，导入过缓存就换成缓存      */
/* ------------------------------------------------------------------ */

static ps_song *g_dyn;          /* 缓存解析出来的数组（owned） */
static int g_dyn_count;
static const ps_song *g_songs;  /* 延迟初始化，见 meta_ensure() */
static int g_count = -1;        /* < 0 表示还没初始化 */
static int g_from_cache;
static char g_cache_url[512];
static long long g_installed_at;

/* PS_SONG_COUNT 是 const int 对象，不能用作静态初始化器，所以第一次用时再赋值 */
static void meta_ensure(void)
{
    if (g_count < 0) {
        g_songs = PS_SONGS;
        g_count = PS_SONG_COUNT;
    }
}

void ps_meta_normalize(const char *name, char *out, size_t outlen)
{
    if (!name) name = "";
    size_t n = strlen(name);
    if (n >= 2 && name[n - 2] == '.' && name[n - 1] == '0') n -= 2;
    if (n >= outlen) n = outlen - 1;
    memcpy(out, name, n);
    out[n] = 0;
}

const ps_song *ps_meta_find(const char *name)
{
    meta_ensure();
    char key[256];
    ps_meta_normalize(name, key, sizeof(key));
    for (int i = 0; i < g_count; i++) {
        if (strcmp(g_songs[i].id, key) == 0) return &g_songs[i];
    }
    return NULL;
}

float ps_meta_constant(const char *name, int diff_index)
{
    if (diff_index < 0 || diff_index > 3) return -1.0f;
    const ps_song *s = ps_meta_find(name);
    if (!s) return -1.0f;
    float v = s->diff[diff_index];
    return v < 0 ? -1.0f : v;
}

float ps_meta_song_rks(float acc, float constant)
{
    if (constant < 0) return 0.0f;
    if (acc < 70.0f) return 0.0f;
    float ratio = (acc - 55.0f) / 45.0f;
    return constant * ratio * ratio;
}

static int cmp_desc(const void *a, const void *b)
{
    float x = *(const float *)a, y = *(const float *)b;
    if (x < y) return 1;
    if (x > y) return -1;
    return 0;
}

float ps_meta_compute_rks(const ps_recdata *rec)
{
    if (!rec || rec->nrecords <= 0) return 0.0f;

    int cap = rec->nrecords * PS_NDIFF;
    float *vals = (float *)malloc(sizeof(float) * (size_t)cap);
    if (!vals) return 0.0f;

    int n = 0;
    float phi_best = 0.0f;
    for (int i = 0; i < rec->nrecords; i++) {
        const ps_record *r = &rec->records[i];
        for (int k = 0; k < PS_NDIFF; k++) {
            if (!r->lv[k].present) continue;
            if (k == 4) continue;              /* Legacy 不计入 RKS */
            float c = ps_meta_constant(r->name, k);
            if (c < 0) continue;
            float acc = r->lv[k].acc;
            float v = ps_meta_song_rks(acc, c);
            vals[n++] = v;
            if (acc >= 100.0f && v > phi_best) phi_best = v;
        }
    }

    if (n == 0) { free(vals); return 0.0f; }
    qsort(vals, (size_t)n, sizeof(float), cmp_desc);

    int top = n < 19 ? n : 19;
    float sum = 0.0f;
    for (int i = 0; i < top; i++) sum += vals[i];
    free(vals);

    return (phi_best + sum) / 20.0f;
}

void ps_meta_stats(const ps_recdata *rec, ps_stats *out)
{
    memset(out, 0, sizeof(*out));
    if (!rec) return;
    for (int i = 0; i < rec->nrecords; i++) {
        const ps_record *r = &rec->records[i];
        for (int k = 0; k < PS_NDIFF; k++) {
            if (!r->lv[k].present) continue;
            out->charts++;
            float acc = r->lv[k].acc;
            int is_fc = (r->fc >> k) & 1;
            if (acc >= 100.0f) out->phi++;
            if (is_fc) {
                out->fc++;
                if (acc >= 100.0f) out->ap++;
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* 曲库缓存                                                           */
/* ------------------------------------------------------------------ */

/* 与 phisave/metaupdate.py 的常量保持一致 */
#define PS_META_MAX_BYTES  (2 * 1024 * 1024)
#define PS_META_MIN_ROWS   50
#define PS_META_FIELD_MAX  512
#define PS_META_MAX_FIELDS 16
#define PS_META_TIMEOUT_MS 20000

static void set_err(char *err, int errlen, const char *fmt, ...)
{
    if (!err || errlen <= 0) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, (size_t)errlen, fmt, ap);
    va_end(ap);
    err[errlen - 1] = 0;
}

static void utf8_to_wide(const char *s, wchar_t *out, int cap)
{
    if (cap <= 0) return;
    if (!s) s = "";
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, out, cap);
    if (n <= 0) out[0] = 0;
}

static void wide_to_utf8(const wchar_t *w, char *out, int cap)
{
    if (cap <= 0) return;
    if (!w) w = L"";
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, out, cap, NULL, NULL);
    if (n <= 0) out[0] = 0;
}

static char *dup_str(const char *s)
{
    size_t n = strlen(s ? s : "");
    char *p = (char *)malloc(n + 1);
    if (p) {
        if (s) memcpy(p, s, n + 1);
        else p[0] = 0;
    }
    return p;
}

void ps_meta_free_songs(ps_song *arr, int n)
{
    if (!arr) return;
    for (int i = 0; i < n; i++) {
        free((void *)arr[i].id);
        free((void *)arr[i].name);
        free((void *)arr[i].composer);
    }
    free(arr);
}

/* 缓存目录：$PHISAVE_HOME 优先，否则 %USERPROFILE%\.phisave（与 Python 版一致） */
static int meta_home(wchar_t *out, int cap)
{
    if (cap <= 0) return 0;
    wchar_t env[2048];
    DWORD n = GetEnvironmentVariableW(L"PHISAVE_HOME", env, 2048);
    if (n > 0 && n < 2048) {
        wcsncpy(out, env, (size_t)cap - 1);
        out[cap - 1] = 0;
        return 1;
    }
    n = GetEnvironmentVariableW(L"USERPROFILE", env, 2048);
    if (n == 0 || n >= 2048) return 0;
    while (n > 0 && (env[n - 1] == L'\\' || env[n - 1] == L'/')) env[--n] = 0;
    _snwprintf(out, (size_t)cap, L"%s\\.phisave", env);
    out[cap - 1] = 0;
    return 1;
}

static int meta_paths(wchar_t *csv, wchar_t *json, int cap)
{
    wchar_t home[2048];
    if (!meta_home(home, 2048)) return 0;
    _snwprintf(csv, (size_t)cap, L"%s\\songs.csv", home);
    csv[cap - 1] = 0;
    if (json) {
        _snwprintf(json, (size_t)cap, L"%s\\songs.json", home);
        json[cap - 1] = 0;
    }
    return 1;
}

/* 逐级建目录；已存在算成功 */
static int ensure_dir(const wchar_t *path)
{
    wchar_t tmp[2048];
    wcsncpy(tmp, path, 2047);
    tmp[2047] = 0;
    size_t n = wcslen(tmp);
    while (n > 0 && (tmp[n - 1] == L'\\' || tmp[n - 1] == L'/')) tmp[--n] = 0;
    if (n == 0) return 0;
    for (wchar_t *p = tmp; *p; p++) {
        if (*p != L'\\' && *p != L'/') continue;
        if (p == tmp) continue;
        wchar_t save = *p;
        *p = 0;
        /* "C:" 这种盘符不能当目录建 */
        if (!(wcslen(tmp) == 2 && tmp[1] == L':')) CreateDirectoryW(tmp, NULL);
        *p = save;
    }
    if (CreateDirectoryW(tmp, NULL)) return 1;
    return GetLastError() == ERROR_ALREADY_EXISTS ? 1 : 0;
}

/* 读整个文件；超过上限、不存在或读失败返回 NULL（err 可为 NULL） */
static char *read_file_w(const wchar_t *path, size_t *out_len, char *err, int errlen)
{
    FILE *f = _wfopen(path, L"rb");
    if (!f) {
        set_err(err, errlen, "文件不存在或无法读取：%ls", path);
        return NULL;
    }
    size_t cap = 65536, len = 0;
    char *buf = (char *)malloc(cap);
    if (!buf) {
        fclose(f);
        set_err(err, errlen, "内存不足");
        return NULL;
    }
    for (;;) {
        if (len + 1 >= cap) {
            if (cap > PS_META_MAX_BYTES) break;
            size_t nc = cap * 2;
            if (nc > PS_META_MAX_BYTES + 1) nc = PS_META_MAX_BYTES + 1;
            char *nb = (char *)realloc(buf, nc);
            if (!nb) {
                free(buf);
                fclose(f);
                set_err(err, errlen, "内存不足");
                return NULL;
            }
            buf = nb;
            cap = nc;
        }
        size_t got = fread(buf + len, 1, cap - len - 1, f);
        len += got;
        if (got == 0) break;
    }
    fclose(f);
    if (len > PS_META_MAX_BYTES) {
        free(buf);
        set_err(err, errlen, "文件超过 %d KB，不像是曲库表", PS_META_MAX_BYTES / 1024);
        return NULL;
    }
    buf[len] = 0;
    if (out_len) *out_len = len;
    return buf;
}

/* ------------------------------------------------------------------ */
/* CSV 解析与校验（规则与 metaupdate.validate 一致）                   */
/* ------------------------------------------------------------------ */

typedef struct {
    const char *p;
    const char *end;
} ps_csv;

static void trim_inplace(char *s)
{
    char *a = s;
    while (*a == ' ' || *a == '\t') a++;
    if (a != s) memmove(s, a, strlen(a) + 1);
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = 0;
}

/* 自动获取最新曲库的候选来源：Catrong/phi-plugin 的 info.csv（TSV，导入时自动转列）。
   与 phisave/metaupdate.py 的 LATEST_SOURCES 保持一致。
   环境变量 PHISAVE_META_SOURCES（分号分隔）可覆盖（测试 / 镜像用）。 */
static const char *const PS_META_SOURCES[] = {
    "https://cdn.jsdelivr.net/gh/Catrong/phi-plugin@main/resources/info/info.csv",
    "https://raw.githubusercontent.com/Catrong/phi-plugin/main/resources/info/info.csv",
    "https://fastly.jsdelivr.net/gh/Catrong/phi-plugin@main/resources/info/info.csv",
};

static int latest_sources(const char **out, int max)
{
    if (!out || max <= 0) return 0;
    wchar_t wenv[4096];
    DWORD n = GetEnvironmentVariableW(L"PHISAVE_META_SOURCES", wenv, 4096);
    if (n > 0 && n < 4096) {
        static char buf[4096];
        wide_to_utf8(wenv, buf, (int)sizeof(buf));
        int cnt = 0;
        char *p = buf;
        while (*p && cnt < max) {
            char *semi = strchr(p, ';');
            if (semi) *semi = 0;
            trim_inplace(p);
            if (*p) out[cnt++] = p;
            if (!semi) break;
            p = semi + 1;
        }
        if (cnt > 0) return cnt;
    }
    int cnt = 0;
    int total = (int)(sizeof(PS_META_SOURCES) / sizeof(PS_META_SOURCES[0]));
    for (int i = 0; i < total && cnt < max; i++) out[cnt++] = PS_META_SOURCES[i];
    return cnt;
}

/* 读一行 CSV（支持引号字段、"" 转义、字段内逗号与换行）。
   1 = 读到一行，0 = EOF，-1 = 字段太多或字段超长。 */
static int csv_row(ps_csv *c, char fields[][PS_META_FIELD_MAX], int maxf, int *nf)
{
    int fi = 0, oi = 0, quoted = 0, any = 0;
    fields[0][0] = 0;
    for (;;) {
        if (c->p >= c->end) {
            if (!any && fi == 0 && oi == 0) return 0;
            fields[fi][oi] = 0;
            *nf = fi + 1;
            return 1;
        }
        char ch = *c->p++;
        if (quoted) {
            if (ch == '"') {
                if (c->p < c->end && *c->p == '"') {
                    if (oi < PS_META_FIELD_MAX - 1) fields[fi][oi++] = '"';
                    c->p++;
                } else {
                    quoted = 0;
                }
            } else if (oi < PS_META_FIELD_MAX - 1) {
                fields[fi][oi++] = ch;
            }
            any = 1;
        } else if (ch == '"' && oi == 0) {
            quoted = 1;
            any = 1;
        } else if (ch == ',') {
            fields[fi][oi] = 0;
            if (fi + 1 >= maxf) return -1;
            fi++;
            oi = 0;
            fields[fi][0] = 0;
            any = 1;
        } else if (ch == '\r' || ch == '\n') {
            if (ch == '\r' && c->p < c->end && *c->p == '\n') c->p++;
            fields[fi][oi] = 0;
            *nf = fi + 1;
            return 1;
        } else {
            if (oi < PS_META_FIELD_MAX - 1) fields[fi][oi++] = ch;
            any = 1;
        }
    }
}

/* 空串算“该难度不存在”（-1）；非空必须是完整数字 */
static int parse_num(const char *s, float *out)
{
    if (!s || !*s) { *out = -1.0f; return 1; }
    char *end = NULL;
    double v = strtod(s, &end);
    if (end == s) return 0;
    while (*end == ' ' || *end == '\t') end++;
    if (*end) return 0;
    *out = (float)v;
    return 1;
}

/* ------------------------------------------------------------------ */
/* phi-plugin info.csv（TSV）→ songs.csv 列格式                        */
/* ------------------------------------------------------------------ */

/* 表头是否 phi-plugin 的 info.csv：TSV，列里有 id / song / EZ / HD / IN */
static int is_phi_tsv(const char *text, size_t len)
{
    size_t i = 0;
    if (len >= 3 && (unsigned char)text[0] == 0xEF &&
        (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF) i = 3;
    if (i >= len) return 0;
    const char *line = text + i;
    size_t ll = 0;
    while (i + ll < len && line[ll] != '\n' && line[ll] != '\r') ll++;
    if (ll == 0) return 0;

    int has_tab = 0, has_id = 0, has_song = 0, has_ez = 0, has_hd = 0, has_in = 0;
    size_t p = 0;
    for (;;) {
        size_t q = p;
        while (q < ll && line[q] != '\t') q++;
        if (q < ll) has_tab = 1;
        size_t a = p, b = q;
        while (a < b && (line[a] == ' ' || line[a] == '\t')) a++;
        while (b > a && (line[b - 1] == ' ' || line[b - 1] == '\t')) b--;
        size_t fl = b - a;
        if (fl == 2 && !memcmp(line + a, "id", 2)) has_id = 1;
        else if (fl == 4 && !memcmp(line + a, "song", 4)) has_song = 1;
        else if (fl == 2 && !memcmp(line + a, "EZ", 2)) has_ez = 1;
        else if (fl == 2 && !memcmp(line + a, "HD", 2)) has_hd = 1;
        else if (fl == 2 && !memcmp(line + a, "IN", 2)) has_in = 1;
        if (q >= ll) break;
        p = q + 1;
    }
    return has_tab && has_id && has_song && has_ez && has_hd && has_in;
}

typedef struct {
    char *buf;
    size_t len, cap;
    int oom;
} sbuf;

static void sb_reserve(sbuf *b, size_t extra)
{
    if (b->oom) return;
    if (b->len + extra + 1 <= b->cap) return;
    size_t nc = b->cap ? b->cap : 1024;
    while (nc < b->len + extra + 1) nc *= 2;
    char *nb = (char *)realloc(b->buf, nc);
    if (!nb) { b->oom = 1; return; }
    b->buf = nb;
    b->cap = nc;
}

static void sb_put(sbuf *b, const char *s, size_t n)
{
    sb_reserve(b, n);
    if (b->oom) return;
    memcpy(b->buf + b->len, s, n);
    b->len += n;
}

static void sb_puts(sbuf *b, const char *s)
{
    sb_put(b, s, strlen(s));
}

/* 按 CSV 规则写一个字段：含逗号 / 引号 / 换行就加引号并把 " 写成 "" */
static void sb_csv_field(sbuf *b, const char *s)
{
    int need = 0;
    for (const char *p = s; *p; p++) {
        if (*p == ',' || *p == '"' || *p == '\n' || *p == '\r') { need = 1; break; }
    }
    if (!need) { sb_put(b, s, strlen(s)); return; }
    sb_put(b, "\"", 1);
    for (const char *p = s; *p; p++) {
        if (*p == '"') sb_put(b, "\"\"", 2);
        else sb_put(b, p, 1);
    }
    sb_put(b, "\"", 1);
}

/* 把 phi-plugin 的 info.csv（TSV）转成 songs.csv 的列格式。
   只保留 id / name(song) / composer / illustrator / EZ / HD / IN / AT，空 id 行丢掉。
   成功返回 0，*out 为 malloc 的 CSV 文本（调用方 free）。 */
static int phi_tsv_to_csv(const char *text, size_t len, char **out, size_t *outlen,
                          char *err, int errlen)
{
    if (out) *out = NULL;
    if (outlen) *outlen = 0;
    if (len >= 3 && (unsigned char)text[0] == 0xEF &&
        (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF) {
        text += 3;
        len -= 3;
    }

    char fields[PS_META_MAX_FIELDS][PS_META_FIELD_MAX];
    int c_id = -1, c_name = -1, c_comp = -1, c_ill = -1;
    int c_ez = -1, c_hd = -1, c_in = -1, c_at = -1;

    sbuf b;
    memset(&b, 0, sizeof(b));
    sb_puts(&b, "id,name,composer,illustrator,EZ,HD,IN,AT\n");

    size_t pos = 0;
    int header_done = 0, rows = 0;
    while (pos < len) {
        size_t end = pos;
        while (end < len && text[end] != '\n') end++;
        size_t rlen = end - pos;
        if (rlen > 0 && text[pos + rlen - 1] == '\r') rlen--;
        const char *line = text + pos;
        pos = (end < len) ? end + 1 : len;

        int fi = 0;
        size_t p = 0;
        for (;;) {
            size_t q = p;
            while (q < rlen && line[q] != '\t') q++;
            if (fi < PS_META_MAX_FIELDS) {
                size_t n = q - p;
                if (n >= PS_META_FIELD_MAX) n = PS_META_FIELD_MAX - 1;
                memcpy(fields[fi], line + p, n);
                fields[fi][n] = 0;
                trim_inplace(fields[fi]);
            }
            fi++;
            if (q >= rlen) break;
            p = q + 1;
        }
        int nf = fi < PS_META_MAX_FIELDS ? fi : PS_META_MAX_FIELDS;

        if (!header_done) {
            header_done = 1;
            for (int i = 0; i < nf; i++) {
                if (!strcmp(fields[i], "id")) c_id = i;
                else if (!strcmp(fields[i], "song")) c_name = i;
                else if (!strcmp(fields[i], "composer")) c_comp = i;
                else if (!strcmp(fields[i], "illustrator")) c_ill = i;
                else if (!strcmp(fields[i], "EZ")) c_ez = i;
                else if (!strcmp(fields[i], "HD")) c_hd = i;
                else if (!strcmp(fields[i], "IN")) c_in = i;
                else if (!strcmp(fields[i], "AT")) c_at = i;
            }
            if (c_id < 0 || c_name < 0 || c_ez < 0 || c_hd < 0 || c_in < 0) {
                free(b.buf);
                set_err(err, errlen,
                        "无法识别的曲库格式：既不是 songs.csv，也不是 phi-plugin 的 info.csv");
                return -1;
            }
            continue;
        }

        const char *sid = (c_id < nf) ? fields[c_id] : "";
        if (!sid[0]) continue;
        const char *nm = (c_name < nf && fields[c_name][0]) ? fields[c_name] : sid;
        const char *comp = (c_comp >= 0 && c_comp < nf) ? fields[c_comp] : "";
        const char *ill = (c_ill >= 0 && c_ill < nf) ? fields[c_ill] : "";
        const char *ez = (c_ez < nf) ? fields[c_ez] : "";
        const char *hd = (c_hd < nf) ? fields[c_hd] : "";
        const char *in = (c_in < nf) ? fields[c_in] : "";
        const char *at = (c_at >= 0 && c_at < nf) ? fields[c_at] : "";
        sb_csv_field(&b, sid);  sb_put(&b, ",", 1);
        sb_csv_field(&b, nm);   sb_put(&b, ",", 1);
        sb_csv_field(&b, comp); sb_put(&b, ",", 1);
        sb_csv_field(&b, ill);  sb_put(&b, ",", 1);
        sb_csv_field(&b, ez);   sb_put(&b, ",", 1);
        sb_csv_field(&b, hd);   sb_put(&b, ",", 1);
        sb_csv_field(&b, in);   sb_put(&b, ",", 1);
        sb_csv_field(&b, at);   sb_put(&b, "\n", 1);
        rows++;
        if (b.oom) break;
    }
    if (b.oom || !b.buf) {
        free(b.buf);
        set_err(err, errlen, "内存不足");
        return -1;
    }
    if (rows == 0) {
        free(b.buf);
        set_err(err, errlen, "曲库里一首曲目都没有");
        return -1;
    }
    *out = b.buf;
    if (outlen) *outlen = b.len;
    return 0;
}

int ps_meta_parse_csv(const char *text, size_t len, ps_song **out, int *outn,
                      char *err, int errlen)
{
    if (out) *out = NULL;
    if (outn) *outn = 0;
    if (!text || !out || !outn) {
        set_err(err, errlen, "参数错误");
        return -1;
    }
    /* 去 UTF-8 BOM */
    if (len >= 3 && (unsigned char)text[0] == 0xEF &&
        (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF) {
        text += 3;
        len -= 3;
    }

    ps_csv c = { text, text + len };
    char fields[PS_META_MAX_FIELDS][PS_META_FIELD_MAX];
    int nf = 0;
    int r = csv_row(&c, fields, PS_META_MAX_FIELDS, &nf);
    if (r <= 0) {
        set_err(err, errlen, r < 0 ? "曲库格式错误：表头字段过多或过长" : "曲库是空的");
        return -1;
    }
    for (int i = 0; i < nf; i++) trim_inplace(fields[i]);

    int c_id = -1, c_name = -1, c_comp = -1;
    int c_ez = -1, c_hd = -1, c_in = -1, c_at = -1;
    for (int i = 0; i < nf; i++) {
        if (!strcmp(fields[i], "id")) c_id = i;
        else if (!strcmp(fields[i], "name")) c_name = i;
        else if (!strcmp(fields[i], "composer")) c_comp = i;
        else if (!strcmp(fields[i], "EZ")) c_ez = i;
        else if (!strcmp(fields[i], "HD")) c_hd = i;
        else if (!strcmp(fields[i], "IN")) c_in = i;
        else if (!strcmp(fields[i], "AT")) c_at = i;
    }
    if (c_id < 0 || c_ez < 0 || c_hd < 0 || c_in < 0) {
        char miss[128] = "";
        if (c_id < 0) strcat(miss, "id、");
        if (c_ez < 0) strcat(miss, "EZ、");
        if (c_hd < 0) strcat(miss, "HD、");
        if (c_in < 0) strcat(miss, "IN、");
        size_t n = strlen(miss);
        if (n >= 3) miss[n - 3] = 0;   /* 去掉末尾的 "、" */
        set_err(err, errlen, "缺少必需的列：%s", miss);
        return -1;
    }

    ps_song *arr = NULL;
    int n = 0, cap = 0;
    char bad[512] = "";
    int nbad = 0;

    while ((r = csv_row(&c, fields, PS_META_MAX_FIELDS, &nf)) > 0) {
        for (int i = 0; i < nf; i++) trim_inplace(fields[i]);
        const char *sid = (c_id < nf) ? fields[c_id] : "";
        if (!sid[0]) continue;

        for (int i = 0; i < n; i++) {
            if (!strcmp(arr[i].id, sid)) {
                set_err(err, errlen, "有重复的曲目 id：%s", sid);
                goto fail;
            }
        }

        float d[4] = { -1.0f, -1.0f, -1.0f, -1.0f };
        struct { int col; const char *name; } cols[4] = {
            { c_ez, "EZ" }, { c_hd, "HD" }, { c_in, "IN" }, { c_at, "AT" }
        };
        for (int k = 0; k < 4; k++) {
            const char *v = (cols[k].col >= 0 && cols[k].col < nf) ? fields[cols[k].col] : "";
            if (!parse_num(v, &d[k])) {
                if (nbad < 5) {
                    size_t cur = strlen(bad);
                    snprintf(bad + cur, sizeof(bad) - cur, "%s%s/%s=%s",
                             nbad ? "，" : "", sid, cols[k].name, v);
                }
                nbad++;
            }
        }

        if (n == cap) {
            int nc = cap ? cap * 2 : 64;
            ps_song *na = (ps_song *)realloc(arr, sizeof(ps_song) * (size_t)nc);
            if (!na) {
                set_err(err, errlen, "内存不足");
                goto fail;
            }
            arr = na;
            cap = nc;
        }
        ps_song sg;
        memset(&sg, 0, sizeof(sg));
        const char *nm = (c_name >= 0 && c_name < nf && fields[c_name][0]) ? fields[c_name] : sid;
        const char *cp = (c_comp >= 0 && c_comp < nf) ? fields[c_comp] : "";
        sg.id = dup_str(sid);
        sg.name = dup_str(nm);
        sg.composer = dup_str(cp);
        if (!sg.id || !sg.name || !sg.composer) {
            free((void *)sg.id);
            free((void *)sg.name);
            free((void *)sg.composer);
            set_err(err, errlen, "内存不足");
            goto fail;
        }
        memcpy(sg.diff, d, sizeof(d));
        arr[n++] = sg;
    }

    if (r < 0) {
        set_err(err, errlen, "曲库格式错误：某行字段过多或字段过长");
        goto fail;
    }
    if (nbad > 0) {
        set_err(err, errlen, "定数不是数字：%s", bad);
        goto fail;
    }
    if (n < PS_META_MIN_ROWS) {
        set_err(err, errlen, "只有 %d 首曲目，少于 %d 首，判定为不完整", n, PS_META_MIN_ROWS);
        goto fail;
    }
    *out = arr;
    *outn = n;
    return 0;

fail:
    ps_meta_free_songs(arr, n);
    return -1;
}

/* ------------------------------------------------------------------ */
/* songs.json 元信息（只存来源与时间，坏了不影响曲库）                  */
/* ------------------------------------------------------------------ */

static int json_find_key(const char *json, const char *key, const char **val)
{
    char pat[128];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (!p) return 0;
    p += strlen(pat);
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != ':') return 0;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    *val = p;
    return 1;
}

static int json_str_field(const char *json, const char *key, char *out, int cap)
{
    const char *p = NULL;
    if (!json_find_key(json, key, &p) || *p != '"') return 0;
    p++;
    int o = 0;
    while (*p && *p != '"') {
        char ch = *p++;
        if (ch == '\\' && *p) {
            ch = *p++;
            if (ch == 'n') ch = '\n';
            else if (ch == 't') ch = '\t';
            else if (ch == 'r') ch = '\r';
        }
        if (o < cap - 1) out[o++] = ch;
    }
    if (cap > 0) out[o] = 0;
    return 1;
}

static int json_num_field(const char *json, const char *key, long long *out)
{
    const char *p = NULL;
    if (!json_find_key(json, key, &p)) return 0;
    char *end = NULL;
    long long v = strtoll(p, &end, 10);
    if (end == p) return 0;
    *out = v;
    return 1;
}

static void json_escape(const char *s, char *out, int cap)
{
    int o = 0;
    for (const unsigned char *p = (const unsigned char *)(s ? s : ""); *p; p++) {
        unsigned char ch = *p;
        if (ch == '"' || ch == '\\') {
            if (o + 2 < cap) { out[o++] = '\\'; out[o++] = (char)ch; }
        } else if (ch < 0x20) {
            if (o + 6 < cap) o += snprintf(out + o, (size_t)(cap - o), "\\u%04x", ch);
        } else if (o + 1 < cap) {
            out[o++] = (char)ch;
        }
    }
    if (cap > 0) out[o] = 0;
}

static void write_meta_json(const wchar_t *wjson, const char *source, int rows)
{
    char esrc[2048];
    json_escape(source, esrc, sizeof(esrc));
    FILE *f = _wfopen(wjson, L"wb");
    if (!f) return;
    fprintf(f, "{\n  \"source\": \"%s\",\n  \"installed_at\": %lld,\n  \"rows\": %d\n}\n",
            esrc, (long long)time(NULL), rows);
    fclose(f);
}

/* ------------------------------------------------------------------ */
/* 加载 / 导入 / 回退                                                  */
/* ------------------------------------------------------------------ */

int ps_meta_reload(void)
{
    ps_meta_free_songs(g_dyn, g_dyn_count);
    g_dyn = NULL;
    g_dyn_count = 0;
    g_songs = PS_SONGS;
    g_count = PS_SONG_COUNT;
    g_from_cache = 0;
    g_cache_url[0] = 0;
    g_installed_at = 0;

    wchar_t wcsv[1024], wjson[1024];
    if (!meta_paths(wcsv, wjson, 1024)) return 0;

    size_t len = 0;
    char *text = read_file_w(wcsv, &len, NULL, 0);
    if (!text) return 0;

    ps_song *arr = NULL;
    int n = 0;
    int rc = ps_meta_parse_csv(text, len, &arr, &n, NULL, 0);
    free(text);
    if (rc != 0 || n <= 0) {
        /* 缓存坏了就退回内置表，不要让整个程序起不来 */
        ps_meta_free_songs(arr, n);
        return 0;
    }
    g_dyn = arr;
    g_dyn_count = n;
    g_songs = arr;
    g_count = n;
    g_from_cache = 1;

    size_t jlen = 0;
    char *json = read_file_w(wjson, &jlen, NULL, 0);
    if (json) {
        json_str_field(json, "source", g_cache_url, sizeof(g_cache_url));
        json_num_field(json, "installed_at", &g_installed_at);
        free(json);
    }
    return 1;
}

int ps_meta_count(void)
{
    meta_ensure();
    return g_count;
}

const ps_song *ps_meta_at(int i)
{
    meta_ensure();
    if (i < 0 || i >= g_count) return NULL;
    return &g_songs[i];
}

int ps_meta_index(const char *name)
{
    meta_ensure();
    char key[256];
    ps_meta_normalize(name, key, sizeof(key));
    for (int i = 0; i < g_count; i++) {
        if (strcmp(g_songs[i].id, key) == 0) return i;
    }
    return -1;
}

int ps_meta_from_cache(void)
{
    return g_from_cache;
}

void ps_meta_get_status(ps_meta_status *st)
{
    if (!st) return;
    meta_ensure();
    memset(st, 0, sizeof(*st));
    st->from_cache = g_from_cache;
    st->rows = g_count;
    st->installed_at = g_installed_at;
    snprintf(st->url, sizeof(st->url), "%s", g_cache_url);
    wchar_t wcsv[1024], wjson[1024];
    if (meta_paths(wcsv, wjson, 1024)) wide_to_utf8(wcsv, st->path, sizeof(st->path));
}

int ps_meta_install(const char *url_in, char *err, int errlen)
{
    if (err && errlen > 0) err[0] = 0;

    char url[2048];
    snprintf(url, sizeof(url), "%s", url_in ? url_in : "");
    trim_inplace(url);
    if (!url[0]) {
        set_err(err, errlen, "请填写曲库地址或本地文件路径");
        return -1;
    }

    char *text = NULL;
    size_t len = 0;
    char source[2048];
    snprintf(source, sizeof(source), "%s", url);

    if (strncmp(url, "http://", 7) == 0 || strncmp(url, "https://", 8) == 0) {
        ps_http r;
        char ebuf[256] = "";
        int old_timeout = ps_http_timeout_ms;
        ps_http_timeout_ms = PS_META_TIMEOUT_MS;
        int rc = ps_http_do("GET", url, NULL, 0, NULL, NULL, &r, ebuf, sizeof(ebuf));
        ps_http_timeout_ms = old_timeout;
        if (rc != 0) {
            set_err(err, errlen, "下载失败：%s", ebuf[0] ? ebuf : "网络错误");
            return -1;
        }
        if (r.status != 200) {
            set_err(err, errlen, "下载失败：HTTP %d", r.status);
            ps_http_free(&r);
            return -1;
        }
        if (r.len > PS_META_MAX_BYTES) {
            set_err(err, errlen, "文件超过 %d KB，不像是曲库表", PS_META_MAX_BYTES / 1024);
            ps_http_free(&r);
            return -1;
        }
        text = (char *)malloc(r.len + 1);
        if (!text) {
            ps_http_free(&r);
            set_err(err, errlen, "内存不足");
            return -1;
        }
        memcpy(text, r.body ? r.body : "", r.len);
        text[r.len] = 0;
        len = r.len;
        ps_http_free(&r);
    } else {
        const char *path = url;
        if (strncmp(path, "file://", 7) == 0) {
            path += 7;
            /* file:///C:/... 这种写法去掉开头的斜杠 */
            if (path[0] == '/' && path[1] && path[2] == ':') path++;
        }
        wchar_t wpath[1024];
        utf8_to_wide(path, wpath, 1024);
        text = read_file_w(wpath, &len, err, errlen);
        if (!text) return -1;
        wchar_t wfull[1024];
        DWORD fn = GetFullPathNameW(wpath, 1024, wfull, NULL);
        if (fn > 0 && fn < 1024) wide_to_utf8(wfull, source, sizeof(source));
    }

    /* phi-plugin 的 info.csv 是 TSV，先转成 songs.csv 的列格式 */
    if (is_phi_tsv(text, len)) {
        char *conv = NULL;
        size_t convlen = 0;
        if (phi_tsv_to_csv(text, len, &conv, &convlen, err, errlen) != 0) {
            free(text);
            return -1;
        }
        free(text);
        text = conv;
        len = convlen;
    }

    /* 整份校验，有一行不对就拒绝，不做部分合并 */
    ps_song *arr = NULL;
    int n = 0;
    char perr[512] = "";
    if (ps_meta_parse_csv(text, len, &arr, &n, perr, sizeof(perr)) != 0) {
        free(text);
        set_err(err, errlen, "%s", perr[0] ? perr : "曲库校验失败");
        return -1;
    }

    wchar_t wcsv[1024], wjson[1024];
    if (!meta_paths(wcsv, wjson, 1024)) {
        free(text);
        ps_meta_free_songs(arr, n);
        set_err(err, errlen, "无法定位用户目录");
        return -1;
    }
    wchar_t home[2048];
    if (!meta_home(home, 2048) || !ensure_dir(home)) {
        free(text);
        ps_meta_free_songs(arr, n);
        set_err(err, errlen, "无法创建缓存目录");
        return -1;
    }

    /* 先写 .tmp 再原子替换，写一半失败不会留下坏缓存 */
    wchar_t tmp[1100];
    _snwprintf(tmp, 1100, L"%s.tmp", wcsv);
    tmp[1099] = 0;
    const char *wtext = text;
    size_t wlen = len;
    if (wlen >= 3 && (unsigned char)wtext[0] == 0xEF &&
        (unsigned char)wtext[1] == 0xBB && (unsigned char)wtext[2] == 0xBF) {
        wtext += 3;
        wlen -= 3;
    }
    FILE *f = _wfopen(tmp, L"wb");
    if (!f) {
        free(text);
        ps_meta_free_songs(arr, n);
        set_err(err, errlen, "无法写入缓存文件：%ls", wcsv);
        return -1;
    }
    int wok = (fwrite(wtext, 1, wlen, f) == wlen);
    if (wok && wlen > 0 && wtext[wlen - 1] != '\n') wok = (fputc('\n', f) != EOF);
    fclose(f);
    if (!wok || !MoveFileExW(tmp, wcsv, MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp);
        free(text);
        ps_meta_free_songs(arr, n);
        set_err(err, errlen, "写入缓存文件失败：%ls", wcsv);
        return -1;
    }
    free(text);
    write_meta_json(wjson, source, n);
    ps_meta_free_songs(arr, n);

    if (!ps_meta_reload() || !g_from_cache) {
        set_err(err, errlen, "缓存写入后读取失败");
        return -1;
    }
    return g_count;
}

int ps_meta_install_latest(char *err, int errlen)
{
    if (err && errlen > 0) err[0] = 0;
    const char *list[8];
    int n = latest_sources(list, 8);
    if (n <= 0) {
        set_err(err, errlen, "没有可用的曲库来源");
        return -1;
    }
    char all[1500] = "";
    for (int i = 0; i < n; i++) {
        char e[256] = "";
        int rc = ps_meta_install(list[i], e, sizeof(e));
        if (rc >= 0) return rc;
        size_t cur = strlen(all);
        snprintf(all + cur, sizeof(all) - cur, "%s%s：%s",
                 cur ? "；" : "", list[i], e[0] ? e : "失败");
    }
    set_err(err, errlen, "自动获取失败：%s", all);
    return -1;
}

int ps_meta_reset(char *err, int errlen)
{
    if (err && errlen > 0) err[0] = 0;
    wchar_t wcsv[1024], wjson[1024];
    int removed = 0;
    if (meta_paths(wcsv, wjson, 1024)) {
        if (DeleteFileW(wcsv)) {
            removed = 1;
        } else if (GetLastError() != ERROR_FILE_NOT_FOUND) {
            set_err(err, errlen, "删除缓存失败（错误码 %lu）", GetLastError());
            return -1;
        }
        if (DeleteFileW(wjson)) removed = 1;
    }
    ps_meta_reload();
    return removed;
}
