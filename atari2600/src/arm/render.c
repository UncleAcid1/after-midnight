/* render.c - builds the display list each frame.
 *
 * Room: 27 rows x 6 lines = 162 lines of kernel routine KG/KGN. Each line has an
 * asymmetric playfield (40 cells of 4 pixels), a playfield colour, a background
 * colour, and two sprite channels (P0, P1). Objects share the channels: each
 * channel drifts sideways with HMOVE between objects, so many objects can be
 * drawn per frame; when they collide the multiplexer rotates who gets drawn
 * (flicker). Below the room: three lines of 12-character text.
 */
#include "game.h"
#include "cdfj.h"
#include "art.h"
#include "kernel_syms.h"

#define ROOM_LINES (ROWS * 6)
#define TEXT_ROWS 3
#define TOTAL_LINES 191

/* line tables in display data */
#define T(n) DDP(DD_LINE_BASE + (n) * 0x100)

/* ------------------------------------------------------------------ text */
u8 g_text[TEXT_ROWS][12];
u8 g_textCol[TEXT_ROWS][2];

/* ------------------------------------------------------------------ playfield cache */
/* per row, per line within the row: 40-bit playfield as 6 register bytes */
static u8 s_pf[ROWS][6][6];
static u8 s_rowHas[ROWS];       /* bit 0 lava, bit 1 front walls */
#define RH_LAVA 1

/* palette per mansion family: playfield hue, background hue */
static const u8 kWallHue[11] = { 0xF0, 0x20, 0x00, 0xE0, 0x90, 0xC0, 0x40, 0x60, 0x50, 0xB0, 0x70 };
static const u8 kBackHue[11] = { 0x00, 0xF0, 0x00, 0x10, 0x80, 0xB0, 0x30, 0x60, 0x50, 0xA0, 0x50 };
/* brightness of each line in a 6-line row: highlight, body, body, body, shade, mortar */
static const u8 kWallLum[6] = { 0x0C, 0x0A, 0x08, 0x08, 0x06, 0x02 };

u8 fadecol(u8 c)
{
    int l;
    if (G.fade >= 7) return 0;
    if (!G.fade) return c;
    l = (c & 0x0E) - G.fade * 2;
    if (l < 0) return (c & 0xF0) ? 0 : 0;
    return (u8)((c & 0xF0) | l);
}

static void set_bit(u8 *b, int col)
{
    /* col 0-39 -> asymmetric register bit */
    int half = col >= 20 ? 3 : 0, c = col % 20;
    if (c < 4)
        b[half + 0] |= (u8)(0x10 << c);
    else if (c < 12)
        b[half + 1] |= (u8)(0x80 >> (c - 4));
    else
        b[half + 2] |= (u8)(0x01 << (c - 12));
}

static int floor_visible(u8 k)
{
    switch (k) {
    case C_WALL: case C_FRONT: case C_CONVL: case C_CONVR: case C_TRAP:
        return 1;
    case C_DISAP: return G.disapMode != 2;
    case C_SABER: return G.saberOn;
    default: return 0;
    }
}

/* playfield bits of cell kind k on line ln (0-5) of a row */
static int cell_lit(u8 k, int ln, int row, int col)
{
    switch (k) {
    case C_WALL: case C_FRONT: case C_TRAP:
        return 1;
    case C_LADDER:
        return ln == 1 || ln == 4;
    case C_VINE:
        return ((ln + row * 6 + (col & 1) * 3) % 4) < 2;
    case C_VINETOP:
        return ln <= 1 || ((ln + col) & 1);
    case C_POLE:
        return 1;
    case C_CONVL: case C_CONVR:
        if (ln == 2 || ln == 3) {
            int ph = (G.frame >> 2) & 3;
            if (G.conveyorsOn) ph = k == C_CONVR ? ph : 3 - ph;
            return ((col + ph) & 3) != 0;
        }
        return ln < 5;
    case C_DISAP:
        if (G.disapMode == 2) return 0;
        if (G.disapMode == 1 || G.disapMode == 3) return ((ln + col + (G.frame >> 1)) & 1);
        return ln < 5;
    case C_GOLD:
        return G.goldOn ? 1 : (ln == 0 || ln == 5);
    case C_SILVER:
        return G.silverOn ? (ln != 2) : (ln == 0 || ln == 5);
    case C_SABER:
        return G.saberOn && (ln == 1 || ln == 2) && ((col + G.frame) % 5);
    case C_WEB:
        return ((ln + col) % 3) == 0;
    default:
        return 0;
    }
}

void room_rebuild_pf(void)
{
    mem_set(s_pf, 0, sizeof s_pf);
    for (int r = 0; r < ROWS; r++) {
        s_rowHas[r] = 0;
        for (int c = 0; c < COLS; c++) {
            u8 k = g_grid[r * COLS + c];
            if (k == C_LAVA) {
                s_rowHas[r] |= RH_LAVA;
                continue;
            }
            for (int ln = 0; ln < 6; ln++)
                if (cell_lit(k, ln, r, c))
                    set_bit(s_pf[r][ln], c);
        }
    }
}

/* ------------------------------------------------------------------ sprites */


#define MAX_SPR 48
static Spr s_spr[MAX_SPR];
static u8 s_nspr;

typedef struct { u8 n; u8 idx[24]; } Chan;
static Chan s_ch[2];

void spr_add(int x, int line, int art, int flip, int prio)
{
    (void)0;
    if (s_nspr >= MAX_SPR) return;
    Spr *s = &s_spr[s_nspr++];
    mem_set(s, 0, sizeof *s);
    s->x = (s16)x;
    s->line = (s16)line;
    s->art = (u8)art;
    s->h = g_art[art].h;
    s->flip = (u8)flip;
    s->prio = (u8)prio;
    s->clipTop = -1000;
}

Spr *spr_last(void) { return s_nspr ? &s_spr[s_nspr - 1] : 0; }

Spr *spr_new(int x, int line, int h, int prio)
{
    if (s_nspr >= MAX_SPR) return 0;
    Spr *s = &s_spr[s_nspr++];
    mem_set(s, 0, sizeof *s);
    s->x = (s16)x; s->line = (s16)line; s->h = (u8)h; s->prio = (u8)prio;
    s->clipTop = -1000;
    return s;
}

u8 g_threadBuf[2][80], g_threadCol[2][80];

static int drift_lines(int dx)
{
    if (dx > 0) return (dx + 7) / 8;
    return (-dx + 6) / 7;
}

/* can s go on channel c? keeps the channel's list sorted by line */
static int chan_fit(int c, Spr *s, int *pos)
{
    Chan *ch = &s_ch[c];
    int top = s->line, bot = s->line + s->h - 1;
    int i = 0;
    while (i < ch->n && s_spr[ch->idx[i]].line < top) i++;
    if (i > 0) {
        Spr *a = &s_spr[ch->idx[i - 1]];
        int gap = top - (a->line + a->h) + 1;
        int need = drift_lines(s->x - a->x) + ((c == 1 && a->nusiz != s->nusiz) ? 1 : 0);
        if (a->line + a->h > top || gap < need + 1) return 0;
    }
    if (i < ch->n) {
        Spr *b = &s_spr[ch->idx[i]];
        int gap = b->line - (bot + 1) + 1;
        int need = drift_lines(b->x - s->x) + ((c == 1 && b->nusiz != s->nusiz) ? 1 : 0);
        if (b->line <= bot || gap < need + 1) return 0;
    }
    *pos = i;
    return 1;
}

static void chan_insert(int c, int pos, u8 si)
{
    Chan *ch = &s_ch[c];
    if (ch->n >= 24) return;
    for (int j = ch->n; j > pos; j--) ch->idx[j] = ch->idx[j - 1];
    ch->idx[pos] = si;
    ch->n++;
}

static void schedule(void)
{
    u8 order[MAX_SPR];
    u8 n = s_nspr;
    s_ch[0].n = s_ch[1].n = 0;
    for (u8 i = 0; i < n; i++) order[i] = i;
    /* sort by priority, rotating ties every frame so crowded rows flicker fairly */
    u32 rot = G.frame;
    for (u8 i = 1; i < n; i++) {
        u8 v = order[i];
        int key = s_spr[v].prio * 64 + (int)((v * 37 + rot * 11) & 63);
        int j = i;
        while (j > 0) {
            u8 w = order[j - 1];
            int kw = s_spr[w].prio * 64 + (int)((w * 37 + rot * 11) & 63);
            if (kw >= key) break;
            order[j] = w;
            j--;
        }
        order[j] = v;
    }
    for (u8 k = 0; k < n; k++) {
        Spr *s = &s_spr[order[k]];
        int pos;
        if (s->line + s->h <= 0 || s->line >= ROOM_LINES) continue;
        if (s->ch != 2 && s->nusiz == 0 && chan_fit(0, s, &pos)) { chan_insert(0, pos, order[k]); continue; }
        if (s->ch != 1 && chan_fit(1, s, &pos)) { chan_insert(1, pos, order[k]); continue; }
    }
}

/* ------------------------------------------------------------------ building */

static u8 s_bk[ROOM_LINES + 1];
static u8 s_nus[ROOM_LINES + 1];     /* nonzero: NUSIZ1 value to set for this line (+1) */

static void emit_channel(int c, u8 *grp, u8 *col, u8 *hm, u8 *xstart)
{
    Chan *ch = &s_ch[c];
    int curx = -1, line = 0;
    u8 curNus = 0;
    mem_set(grp, 0, ROOM_LINES);
    mem_set(col, 0, ROOM_LINES);
    mem_set(hm, 0, ROOM_LINES + 1);
    if (ch->n == 0) { *xstart = 0; return; }
    for (int i = 0; i < ch->n; i++) {
        Spr *s = &s_spr[ch->idx[i]];
        int x = s->x + ((s->nusiz && c == 1) ? -1 : 0);
        if (x < 0) x = 0;
        if (x > 159) x = 159;
        if (curx < 0) {
            *xstart = (u8)x;
            curx = x;
            if (c == 1) { curNus = s->nusiz; s_nus[0] = (u8)(s->nusiz + 1); }
        } else {
            /* drift over the gap [line, s->line] */
            int dx = x - curx;
            for (int l = line; l <= s->line && dx != 0 && l <= ROOM_LINES; l++) {
                int step;
                if (dx > 0) step = dx > 8 ? 8 : dx;     /* right: HM negative */
                else step = dx < -7 ? -7 : dx;          /* left */
                hm[l] = (u8)(((-step) & 0x0F) << 4);
                dx -= step;
                curx += step;
            }
            if (c == 1 && s->nusiz != curNus) {
                /* NUSIZ1 written at the end of a line before the object */
                int l = s->line - 1;
                if (l < line - 1) l = line - 1;
                if (l < 0) l = 0;
                s_nus[l + 1] = (u8)(s->nusiz + 1);
                curNus = s->nusiz;
            }
        }
        const Art *a = &g_art[s->art];
        for (int r = 0; r < s->h; r++) {
            int l = s->line + r;
            if (l < 0 || l >= ROOM_LINES || l < s->clipTop) continue;
            u8 g, cc;
            if (s->gfxp) { g = s->gfxp[r]; cc = s->colp[r]; }
            else if (s->gfx) { g = s->gfx; cc = s->colOverride; }
            else { g = a->gfx[r]; cc = s->colOverride ? s->colOverride : a->col[r]; }
            if (s->flip) g = g_flip[g];
            grp[l] = g;
            col[l] = fadecol(cc);
        }
        line = s->line + s->h;
        if (line < 0) line = 0;
    }
}

/* text: 12 glyphs of 4 pixels in 48 pixels, 5 lines + 1 gap per row */
static void build_text(void)
{
    u8 *t[6];
    for (int i = 0; i < 6; i++) t[i] = DDP(DD_TEXT + i * 0x40);
    u8 *c0 = DDP(DD_TEXT + 6 * 0x40), *c1 = DDP(DD_TEXT + 7 * 0x40);
    int n = 0;
    for (int row = 0; row < TEXT_ROWS; row++) {
        for (int ln = 0; ln < 6; ln++, n++) {
            for (int k = 0; k < 6; k++) {
                u8 v = 0;
                if (ln < 5) {
                    u8 a = g_text[row][k * 2], b = g_text[row][k * 2 + 1];
                    v = (u8)((g_font[a][ln] << 5) | (g_font[b][ln] << 1));
                }
                t[k][n] = v;
#ifdef DEBUG_TEXT
                if (row == 0) t[k][n] = (u8)(k == DEBUG_TEXT ? 0xFF : 0);
#endif
            }
            u8 base0 = g_textCol[row][0], base1 = g_textCol[row][1];
            u8 l0 = (u8)((base0 & 0x0F) - (ln > 2 ? 2 : 0));
            u8 l1 = (u8)((base1 & 0x0F) - (ln > 2 ? 2 : 0));
            c0[n] = fadecol((u8)((base0 & 0xF0) | (l0 & 0x0E)));
            c1[n] = fadecol((u8)((base1 & 0xF0) | (l1 & 0x0E)));
        }
    }
}

static void jmp_set(u8 *j, int i, unsigned addr)
{
    j[i * 2] = (u8)addr;
    j[i * 2 + 1] = (u8)(addr >> 8);
}

/* the room picture: playfield, colours, lava */
static void build_room_tables(int darkMask, int hx, int hy)
{
    u8 *colupf = T(S_COLUPF), *pf2l = T(S_PF2L), *pf0r = T(S_PF0R), *pf1r = T(S_PF1R), *pf2r = T(S_PF2R);
    u8 *pf0l = T(S_PF0L), *pf1l = T(S_PF1L);
    u8 fam = G.family;
    u8 wh = kWallHue[fam % 11], bh = kBackHue[fam % 11];
    int outdoor = (G.roomFlags & RF_OUTDOOR) != 0;
    /* a little variety from room to room, like the original's tinted tiles */
    u8 tint = (u8)(((G.roomRow * 3 + G.roomCol) % 5) == 0 ? 0x02 : 0);

    for (int r = 0; r < ROWS; r++) {
        for (int ln = 0; ln < 6; ln++) {
            int L = r * 6 + ln;
            u8 b[6];
            mem_copy(b, s_pf[r][ln], 6);
            if (G.zappersOn) { extern void beams_pf(int, int, u8 *); beams_pf(r, ln, b); }
            if (darkMask) {
                /* only cells near Jack show in a dark room */
                int dr = r - hy;
                for (int c = 0; c < COLS; c++) {
                    int dc = (c - hx) / 2;
                    if (dr * dr + dc * dc * 2 > 30) {
                        int half = c >= 20 ? 3 : 0, cc = c % 20;
                        if (cc < 4) b[half] &= (u8)~(0x10 << cc);
                        else if (cc < 12) b[half + 1] &= (u8)~(0x80 >> (cc - 4));
                        else b[half + 2] &= (u8)~(0x01 << (cc - 12));
                    }
                }
            }
            pf2l[L] = b[2];
            pf0r[L] = b[3];
            pf1r[L] = b[4];
            pf2r[L] = b[5];
            pf0l[L] = b[0];
            pf1l[L] = b[1];
            u8 lum = kWallLum[ln];
            if (r < 2) lum = lum > 2 ? lum - 2 : lum;
            colupf[L] = fadecol((u8)(wh | ((lum + tint) & 0x0E)));
            /* background */
            u8 bk;
            if (darkMask) bk = 0;
            else if (outdoor) {
                int band = 13 - L / 13;          /* night sky: dark blue at the top, lighter low */
                bk = (u8)(0x80 | (band < 0 ? 0 : (band > 12 ? 0 : (6 - band / 2 > 0 ? (6 - band / 2) & 0x0E : 0))));
                if (L < 20) bk = 0x80;
            } else {
                bk = (u8)(bh | (L >= ROOM_LINES - 12 ? 0x02 : 0x00));
                if (bh == 0) bk = L >= ROOM_LINES - 12 ? 0x02 : 0x00;
            }
            if (s_rowHas[r] & RH_LAVA) {
                static const u8 lava[6] = { 0x3C, 0x3A, 0x38, 0x36, 0x44, 0x42 };
                int ph = (ln + (G.frame >> 3)) % 6;
                bk = lava[ph];
                if (ln == 0 && ((G.frame >> 4) & 1)) bk = 0x2E;
            }
            s_bk[L] = fadecol(bk);
        }
    }
    pf0l[ROOM_LINES] = 0;
    pf1l[ROOM_LINES] = 0;
}

/* menus and title: a 40 x 162 one-bit canvas (bit 7 of byte 0 = leftmost cell) */
u8 g_canvas[ROOM_LINES][5];
u8 g_canvasCol[ROOM_LINES];

static void build_canvas_tables(void)
{
    u8 *colupf = T(S_COLUPF), *pf2l = T(S_PF2L), *pf0r = T(S_PF0R), *pf1r = T(S_PF1R), *pf2r = T(S_PF2R);
    u8 *pf0l = T(S_PF0L), *pf1l = T(S_PF1L);
    for (int L = 0; L < ROOM_LINES; L++) {
        u8 b[6] = { 0, 0, 0, 0, 0, 0 };
        for (int c = 0; c < COLS; c++)
            if (g_canvas[L][c >> 3] & (0x80 >> (c & 7))) set_bit(b, c);
        pf0l[L] = b[0]; pf1l[L] = b[1]; pf2l[L] = b[2];
        pf0r[L] = b[3]; pf1r[L] = b[4]; pf2r[L] = b[5];
        colupf[L] = fadecol(g_canvasCol[L]);
        s_bk[L] = fadecol(s_bk[L]);
    }
    pf0l[ROOM_LINES] = 0;
    pf1l[ROOM_LINES] = 0;
}

void render_init(void)
{
    for (int i = 0; i < NUM_LINE_TABLES; i++)
        ds_set(i, DD_LINE_BASE + i * 0x100);
    for (int i = 0; i < 8; i++)
        ds_set(S_T0 + i, DD_TEXT + i * 0x40);
    ds_set(S_HDR, DD_HDR);
    DS_PTR(33) = (u32)DD_JMP << 16;     /* FASTJMP1 stream */
    DS_INC(33) = 0x100;
}

/* sprites from the game state (objects.c and hero.c fill these via spr_add) */
void render_sprites(void);

void render_frame(void)
{
    u8 *hdr = DDP(DD_HDR);
    u8 *jmp = DDP(DD_JMP);
    int L = 0;
    u8 x0 = 0, x1 = 0;

    s_nspr = 0;
    mem_set(s_nus, 0, sizeof s_nus);

    int showRoom = G.mode == MODE_PLAY || G.mode == MODE_DEAD || G.mode == MODE_SIGN ||
                   G.mode == MODE_PAUSE || G.mode == MODE_WIN || G.mode == MODE_SWAP ||
                   G.mode == MODE_ENTER;
    if (showRoom) {
        int dark = (G.roomFlags & RF_DARK) && !G.hasLantern;
        if (G.dirty) { room_rebuild_pf(); G.dirty = 0; }
        else if ((G.frame & 3) == 0) room_rebuild_pf();   /* conveyors, floors, zappers animate */
        build_room_tables(dark, F2I(H.x) / 16, F2I(H.y) / 16 - 1);
        render_sprites();
    } else {
        extern void screens_draw(u8 *bk);
        mem_set(g_canvas, 0, sizeof g_canvas);
        mem_set(g_canvasCol, 0, sizeof g_canvasCol);
        mem_set(s_bk, 0, sizeof s_bk);
        screens_draw(s_bk);
        build_canvas_tables();
    }

    schedule();
    emit_channel(0, T(S_GRP0), T(S_COLUP0), T(S_HMP0), &x0);
    emit_channel(1, T(S_GRP1), T(S_COLUP1), T(S_HMP1), &x1);

    /* S_X: COLUBK for each line, or NUSIZ1 where a size change is due */
    u8 *xs = T(S_X);
    xs[0] = s_bk[0];
    for (int l = 0; l < ROOM_LINES; l++) {
        if (s_nus[l + 1]) {
            xs[l + 1] = (u8)(s_nus[l + 1] - 1);
            jmp_set(jmp, L++, ADDR_KGN);
        } else {
            xs[l + 1] = l + 1 < ROOM_LINES ? s_bk[l + 1] : 0;
            jmp_set(jmp, L++, ADDR_KG);
        }
    }
    /* HUD */
    jmp_set(jmp, L++, ADDR_KHUD);       /* 4 lines */
    for (int i = 0; i < TEXT_ROWS * 6; i++)
        jmp_set(jmp, L++, ADDR_KTX);
    int used = ROOM_LINES + 4 + TEXT_ROWS * 6;
    while (used < TOTAL_LINES) { jmp_set(jmp, L++, ADDR_KBL); used++; }
    jmp_set(jmp, L++, ADDR_KEND);
    build_text();

    /* header */
    hdr[HDR_P0X] = x0;
    hdr[HDR_P1X] = x1;
    hdr[HDR_CTRLPF] = (u8)(0x01 * 0 | (G.shake ? 0 : 0));
    {
        extern u8 g_pfPriority;
        hdr[HDR_CTRLPF] = g_pfPriority ? 0x04 : 0x00;
    }
    hdr[HDR_NUSIZ0] = 0;
    hdr[HDR_NUSIZ1] = s_nus[0] ? (u8)(s_nus[0] - 1) : 0;
    for (int i = 0; i < 6; i++) hdr[HDR_AUDC0 + i] = g_aud[i];
    hdr[HDR_HUDBK] = fadecol(G.mode == MODE_PLAY || G.mode == MODE_DEAD ? 0x00 : 0x00);

    /* restart every stream at the top of its table */
    render_init();
}
