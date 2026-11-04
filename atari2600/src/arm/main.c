/* main.c - called by the 6507 through CALLFN:
 *   function 0: power-on, 1: game update (overscan), 2: build the frame (VBLANK). */
#include "game.h"
#include "cdfj.h"

extern u32 _sbss, _ebss;

#define INIT_MAGIC_ADDR ((volatile u32 *)0x40007FE8u)
#define INIT_MAGIC 0x4D4D3236u     /* "MM26" */

static u32 s_seed = 0x2600BEEFu;
u32 rnd(void)
{
    s_seed ^= s_seed << 13;
    s_seed ^= s_seed >> 17;
    s_seed ^= s_seed << 5;
    return s_seed;
}

void mem_set(void *d, int v, unsigned n)
{
    u8 *p = (u8 *)d;
    while (n--) *p++ = (u8)v;
}

void mem_copy(void *d, const void *s, unsigned n)
{
    u8 *p = (u8 *)d;
    const u8 *q = (const u8 *)s;
    while (n--) *p++ = *q++;
}

/* the compiler calls these for struct copies and array initializers */
void *memset(void *d, int v, unsigned n) { mem_set(d, v, n); return d; }
void *memcpy(void *d, const void *s, unsigned n) { mem_copy(d, s, n); return d; }

/* sine table, 64 steps per turn, amplitude 127 */
const s8 g_sin64[64] = {
    0, 12, 25, 37, 49, 60, 71, 81, 90, 98, 106, 112, 117, 122, 125, 126,
    127, 126, 125, 122, 117, 112, 106, 98, 90, 81, 71, 60, 49, 37, 25, 12,
    0, -12, -25, -37, -49, -60, -71, -81, -90, -98, -106, -112, -117, -122, -125, -126,
    -127, -126, -125, -122, -117, -112, -106, -98, -90, -81, -71, -60, -49, -37, -25, -12,
};

static void read_input(void)
{
    u8 swcha = DD[DD_IN_SWCHA];
    u8 in4 = DD[DD_IN_INPT4], in5 = DD[DD_IN_INPT5];
    G.joyPrev = G.joy;
    G.firePrev = G.fire;
    G.swchbPrev = G.swchb;
    G.swchb = DD[DD_IN_SWCHB];
    /* player 1: high nibble (0 = pressed): R L D U = bits 7 6 5 4 */
    u8 p0 = (u8)~swcha >> 4, p1 = (u8)(~swcha & 0x0F);
    u8 j0 = (u8)(((p0 & 1) ? J_UP : 0) | ((p0 & 2) ? J_DOWN : 0) | ((p0 & 4) ? J_LEFT : 0) | ((p0 & 8) ? J_RIGHT : 0));
    u8 j1 = (u8)(((p1 & 1) ? J_UP : 0) | ((p1 & 2) ? J_DOWN : 0) | ((p1 & 4) ? J_LEFT : 0) | ((p1 & 8) ? J_RIGHT : 0));
    u8 f0 = !(in4 & 0x80), f1 = !(in5 & 0x80);
#ifdef AUTOPLAY
    /* testing aid: scripted input (build/gen/autoplay.h: frame, keys pairs) */
    {
#include "autoplay.h"
        static unsigned step;
        while (step + 2 < sizeof g_autoplay / sizeof g_autoplay[0] && G.frame >= g_autoplay[step + 2]) step += 2;
        u16 k = g_autoplay[step + 1];
        j0 = (u8)(k & 15); f0 = (u8)((k >> 4) & 1);
        if (k & 0x20) { G.swchb = (u8)(G.swchb & ~2); }
    }
#endif
    /* in co-op each player uses their own joystick on their turn; menus take either */
    if (G.coop && G.curPlayer == 1 && G.mode != MODE_TITLE && G.mode != MODE_SELECT) {
        G.joy = j1; G.fire = f1;
    } else if (G.mode == MODE_TITLE || G.mode == MODE_SELECT) {
        G.joy = j0 | j1; G.fire = f0 | f1;
    } else {
        G.joy = j0; G.fire = f0;
    }
}

static void power_on(void)
{
    for (u32 *p = &_sbss; p < &_ebss; p++) *p = 0;
    *INIT_MAGIC_ADDR = INIT_MAGIC;
    G.mode = MODE_TITLE;
    G.swchb = G.swchbPrev = 0xFF;
    G.menuDiff = 1;
    G.menuFamily = 0;
#ifdef START_MANSION
    G.menuFamily = START_MANSION;
    G.menuDiff = START_DIFF;
    game_new();
    game_enter_mansion();
#ifdef START_ROOM
    room_load(START_ROOM);
    {
        /* stand Jack on the first floor found near the middle of the room */
        int best = -1;
        for (int y = 64; y < 432 && best < 0; y += 16)
            for (int x = 160; x < 480 && best < 0; x += 16)
                if (cell_is_floor(cell(y >> 4, x >> 4)) && !cell_is_floor(cell((y >> 4) - 1, x >> 4)) &&
                    !cell_is_floor(cell((y >> 4) - 2, x >> 4))) { hero_reset_at(I2F(x + 8), I2F(y), 1); best = 1; }
    }
#endif
#endif
    render_init();
    music_play(0);
}

int main(void)
{
    u8 fn = DD[DD_IN_FUNC];
    if (fn == 0 || *INIT_MAGIC_ADDR != INIT_MAGIC) {
        power_on();
        render_frame();
        return 0;
    }
    if (fn == 1) {
        G.frame++;
        read_input();
        rnd();
        screens_update();
        sound_update();
    } else {
        render_frame();
    }
    return 0;
}
