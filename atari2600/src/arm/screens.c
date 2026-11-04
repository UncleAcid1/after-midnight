/* screens.c - game flow: title, mansion select, entering a mansion, the HUD,
 * signs, the in-game map, death and co-op turns, mansion complete, game over. */
#include "game.h"
#include "art.h"

#define NUM_FAMILIES 11
static const char *const kFamily[NUM_FAMILIES] = {
    "HINT HOUSE", "BARON GARNEAU", "CASTLE DOOM", "TOMB OF PRINCES", "KNIGHT MANSION",
    "CHATEAU MEDUSA", "FALCON MANOR", "CATHEDRAL", "NIGHTMARE", "GREAT ESCAPE", "SPIDER PALACE",
};
static const char *const kDiff[3] = { "EASY", "NORMAL", "HARD" };

/* ------------------------------------------------------------------ text helpers */

static u8 glyph(char ch)
{
    const char *f = FONT_CHARS;
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
    for (int i = 0; f[i]; i++) if (f[i] == ch) return (u8)i;
    switch (ch) {
    case '*': return G_HEART;
    case '#': return G_KEY;
    case '$': return G_COIN;
    case '<': return G_ARROWL;
    case '>': return G_ARROWR;
    case '@': return G_MAN;
    case '+': return G_STAR;
    case '%': return G_SKULL;
    case '&': return G_GEM;
    }
    return 0;
}

void text_line(int line, const char *s, u8 c0, u8 c1)
{
    int n = 0;
    while (s[n] && n < 12) n++;
    int pad = (12 - n) / 2;
    for (int i = 0; i < 12; i++) {
        int k = i - pad;
        g_text[line][i] = (k >= 0 && k < n) ? glyph(s[k]) : 0;
    }
    g_textCol[line][0] = c0;
    g_textCol[line][1] = c1;
}

static void text_raw(int line, const char *s, u8 c0, u8 c1)
{
    int i = 0;
    for (; i < 12 && s[i]; i++) g_text[line][i] = glyph(s[i]);
    for (; i < 12; i++) g_text[line][i] = 0;
    g_textCol[line][0] = c0;
    g_textCol[line][1] = c1;
}

void text_number(char *buf, u32 v, int digits)
{
    for (int i = digits - 1; i >= 0; i--) { buf[i] = (char)('0' + v % 10); v /= 10; }
    buf[digits] = 0;
}

static void text_from_rom(int line, const u8 *s, int off, u8 c)
{
    for (int i = 0; i < 12; i++) {
        u8 v = s[off + i];
        g_text[line][i] = v == 0xFF ? 0 : v;
        if (v == 0xFF) { for (; i < 12; i++) g_text[line][i] = 0; break; }
    }
    g_textCol[line][0] = g_textCol[line][1] = c;
}

/* ------------------------------------------------------------------ canvas helpers */

static void cv_set(int col, int line)
{
    if (col < 0 || col >= 40 || line < 0 || line >= 162) return;
    g_canvas[line][col >> 3] |= (u8)(0x80 >> (col & 7));
}

static void cv_rect(int c0, int l0, int w, int h)
{
    for (int l = l0; l < l0 + h; l++) for (int c = c0; c < c0 + w; c++) cv_set(c, l);
}

/* big letters: font pixel = 1 cell x sy lines */
static void cv_text(int col, int line, const char *s, int sy)
{
    for (; *s; s++, col += 4) {
        const u8 *g = g_font[glyph(*s)];
        for (int r = 0; r < 5; r++)
            for (int b = 0; b < 3; b++)
                if (g[r] & (4 >> b)) cv_rect(col + b, line + r * sy, 1, sy);
    }
}

static void cv_colors(int l0, int l1, u8 hue, int base)
{
    for (int l = l0; l < l1 && l < 162; l++) {
        int lum = base - ((l - l0) * 8) / (l1 - l0 + 1);
        if (lum < 2) lum = 2;
        g_canvasCol[l] = (u8)(hue | (lum & 0x0E));
    }
}

/* ------------------------------------------------------------------ game setup */

void game_new(void)
{
    G.score = 0;
    G.lives = (G.menuFamily == 0 && G.menuDiff == 0) ? 90 : 6;
    for (int i = 0; i < 7; i++) G.items[i] = 0;
    G.hasLantern = G.hasBackpack = 0;
    G.players = (u8)(G.menuPlayers + 1);
    G.coop = G.players > 1;
    G.curPlayer = 0;
}

static unsigned mansion_index(unsigned fam, unsigned diff)
{
    if (fam == 0) return 0;                 /* Hint House has only Normal */
    return 1 + (fam - 1) * 3 + diff;
}

void game_enter_mansion(void)
{
    G.family = G.menuFamily;
    G.diff = G.family == 0 ? 1 : G.menuDiff;
    G.mansion = (u8)mansion_index(G.menuFamily, G.menuDiff);
    mem_set(g_roomState, 0, sizeof g_roomState);
    mem_set(g_roomVisited, 0, sizeof g_roomVisited);
    G.silverOn = 1; G.goldOn = 0;
    G.conveyorDir = 1; G.conveyorsOn = 1;
    G.zappersOn = 1; G.platformsOn = 1;
    G.secretsFound = 0; G.coinsTaken = 0;
    for (int i = 0; i < 7; i++) G.items[i] = 0;
    G.hasLantern = 0; G.hasBackpack = 0;
    const MansionRec *m = &g_mansions[G.mansion];
    room_load(m->start);
    hero_reset_at(I2F(m->heroX + 32), I2F(m->heroY + 64), 1);
    /* drop Jack onto the floor below his start point */
    for (int y = F2I(H.y); y < 432; y++) {
        if (cell_is_floor(cell(y >> 4, F2I(H.x) >> 4)) && (y & 15) == 0) { H.y = I2F(y); break; }
    }
    H.startX = H.x; H.startY = H.y;
    H.lastGroundY = (s16)F2I(H.y);
    G.mode = MODE_ENTER;
    G.modeTimer = 0;
    G.fade = 7;
    music_play(1);
}

/* ------------------------------------------------------------------ HUD */

static void hud_play(void)
{
    char buf[16], num[8];
    int n = 0;
    /* line 1: score, lives */
    text_number(num, G.score % 1000000, 6);
    for (int i = 0; i < 6; i++) buf[n++] = num[i];
    buf[n++] = ' ';
    buf[n++] = G.coop ? (G.curPlayer ? 'H' : 'J') : '*';
    if (G.lives > 99) { buf[n++] = '9'; buf[n++] = '9'; }
    else {
        char l[4]; text_number(l, (u32)G.lives, 2);
        buf[n++] = l[0]; buf[n++] = l[1];
    }
    buf[n] = 0;
    text_raw(0, buf, 0x1E, 0x1C);
    if (G.coop) {
        /* the player whose turn it is: JACK amber / HENRY green */
        g_textCol[0][1] = G.curPlayer ? 0xC8 : 0x2C;
    }
    /* line 2: keys and shields */
    static const char kc[6] = { 'R', 'B', 'G', 'P', 'Y', 'M' };
    n = 0;
    buf[n++] = '#';
    for (int k = 0; k < 6 && n < 10; k++)
        for (int j = 0; j < G.items[k] && n < 10; j++) buf[n++] = kc[k];
    if (G.items[ITEM_SHIELD] && n < 11) { buf[n++] = '+'; if (n < 12 && G.items[ITEM_SHIELD] > 1) buf[n++] = (char)('0' + G.items[ITEM_SHIELD]); }
    buf[n] = 0;
    if (n == 1) { buf[0] = 0; }
    text_raw(1, buf, 0x46, 0x86);
    /* line 3: mansion name */
    text_line(2, kFamily[G.family], 0x08, 0x08);
    if (G.secretsFound && ((G.frame >> 6) & 1)) {
        char s[13] = "SECRETS ";
        char d[4]; text_number(d, G.secretsFound, 2);
        s[8] = d[0]; s[9] = d[1]; s[10] = 0;
        text_line(2, s, 0x5C, 0x5C);
    }
}

/* ------------------------------------------------------------------ input edges */

static int pressed(u8 bit) { return (G.joy & bit) && !(G.joyPrev & bit); }
static int fire_pressed(void) { return G.fire && !G.firePrev; }
static int select_pressed(void) { return !(G.swchb & 2) && (G.swchbPrev & 2); }
static int reset_pressed(void) { return !(G.swchb & 1) && (G.swchbPrev & 1); }

/* ------------------------------------------------------------------ flow */

static void respawn(void)
{
    /* reload the room so its enemies start over; keep what was collected */
    room_load(G.roomIndex);
    hero_reset_at(H.startX, H.startY, H.startFacing);
    G.mode = MODE_PLAY;
}

void screens_update(void)
{
    G.modeTimer++;
    if (G.flash) G.flash--;
    if (G.shake) G.shake--;

    if (reset_pressed() && G.mode != MODE_TITLE) {
        G.mode = MODE_TITLE;
        G.modeTimer = 0;
        music_play(0);
        return;
    }

    switch (G.mode) {
    case MODE_TITLE:
        G.fade = G.modeTimer < 14 ? (u8)(7 - G.modeTimer / 2) : 0;
        if (fire_pressed() || select_pressed() || (G.modeTimer > 60 && reset_pressed())) {
            G.mode = MODE_SELECT;
            G.modeTimer = 0;
            sfx(SFX_SELECT);
        }
        break;

    case MODE_SELECT:
        G.fade = 0;
        if (pressed(J_LEFT)) { G.menuFamily = (u8)((G.menuFamily + NUM_FAMILIES - 1) % NUM_FAMILIES); sfx(SFX_SELECT); }
        if (pressed(J_RIGHT)) { G.menuFamily = (u8)((G.menuFamily + 1) % NUM_FAMILIES); sfx(SFX_SELECT); }
        if (pressed(J_UP)) { G.menuDiff = (u8)((G.menuDiff + 2) % 3); sfx(SFX_SELECT); }
        if (pressed(J_DOWN)) { G.menuDiff = (u8)((G.menuDiff + 1) % 3); sfx(SFX_SELECT); }
        if (select_pressed()) { G.menuPlayers ^= 1; sfx(SFX_SELECT); }
        if (fire_pressed() && G.modeTimer > 10) {
            game_new();
            game_enter_mansion();
        }
        break;

    case MODE_ENTER:
        /* fade in, then play */
        if (G.modeTimer % 3 == 0 && G.fade) G.fade--;
        if (!G.fade) { G.mode = MODE_PLAY; G.modeTimer = 0; }
        hud_play();
        break;

    case MODE_PLAY: {
        if (select_pressed() || (!(G.swchb & 8) && (G.swchbPrev & 8))) {
            G.prevMode = MODE_PLAY;
            G.mode = (G.swchb & 8) ? MODE_MAP : MODE_PAUSE;
            G.modeTimer = 0;
            break;
        }
        /* up at a lever or a sign */
        if (pressed(J_UP) && H.onGround && !H.climbing) {
            Obj *o = obj_at_hero(OT_LEVER, 26);
            if (!o) o = obj_at_hero(OT_SWITCH, 26);
            if (o && o->type == OT_LEVER) {
                lever_pull(o, 0);
                H.leverTimer = 12;
                H.x = o->x + I2F(o->w / 2) + (o->state ? I2F(4) : -I2F(4));
            } else {
                Obj *s = obj_at_hero(OT_SIGN, 24);
                if (s && s->p[0] != 0xFF) {
                    G.signText = s->p[0];
                    G.signScroll = 0;
                    G.mode = MODE_SIGN;
                    G.modeTimer = 0;
                    sfx(SFX_SELECT);
                    break;
                }
            }
        }
        /* brick switches are pressed by standing on them */
        for (int i = 0; i < g_nobj; i++) {
            Obj *o = &g_obj[i];
            if (o->type != OT_SWITCH || !(o->flags & OF_ALIVE)) continue;
            int on = H.onGround && iabs(F2I(H.x) - (F2I(o->x) + o->w / 2)) < 14 && iabs(F2I(H.y) - F2I(o->y)) < 10;
            if (on && !o->c) { if (!o->state || !(o->p[2] & 4)) { lever_pull(o, 0); } o->c = 1; }
            if (!on) o->c = 0;
        }
        hero_update();
        objects_update();
        objects_touch_hero();
        /* floors that come and go */
        if (++G.disapTimer > 179) { G.disapTimer = 0; G.disapMode = (u8)((G.disapMode + 1) & 3); G.dirty = 1; }
        if (++G.saberTimer > 199) { G.saberTimer = 0; G.saberOn ^= 1; G.dirty = 1; }
        if (H.onGround && !(G.joy & (J_LEFT | J_RIGHT | J_DOWN | J_UP))) { if (H.idle < 255) H.idle++; }
        else H.idle = 0;
        hud_play();
        break;
    }

    case MODE_DEAD:
        H.deathTimer++;
        hud_play();
        if (H.deathTimer > 100) {
            G.lives--;
            if (G.lives <= 0) {
                G.mode = MODE_GAMEOVER;
                G.modeTimer = 0;
                music_play(3);
                break;
            }
            if (G.coop) {
                G.curPlayer ^= 1;
                G.mode = MODE_SWAP;
                G.modeTimer = 0;
                break;
            }
            respawn();
        }
        break;

    case MODE_SWAP:
        text_line(0, G.curPlayer ? "HENRY'S TURN" : "JACK'S TURN", 0x2C, 0x2C);
        text_line(1, "PRESS FIRE", 0x0C, 0x0C);
        text_line(2, G.curPlayer ? "JOYSTICK 2" : "JOYSTICK 1", 0x08, 0x08);
        if (G.modeTimer > 30 && fire_pressed()) respawn();
        break;

    case MODE_SIGN: {
        /* sign text, three 12-character lines at a time */
        const u8 *t = g_textBlob + g_textOff[G.signText];
        int len = 0;
        while (t[len] != 0xFF) len++;
        int page = G.signScroll;
        for (int l = 0; l < 3; l++) {
            int off = page + l * 12;
            if (off < len) text_from_rom(l, t, off, l == 0 ? 0x1E : 0x1C);
            else text_raw(l, "", 0, 0);
        }
        if (fire_pressed() || pressed(J_UP) || pressed(J_DOWN)) {
            if (page + 36 < len) G.signScroll = (u16)(page + 36);
            else G.mode = MODE_PLAY;
            sfx(SFX_SELECT);
        }
        if (G.modeTimer > 600) G.mode = MODE_PLAY;
        break;
    }

    case MODE_PAUSE:
        text_line(0, "PAUSED", 0x0E, 0x0E);
        text_line(1, "", 0, 0);
        text_line(2, kDiff[G.diff], 0x08, 0x08);
        if ((G.swchb & 8) && !(G.swchbPrev & 8)) G.mode = MODE_PLAY;
        if (fire_pressed()) G.mode = MODE_PLAY;
        break;

    case MODE_MAP:
        text_line(0, kFamily[G.family], 0x9C, 0x9C);
        text_line(1, "MAP", 0x0C, 0x0C);
        text_line(2, "FIRE: BACK", 0x06, 0x06);
        if (fire_pressed() || select_pressed()) G.mode = MODE_PLAY;
        break;

    case MODE_WIN:
        text_line(0, "MANSION", 0x1E, 0x1E);
        text_line(1, "COMPLETE!", 0x2C, 0x2C);
        {
            char s[13] = "      ", d[8];
            text_number(d, G.score % 1000000, 6);
            for (int i = 0; i < 6; i++) s[i] = d[i];
            s[6] = 0;
            text_line(2, s, 0x0E, 0x0E);
        }
        if (G.modeTimer == 1) music_play(2);
        if (G.modeTimer > 90 && G.fade < 7 && (G.modeTimer & 3) == 0) G.fade++;
        if (G.modeTimer > 120 && fire_pressed()) {
            /* on to the next mansion, same difficulty */
            G.menuFamily = (u8)((G.menuFamily + 1) % NUM_FAMILIES);
            if (G.menuFamily == 0) { G.mode = MODE_TITLE; G.modeTimer = 0; break; }
            s16 lives = G.lives; u32 score = G.score;
            game_enter_mansion();
            G.lives = lives; G.score = score;
        }
        break;

    case MODE_GAMEOVER:
        text_line(0, "GAME OVER", 0x44, 0x44);
        text_line(1, "", 0, 0);
        {
            char s[8];
            text_number(s, G.score % 1000000, 6);
            text_line(2, s, 0x0E, 0x0E);
        }
        if (G.modeTimer > 120 && fire_pressed()) { G.mode = MODE_TITLE; G.modeTimer = 0; music_play(0); }
        break;
    }
}

/* ------------------------------------------------------------------ drawing for canvas screens */

static void draw_mansion_map(unsigned m, int top, int visitedOnly)
{
    unsigned n = mansion_count(m);
    int rmin = 255, rmax = 0, cmin = 255, cmax = 0;
    for (unsigned i = 0; i < n; i++) {
        const u8 *r = room_rec(m, i);
        /* ignore far-off stray rooms when centring */
        if (r[0] < rmin) rmin = r[0];
        if (r[0] > rmax) rmax = r[0];
        if (r[1] < cmin) cmin = r[1];
        if (r[1] > cmax) cmax = r[1];
    }
    if (rmax - rmin > 30) rmin = rmax - 30;
    if (cmax - cmin > 38) cmin = cmax - 38;
    int w = cmax - cmin + 1, h = rmax - rmin + 1;
    int cw = w * 2 <= 38 ? 2 : 1;
    int lh = h * 5 <= 150 - top ? 5 : 4;
    int c0 = (40 - w * cw) / 2;
    int l0 = top + ((150 - top) - h * lh) / 2;
    for (unsigned i = 0; i < n; i++) {
        const u8 *r = room_rec(m, i);
        int rr = r[0] - rmin, cc = r[1] - cmin;
        if (rr < 0 || cc < 0 || cc >= 40) continue;
        if (visitedOnly && !g_roomVisited[i]) continue;
        if (visitedOnly && i == G.roomIndex && ((G.frame >> 3) & 1)) continue;
        cv_rect(c0 + cc * cw, l0 + rr * lh, cw > 1 ? cw - (cw > 1 ? 0 : 0) : 1, lh - 1);
    }
}

void screens_draw(u8 *bk)
{
    switch (G.mode) {
    case MODE_TITLE: {
#ifdef DEBUG_POS
        for (int l = 0; l < 162; l++) bk[l] = 0x00;
        spr_add(DEBUG_POS, 20, ART_JACK_STAND, 0, 60);
        spr_add(DEBUG_POS2, 100, ART_JACK_STAND, 0, 60);
        if (DEBUG_POS2 >= 0) { Spr *s = spr_last(); s->ch = 1; }
        break;
#endif
        /* night sky, lightning now and then */
        int flash = ((G.frame % 300) < 6 && (G.frame % 300) != 2) || ((G.frame % 300) == 9);
        for (int l = 0; l < 162; l++) {
            u8 c = l < 100 ? (u8)(0x80 | ((l / 25) * 2)) : 0x00;
            if (flash && l < 110) c = 0x0C;
            bk[l] = c;
        }
        cv_text(4, 14, "MIDNIGHT", 5);
        cv_text(6, 46, "MANSION", 5);
        cv_colors(14, 40, 0x10, 14);
        cv_colors(46, 72, 0x40, 12);
        /* the mansion on its hill */
        static const char *const house[] = {
            "            X                           ",
            "           XXX            X             ",
            "          XXXXX          XXX            ",
            "    X     XX XX         XXXXX           ",
            "   XXX    XXXXX    X    XX XX       X   ",
            "  XXXXX   XX XX   XXX   XXXXX      XXX  ",
            "  XX XX XXXXXXXXXXXXXXXXXXXXXXXX  XXXXX ",
            "  XXXXX XX XX XX XX XX XX XX XXX  XX XX ",
            "  XX XX XXXXXXXXXXXXXXXXXXXXXXXX  XXXXX ",
            "  XXXXX XX XX XX XXXXXX XX XX XXXXXX XX ",
            "XXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXX",
            "XXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXX",
        };
        for (int r = 0; r < 12; r++)
            for (int c = 0; c < 40; c++)
                if (house[r][c] == 'X') cv_rect(c, 96 + r * 5, 1, 5);
        for (int l = 96; l < 162; l++) g_canvasCol[l] = flash ? 0x04 : 0x02;
        /* lit windows */
        for (int l = 0; l < 162; l++) if (l >= 96) g_canvasCol[l] = flash ? 0x06 : 0x02;
        spr_add(140, 1, ART_MOON, 0, 50);
        int bx = (int)((G.frame / 2) % 200) - 20;
        spr_add(bx, 82 + ((G.frame >> 4) & 3), (G.frame >> 3) & 1 ? ART_BAT1 : ART_BAT2, 0, 40);
        spr_add(150 - bx / 2, 88, (G.frame >> 2) & 1 ? ART_BAT1 : ART_BAT2, 1, 40);
        spr_add(76, 150 - g_art[ART_JACK_STAND].h + 1, ART_JACK_STAND, 0, 60);
        text_line(0, "VERN JENSEN", 0x0A, 0x0A);
        text_line(1, (G.frame >> 5) & 1 ? "PRESS FIRE" : "", 0x1E, 0x1E);
        text_line(2, "2600 PORT", 0x06, 0x06);
        break;
    }
    case MODE_SELECT: {
        for (int l = 0; l < 162; l++) bk[l] = 0x80;
        unsigned m = mansion_index(G.menuFamily, G.menuDiff);
        cv_text(0, 6, "", 3);
        draw_mansion_map(m, 6, 0);
        cv_colors(0, 162, 0x90, 12);
        char line[16];
        int n = 0;
        line[n++] = '<';
        line[n] = 0;
        text_line(0, kFamily[G.menuFamily], 0x1E, 0x1E);
        {
            const char *d = G.menuFamily == 0 ? "NORMAL" : kDiff[G.menuDiff];
            char s[13];
            int k = 0;
            for (; d[k]; k++) s[k] = d[k];
            s[k++] = ' '; s[k++] = (char)('1' + G.menuPlayers); s[k++] = '@';
            s[k] = 0;
            text_line(1, s, 0x0C, 0x0C);
        }
        {
            char s[13] = "ROOMS ";
            char d[4];
            text_number(d, mansion_count(m), 3);
            s[6] = d[0]; s[7] = d[1]; s[8] = d[2]; s[9] = 0;
            text_line(2, (G.frame >> 6) & 1 ? s : "FIRE: PLAY", 0x08, 0x08);
        }
        (void)line;
        break;
    }
    case MODE_MAP:
        for (int l = 0; l < 162; l++) bk[l] = 0x00;
        draw_mansion_map(G.mansion, 4, 1);
        cv_colors(0, 162, 0xA0, 12);
        break;
    case MODE_GAMEOVER:
        for (int l = 0; l < 162; l++) bk[l] = l > 120 ? 0x40 : 0x00;
        cv_text(10, 50, "GAME", 6);
        cv_text(10, 86, "OVER", 6);
        cv_colors(50, 120, 0x40, 12);
        break;
    default:
        break;
    }
}
