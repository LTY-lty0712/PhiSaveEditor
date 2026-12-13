#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "pssave.h"
int main(int argc, char **argv) {
    ps_save *s = ps_save_open_file(argv[1]);
    if (!s) { printf("open fail\n"); return 1; }
    int before = 0;
    for (int i = 0; i < s->keys.nkeys; i++) if (s->keys.keys[i].type & 2) before++;
    printf("songs 位已置: %d / %d\n", before, s->keys.nkeys);

    for (int i = 0; i < s->keys.nkeys; i++) {
        ps_key *k = &s->keys.keys[i];
        if (!(k->type & 2)) {
            k->type |= 2;
            int need = 0;
            for (int b = 0; b < 5; b++) if ((k->type >> b) & 1) need++;
            if (k->nflags < need) {
                uint8_t *nf = realloc(k->flags, (size_t)need);
                for (int j = k->nflags; j < need; j++) nf[j] = 1;
                k->flags = nf; k->nflags = need;
            }
        }
    }
    if (ps_save_write_file(s, argv[2]) != 0) { printf("write fail\n"); return 1; }
    ps_save_free(s);

    ps_save *t = ps_save_open_file(argv[2]);
    int after = 0;
    for (int i = 0; i < t->keys.nkeys; i++) if (t->keys.keys[i].type & 2) after++;
    printf("写回后 songs 位已置: %d / %d\n", after, t->keys.nkeys);
    printf("结果: %s\n", after == t->keys.nkeys ? "全部置位 OK" : "未全部置位");
    /* 抽查第一个 Key 的 flags 数与 type 位数的关系 */
    for (int i = 0; i < 3; i++) {
        ps_key *k = &t->keys.keys[i];
        int ones = 0;
        for (int b = 0; b < 5; b++) if ((k->type >> b) & 1) ones++;
        printf("  %-34s type=%d flags=%d %s\n", k->name, ones, k->nflags,
               ones == k->nflags ? "ok" : "MISMATCH");
    }
    ps_save_free(t);
    return 0;
}
