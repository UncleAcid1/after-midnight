/* sound.c - TIA sound effects (channel 0) and a little spooky music (channel 1).
 * The ARM computes the six audio registers each frame; the 6507 writes them. */
#include "game.h"

u8 g_aud[6];    /* AUDC0 AUDF0 AUDV0 AUDC1 AUDF1 AUDV1 */

/* an effect is a list of (control, frequency, volume, frames) steps, 0-terminated */
typedef struct { u8 c, f, v, n; } Step;

static const Step s_jump[]     = { {4, 20, 6, 2}, {4, 16, 6, 2}, {4, 12, 5, 2}, {4, 9, 4, 2}, {0} };
static const Step s_land[]     = { {8, 28, 4, 2}, {8, 30, 2, 2}, {0} };
static const Step s_thud[]     = { {15, 28, 8, 4}, {15, 31, 5, 6}, {0} };
static const Step s_coin[]     = { {4, 8, 7, 3}, {4, 5, 7, 6}, {4, 5, 3, 4}, {0} };
static const Step s_gem[]      = { {4, 9, 7, 3}, {4, 7, 7, 3}, {4, 5, 7, 3}, {4, 3, 6, 8}, {0} };
static const Step s_key[]      = { {12, 14, 7, 4}, {12, 11, 7, 4}, {12, 9, 7, 8}, {0} };
static const Step s_door[]     = { {3, 20, 6, 6}, {3, 22, 6, 6}, {3, 24, 5, 6}, {3, 26, 3, 6}, {0} };
static const Step s_die[]      = { {6, 10, 8, 6}, {6, 13, 8, 6}, {6, 16, 8, 6}, {6, 20, 7, 8}, {6, 25, 6, 10}, {6, 31, 4, 16}, {0} };
static const Step s_lever[]    = { {2, 4, 8, 2}, {8, 10, 4, 3}, {0} };
static const Step s_zap[]      = { {8, 2, 7, 3}, {3, 1, 6, 3}, {8, 3, 5, 3}, {0} };
static const Step s_secret[]   = { {4, 15, 6, 4}, {4, 12, 6, 4}, {4, 10, 6, 4}, {4, 7, 6, 4}, {4, 5, 7, 10}, {0} };
static const Step s_item[]     = { {12, 12, 7, 4}, {12, 9, 7, 4}, {12, 7, 7, 4}, {12, 5, 6, 8}, {0} };
static const Step s_splash[]   = { {8, 8, 5, 4}, {8, 12, 3, 4}, {0} };
static const Step s_hiss[]     = { {8, 0, 3, 10}, {8, 1, 2, 10}, {0} };
static const Step s_step[]     = { {8, 30, 2, 1}, {0} };
static const Step s_shield[]   = { {12, 6, 8, 3}, {8, 4, 7, 6}, {8, 8, 4, 8}, {0} };
static const Step s_win[]      = { {4, 15, 8, 6}, {4, 11, 8, 6}, {4, 9, 8, 6}, {4, 7, 8, 18}, {0} };
static const Step s_select[]   = { {4, 10, 5, 3}, {0} };
static const Step s_treasure[] = { {4, 9, 8, 5}, {4, 7, 8, 5}, {4, 5, 8, 5}, {4, 4, 8, 5}, {4, 3, 8, 20}, {0} };
static const Step s_ladder[]   = { {8, 26, 3, 2}, {0} };
static const Step s_fall[]     = { {4, 4, 5, 8}, {4, 6, 5, 8}, {4, 8, 5, 8}, {4, 10, 5, 8}, {0} };

static const Step *const kSfx[] = {
    0, s_jump, s_land, s_coin, s_gem, s_key, s_door, s_die, s_lever, s_zap, s_fall, s_secret,
    s_item, s_splash, s_hiss, s_step, s_shield, s_win, s_thud, s_select, s_treasure, s_ladder,
};
static const u8 kPrio[] = { 0, 3, 1, 4, 5, 6, 5, 9, 4, 3, 7, 8, 6, 2, 2, 0, 7, 9, 3, 2, 9, 1 };

static const Step *s_cur;
static u8 s_left, s_prio;

void sfx(u8 id)
{
    if (id >= sizeof kSfx / sizeof kSfx[0] || !kSfx[id]) return;
    if (s_cur && kPrio[id] < s_prio) return;
    s_cur = kSfx[id];
    s_left = s_cur->n;
    s_prio = kPrio[id];
}

/* ------------------------------------------------------------------ music
 * Notes: TIA frequency divider for AUDC 12 (pure, lower octave) and 4; 0 = rest.
 * Original tunes, written for this port. */
typedef struct { u8 c, f, len; } Note;
#define R(n) {0, 0, n}

static const Note m_title[] = {   /* a slow, creeping minor theme */
    {12, 23, 16}, {12, 19, 16}, {12, 20, 16}, {12, 23, 16},
    {12, 23, 16}, {12, 19, 16}, {12, 17, 16}, {12, 20, 24}, R(8),
    {12, 15, 16}, {12, 17, 16}, {12, 19, 16}, {12, 20, 16},
    {12, 23, 16}, {12, 26, 16}, {12, 23, 32}, R(16), {0, 0, 0}
};
static const Note m_play[] = {    /* a quiet walking bass */
    {6, 23, 20}, R(4), {6, 23, 10}, R(2), {6, 19, 10}, R(2), {6, 20, 20}, R(4),
    {6, 26, 20}, R(4), {6, 23, 10}, R(2), {6, 26, 10}, R(2), {6, 29, 22}, R(26), {0, 0, 0}
};
static const Note m_win[] = {
    {12, 15, 8}, {12, 12, 8}, {12, 10, 8}, {12, 7, 16}, {12, 10, 8}, {12, 7, 28}, R(60), {0, 0, 0}
};
static const Note m_over[] = {
    {12, 15, 20}, {12, 17, 20}, {12, 20, 20}, {12, 23, 20}, {12, 26, 50}, R(200), {0, 0, 0}
};
static const Note *const kSongs[] = { m_title, m_play, m_win, m_over };

static const Note *s_song, *s_note;
static u8 s_noteLeft;

void music_play(u8 song)
{
    s_song = song < 4 ? kSongs[song] : 0;
    s_note = s_song;
    s_noteLeft = s_note ? s_note->len : 0;
}

void sound_update(void)
{
    /* effects on channel 0 */
    if (s_cur) {
        g_aud[0] = s_cur->c; g_aud[1] = s_cur->f; g_aud[2] = s_cur->v;
        if (--s_left == 0) {
            s_cur++;
            if (!s_cur->n) { s_cur = 0; s_prio = 0; }
            else s_left = s_cur->n;
        }
    } else {
        g_aud[2] = 0;
        /* lava rooms bubble softly */
        if (G.mode == MODE_PLAY && G.lavaRoom && ((G.frame >> 2) % 7) == 0) {
            g_aud[0] = 8; g_aud[1] = (u8)(20 + (rnd() & 7)); g_aud[2] = 1;
        }
    }
    /* music on channel 1 */
    if (s_note && s_note->len) {
        int quiet = G.mode == MODE_PLAY;
        g_aud[3] = s_note->c;
        g_aud[4] = s_note->f;
        int v = s_note->c ? (quiet ? 2 : 5) : 0;
        if (s_noteLeft < 3 && v) v--;
        g_aud[5] = (u8)v;
        if (--s_noteLeft == 0) {
            s_note++;
            if (!s_note->len) {
                if (s_song == m_win || s_song == m_over) { s_note = 0; g_aud[5] = 0; return; }
                s_note = s_song;
            }
            s_noteLeft = s_note->len;
        }
    } else {
        g_aud[5] = 0;
    }
}
