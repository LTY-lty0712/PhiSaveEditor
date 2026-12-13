/* t_unlock.c - 模拟「解锁全部单曲」，输出 keyList 供与 Python 对比 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "pssave.h"

int main(int argc, char **argv)
{
    ps_save *s = ps_save_open_file(argv[1]);
    if (!s) { fprintf(stderr, "open fail\n"); return 1; }

    int bit = 1;   /* songs */
    for (int i = 0; i < s->keys.nkeys; i++) {
        ps_key *k = &s->keys.keys[i];
        int oldtype = k->type;
        int newtype = oldtype | (1 << bit);
        if (newtype == oldtype) continue;

        uint8_t nf[5];
        int n = 0;
        for (int b = 0; b < 5; b++) {
            if (!((newtype >> b) & 1)) continue;
            if ((oldtype >> b) & 1) {
                int oldidx = 0;
                for (int ob = 0; ob < b; ob++)
                    if ((oldtype >> ob) & 1) oldidx++;
                nf[n++] = (oldidx < k->nflags && k->flags) ? k->flags[oldidx] : 1;
            } else {
                nf[n++] = 1;
            }
        }
        uint8_t *p = (uint8_t *)realloc(k->flags, (size_t)n);
        if (!p) continue;
        memcpy(p, nf, (size_t)n);
        k->flags = p;
        k->nflags = n;
        k->type = newtype;
    }

    for (int i = 0; i < s->keys.nkeys; i++) {
        ps_key *k = &s->keys.keys[i];
        printf("%s|%d|", k->name, k->type);
        for (int j = 0; j < k->nflags; j++) printf("%s%d", j ? "," : "", k->flags[j]);
        printf("\n");
    }
    ps_save_free(s);
    return 0;
}
