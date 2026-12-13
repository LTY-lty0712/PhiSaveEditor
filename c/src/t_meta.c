/* t_meta.c - 曲库与 RKS 自检 */
#include <stdio.h>
#include "pssave.h"
#include "psmeta.h"

int main(int argc, char **argv)
{
    const char *path = (argc > 1) ? argv[1] : "../samples/demo_game_record.dat";
    ps_save *s = ps_save_open_file(path);
    if (!s) return 1;

    printf("songs      %d\n", PS_SONG_COUNT);
    printf("rks        %.6f\n", ps_meta_compute_rks(&s->rec));

    ps_stats st;
    ps_meta_stats(&s->rec, &st);
    printf("charts     %d\n", st.charts);
    printf("phi        %d\n", st.phi);
    printf("fc         %d\n", st.fc);
    printf("ap         %d\n", st.ap);

    /* 抽查几首 */
    const char *probe[] = {"Glaciaxion.SunsetRay.0", "光.姜米條.0", "Spasmodic.姜米條颶風元力上人.0"};
    for (int i = 0; i < 3; i++) {
        char norm[256];
        ps_meta_normalize(probe[i], norm, sizeof(norm));
        const ps_song *sg = ps_meta_find(probe[i]);
        printf("probe      %-34s -> %s | EZ %.1f HD %.1f IN %.1f AT %.1f\n",
               norm, sg ? "found" : "MISS",
               sg ? sg->diff[0] : -1, sg ? sg->diff[1] : -1,
               sg ? sg->diff[2] : -1, sg ? sg->diff[3] : -1);
    }
    ps_save_free(s);
    return 0;
}
