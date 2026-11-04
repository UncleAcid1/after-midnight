/* room.c - the current room: loading, coins and gems in the grid, and the
 * room's sprites (coins, gems, torches, objects, Jack) for the renderer. */
#include "game.h"
#include "art.h"

Game G;
u8  g_grid[NCELLS];
u8  g_recs[MAX_OBJ][10];
u8  g_nrecs;
u8  g_roomVisited[MAX_ROOMS];
u8  g_roomState[MAX_ROOMS][32];

static int is_coinish(u8 k) { return k == C_COIN50 || k == C_COIN25 || k == C_GEM100 || k == C_GEM200; }

/* coins are numbered in reading order of the decoded grid; taken ones are
 * erased on load, so we count over the original order using the bitmap */
static u8 s_coinIndex[NCELLS];

void room_load(unsigned index)
{
    const u8 *rr = room_rec(G.mansion, index);
    G.roomIndex = (u16)index;
    G.roomRow = rr[0];
    G.roomCol = rr[1];
    G.roomFlags = rr[2];
    room_decode(G.mansion, index, g_grid, g_recs, &g_nrecs);

    int k = 0;
    G.lavaRoom = 0;
    for (int i = 0; i < NCELLS; i++) {
        u8 c = g_grid[i];
        if (c == C_LAVA) G.lavaRoom = 1;
        if (is_coinish(c)) {
            s_coinIndex[i] = (u8)k;
            if (k < 128 && ((g_roomState[index][16 + (k >> 3)] >> (k & 7)) & 1))
                g_grid[i] = C_EMPTY;
            k++;
        }
    }
    if (index < MAX_ROOMS) g_roomVisited[index] = 1;
    objects_create();
    /* closed trap doors are floors in the grid too, so walkers and Jack can use them */
    G.dirty = 1;
}

int coin_index(int r, int c) { return s_coinIndex[r * COLS + c]; }

void coin_take(int r, int c)
{
    int i = r * COLS + c;
    u8 kind = g_grid[i];
    int k = s_coinIndex[i];
    if (!is_coinish(kind)) return;
    g_grid[i] = C_EMPTY;
    if (k < 128) g_roomState[G.roomIndex][16 + (k >> 3)] |= (u8)(1 << (k & 7));
    switch (kind) {
    case C_COIN50: G.score += 50; sfx(SFX_COIN); break;
    case C_COIN25: G.score += 25; sfx(SFX_COIN); break;
    case C_GEM100: G.score += 100; sfx(SFX_GEM); break;
    case C_GEM200: G.score += 200; sfx(SFX_GEM); break;
    }
    G.coinsTaken++;
}

/* ------------------------------------------------------------------ zapper beams (playfield) */

static void set_pf_bit(u8 *b, int col)
{
    int half = col >= 20 ? 3 : 0, c = col % 20;
    if (c < 4) b[half] |= (u8)(0x10 << c);
    else if (c < 12) b[half + 1] |= (u8)(0x80 >> (c - 4));
    else b[half + 2] |= (u8)(0x01 << (c - 12));
}

void beams_pf(int row, int ln, u8 *b)
{
    for (int i = 0; i < g_nobj; i++) {
        Obj *o = &g_obj[i];
        if (!(o->flags & OF_ALIVE) || !o->state) continue;
        if (o->type == OT_ZAPH) {
            int r0 = F2I(o->y) >> 4, c0 = F2I(o->x) >> 4, len = o->p[0];
            if (row != r0 || (ln != 2 && ln != 3)) continue;
            for (int c = c0 + 1; c <= c0 + len; c++)
                if (((c + ln + (G.frame >> 1)) % 3) != 0) set_pf_bit(b, c);
        } else if (o->type == OT_ZAPV) {
            int r0 = F2I(o->y) >> 4, c0 = F2I(o->x) >> 4, len = o->p[0];
            if (row <= r0 || row > r0 + len) continue;
            if (((row * 6 + ln + G.frame) % 3) != 0) set_pf_bit(b, c0);
        }
    }
}

/* ------------------------------------------------------------------ sprites */

static u8 s_coinGfx[12][4], s_coinCol[12][4];
static const u8 kGold[4] = { 0x1E, 0x1C, 0x1A, 0x16 };
static const u8 kSilver[4] = { 0x0E, 0x0C, 0x0A, 0x06 };

static void coins_draw(int dark, int hx, int hy)
{
    int nb = 0;
    for (int r = 0; r < ROWS && nb < 12; r++) {
        const u8 *row = &g_grid[r * COLS];
        int c = 0;
        while (c < COLS && nb < 12) {
            while (c < COLS && row[c] != C_COIN50 && row[c] != C_COIN25) c++;
            if (c >= COLS) break;
            if (dark && (iabs(c * 16 - hx) > 110 || iabs(r * 16 - hy + 20) > 90)) { c++; continue; }
            u8 kind = row[c];
            int c0 = c;
            u8 bits = 0;
            for (int k = 0; k < 8 && c0 + k < COLS; k++) {
                if (row[c0 + k] == kind) { bits |= (u8)(0x80 >> k); c = c0 + k + 1; }
                else if (row[c0 + k] == C_COIN50 || row[c0 + k] == C_COIN25) break;
            }
            const u8 *pal = kind == C_COIN50 ? kGold : kSilver;
            int sparkle = ((G.frame + r * 13 + c0 * 7) & 63) < 4;
            for (int l = 0; l < 4; l++) {
                s_coinGfx[nb][l] = bits;
                s_coinCol[nb][l] = sparkle && l == 1 ? 0x0E : pal[l];
            }
            Spr *s = spr_new(c0 * 4, r * 6 + 1, 4, 20);
            if (s) { s->nusiz = 7; s->ch = 2; s->gfxp = s_coinGfx[nb]; s->colp = s_coinCol[nb]; }
            nb++;
        }
    }
}

static void cells_draw(int dark, int hx, int hy)
{
    for (int r = 0; r < ROWS; r++) {
        for (int c = 0; c < COLS; c++) {
            u8 k = g_grid[r * COLS + c];
            if (k != C_GEM100 && k != C_GEM200 && k != C_TORCH) continue;
            if (dark && k != C_TORCH && (iabs(c * 16 - hx) > 110 || iabs(r * 16 - hy + 20) > 90)) continue;
            if (k == C_TORCH) {
                int art = ((G.frame >> 2) + c) & 1 ? ART_TORCH1 : ART_TORCH2;
                spr_add(c * 4 + 1, r * 6 + 6 - g_art[art].h + 2, art, 0, 5);
            } else {
                int art = k == C_GEM100 ? ART_GEM100 : ART_GEM200;
                spr_add(c * 4 + 2, r * 6 + 2, art, 0, 28);
            }
        }
    }
}

void render_sprites(void)
{
    int dark = (G.roomFlags & RF_DARK) && !G.hasLantern;
    int hx = F2I(H.x), hy = F2I(H.y);
    if (G.mode != MODE_ENTER) hero_draw();
    objects_draw();
    coins_draw(dark, hx, hy);
    cells_draw(dark, hx, hy);
}

void spr_tint_player2(void)
{
    /* Henry: green shirt, blue cap. Uses a recoloured copy of Jack's rows. */
    static u8 col[24];
    Spr *s = spr_last();
    if (!s) return;
    const Art *a = &g_art[s->art];
    for (int i = 0; i < a->h && i < 24; i++) {
        u8 c = a->col[i];
        if ((c & 0xF0) == 0x80) c = (u8)(0xC0 | (c & 0x0F));
        else if ((c & 0xF0) == 0x10) c = (u8)(0x90 | (c & 0x0F));
        col[i] = c;
    }
    s->gfxp = a->gfx;
    s->colp = col;
}
