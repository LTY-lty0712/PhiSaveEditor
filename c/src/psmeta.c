/* psmeta.c - 曲目查找与 RKS 计算 */
#include "psmeta.h"

#include <stdlib.h>
#include <string.h>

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
    char key[256];
    ps_meta_normalize(name, key, sizeof(key));
    for (int i = 0; i < PS_SONG_COUNT; i++) {
        if (strcmp(PS_SONGS[i].id, key) == 0) return &PS_SONGS[i];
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
