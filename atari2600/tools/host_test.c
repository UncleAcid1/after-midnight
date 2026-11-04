/* host test: decode every room with the ARM decoder (compiled for the Mac) */
#include <stdio.h>
#include <string.h>
#include "game.h"
Game G; Hero H; Obj g_obj[MAX_OBJ]; u8 g_nobj;
void mem_set(void *d, int v, unsigned n) { memset(d, v, n); }
void mem_copy(void *d, const void *s, unsigned n) { memcpy(d, s, n); }
int main(void)
{
    static u8 grid[NCELLS], recs[MAX_OBJ][10]; u8 n;
    FILE *f = fopen("build-host/c_rooms.txt", "w");
    for (int m = 0; m < NUM_MANSIONS; m++) {
        for (unsigned i = 0; i < g_mansions[m].count; i++) {
            room_decode(m, i, grid, recs, &n);
            const u8 *r = room_rec(m, i);
            fprintf(f, "%d %d %d %d ", m, i, r[0], r[1]);
            for (int k = 0; k < NCELLS; k++) fputc('A' + grid[k], f);
            fprintf(f, " %d", n);
            for (int k = 0; k < n; k++) { fprintf(f, " "); for (int j = 0; j < 10; j++) fprintf(f, "%02x", recs[k][j]); }
            fputc('\n', f);
        }
    }
    fclose(f);
    printf("ok\n");
    return 0;
}
