/* objects.c - everything in a room besides Jack: enemies, doors and keys,
 * levers and switches, zappers, platforms, trap doors, items, treasure. */
#include "game.h"
#include "art.h"

Obj g_obj[MAX_OBJ];
u8  g_nobj;


/* frame sizes of the original sprites (pixels), by object type */
static const u8 kW[40] = { 0, 64, 32, 32, 42, 42, 32, 32, 52, 52, 32, 64, 40, 64,
                           32, 32, 16, 16, 32, 40, 32, 48, 40, 16, 17, 64, 40, 48, 96, 64, 48, 96, 32, 32, 16, 0 };
static const u8 kH[40] = { 0, 32, 32, 32, 42, 42, 32, 32, 52, 52, 32, 64, 40, 64,
                           64, 32, 16, 16, 32, 48, 37, 48, 40, 32, 48, 24, 24, 24, 24, 53, 48, 111, 32, 32, 16, 0 };
static const u8 kPlatW[11] = { 40, 56, 72, 39, 39, 40, 40, 40, 40, 41, 23 };

static inline int is_enemy(u8 t) { return t >= OT_SKULLSPIDER && t <= OT_SKELETON; }

/* box in original pixels */
static void obj_box(const Obj *o, int *x0, int *y0, int *x1, int *y1)
{
    *x0 = F2I(o->x); *y0 = F2I(o->y);
    *x1 = *x0 + o->w; *y1 = *y0 + o->h;
}

static int hero_overlap(const Obj *o, int inset)
{
    int x0, y0, x1, y1;
    int hx = F2I(H.x), hy = F2I(H.y);
    obj_box(o, &x0, &y0, &x1, &y1);
    return hx + 8 - inset > x0 && hx - 8 + inset < x1 && hy - inset > y0 && hy - HERO_H + 6 + inset < y1;
}

/* ------------------------------------------------------------------ persistence */

void obj_gone(Obj *o)
{
    if (o->idx < 64) g_roomState[G.roomIndex][o->idx >> 3] |= (u8)(1 << (o->idx & 7));
    o->flags &= (u8)~OF_ALIVE;
}

int obj_is_gone(unsigned idx)
{
    return idx < 64 && (g_roomState[G.roomIndex][idx >> 3] >> (idx & 7)) & 1;
}

void obj_set_toggled(unsigned idx, int on)
{
    if (idx >= 64) return;
    u8 *b = &g_roomState[G.roomIndex][8 + (idx >> 3)];
    if (on) *b |= (u8)(1 << (idx & 7)); else *b &= (u8)~(1 << (idx & 7));
}

int obj_is_toggled(unsigned idx)
{
    return idx < 64 && (g_roomState[G.roomIndex][8 + (idx >> 3)] >> (idx & 7)) & 1;
}

/* ------------------------------------------------------------------ creation */

static void door_set_open(Obj *o, int open)
{
    if (open) { o->flags &= (u8)~OF_SOLID; o->state = 2; o->a = o->h; }
    else { o->flags |= OF_SOLID; o->state = 0; o->a = 0; }
}

void objects_create(void)
{
    g_nobj = 0;
    for (u8 i = 0; i < g_nrecs && g_nobj < MAX_OBJ; i++) {
        const u8 *r = g_recs[i];
        u8 t = r[0] & 0x7F;
        if ((is_enemy(t) || (t >= OT_SHIELD && t <= OT_KEY) || t == OT_SECRET || t == OT_GEM ||
             t == OT_COIN || t == OT_TREASURE) && obj_is_gone(i) && t != OT_BIGSPIDER)
            continue;
        if (t == OT_BACKPACK && G.hasBackpack) {}
        Obj *o = &g_obj[g_nobj++];
        mem_set(o, 0, sizeof *o);
        o->type = t;
        o->idx = i;
        for (int k = 0; k < 6; k++) o->p[k] = r[3 + k];
        o->x = I2F(r[1] * 4);
        o->y = I2F(r[2] * 2);
        o->w = t < 40 ? kW[t] : 16;
        o->h = t < 40 ? kH[t] : 16;
        o->flags = OF_ALIVE | OF_VISIBLE;
        if (r[0] & OT_FALLING) o->flags |= OF_FLIP;   /* reuse: items that drop when the room loads */
        o->flags &= (u8)~OF_FLIP;

        switch (t) {
        case OT_SKULLSPIDER: case OT_SCORPION: case OT_SNAKE1: case OT_SNAKE2:
        case OT_EYEBALL: case OT_BLUERAVEN: case OT_REDRAVEN: {
            int dir = o->p[0] >> 6, sp = o->p[0] & 63;         /* speed in half pixels */
            s32 v = (s32)sp * 128 / 2;                          /* speed/2 pixels per frame */
            if (dir == 0) o->dx = -v; else if (dir == 2) o->dx = v;
            else if (dir == 1) o->dy = -v; else o->dy = v;
            if (t == OT_REDRAVEN) { o->a = (s16)F2I(o->y); o->b = 0; }
            o->flags |= OF_DEADLY;
            break;
        }
        case OT_MEDUSA1: case OT_MEDUSA2:
            o->a = o->p[0];       /* speed * 20 */
            o->flags |= OF_DEADLY;
            break;
        case OT_SMALLSPIDER:
            o->a = (s16)F2I(o->y); /* top of the thread */
            o->state = 2; o->timer = 30;
            o->flags |= OF_DEADLY;
            break;
        case OT_BIGSPIDER:
            o->a = (s16)F2I(o->y);
            o->state = 2; o->timer = 60;
            o->flags |= OF_DEADLY;
            break;
        case OT_FISH:
            o->a = (s16)F2I(o->y);                       /* rest position */
            o->timer = o->p[0];                          /* wait (2-frame units) */
            o->flags |= OF_DEADLY;
            break;
        case OT_SKELETON:
            o->state = o->p[3] ? 0 : 2;                  /* 0 lying, 1 rising, 2 walking */
            o->c = (s16)(o->p[0] * 4);                   /* wake delay */
            if (o->state == 2) o->flags |= OF_DEADLY;
            break;
        case OT_LEVER: case OT_SWITCH:
            o->state = (u8)obj_is_toggled(i);
            if (t == OT_SWITCH) { o->w = 32; o->h = 12; o->y += I2F(4); }
            break;
        case OT_ZAPH: case OT_ZAPV:
            /* x = column, y = row of the first node, p0 = beam length in tiles */
            o->x = I2F(r[1] * 16);
            o->y = I2F(r[2] * 16);
            o->state = o->p[4] && !obj_is_toggled(i);    /* on? */
            o->timer = o->p[1] == 0xFF ? 0 : o->p[1];
            if (o->p[1] == 0xFF) o->flags |= OF_ON;      /* always on */
            if (t == OT_ZAPH) { o->w = (s16)(16 * (o->p[0] + 2)); o->h = 16; }
            else { o->w = 16; o->h = (s16)(16 * (o->p[0] + 2)); }
            if (obj_is_toggled(i)) o->state = 0;
            break;
        case OT_DOOR: {
            int startsOpen = (o->p[0] & 0x80) != 0;
            int color = (o->p[0] & 0x7F) / 4;            /* 0 red .. 5 gray (data order) */
            static const u8 doorH[4] = { 48, 56, 40, 48 };
            o->b = (s16)color;
            o->h = doorH[(o->p[0] & 0x7F) % 4];
            o->w = 17;
            door_set_open(o, startsOpen ^ obj_is_toggled(i));
            break;
        }
        case OT_PLATFORM: {
            int v = o->p[0] < 11 ? o->p[0] : 0;
            int dir = o->p[1] >> 6, sp = o->p[1] & 63;
            s32 s = (s32)sp * 128 / 2;
            o->w = kPlatW[v];
            o->h = 24;
            if (dir == 0) o->dx = -s; else if (dir == 2) o->dx = s;
            else if (dir == 1) o->dy = -s; else o->dy = s;
            o->c = (s16)(o->dx ? 0 : 1);                 /* vertical? */
            o->state = (u8)(o->p[2] ^ obj_is_toggled(i)); /* moving? */
            o->a = (s16)o->dx; o->b = (s16)o->dy;
            o->flags |= OF_FLOOR;
            break;
        }
        case OT_BLOCKER:
            o->w = 40; o->h = 24;
            o->flags &= (u8)~OF_VISIBLE;
            break;
        case OT_FALLPLAT:
            o->w = 32; o->h = 16;
            o->flags |= OF_FLOOR;
            break;
        case OT_TRAPDOOR:
            o->w = 64; o->h = 16;
            if (obj_is_toggled(i)) o->state = 1;
            else o->flags |= OF_FLOOR;
            break;
        case OT_SECRET:
            o->w = 32; o->h = 32;
            o->flags &= (u8)~OF_VISIBLE;
            break;
        case OT_SIGN:
            if (o->p[1] & 1) o->flags &= (u8)~OF_VISIBLE;
            break;
        case OT_KEY:
            o->b = o->p[0];
            break;
        default:
            break;
        }
    }
}

/* ------------------------------------------------------------------ queries for hero.c */

int hero_blocked_by_door(s32 x0, s32 x1, s32 yTop, s32 yBot)
{
    int a = F2I(x0), b = F2I(x1);
    for (int i = 0; i < g_nobj; i++) {
        Obj *o = &g_obj[i];
        if (o->type != OT_DOOR || !(o->flags & OF_SOLID)) continue;
        int ox = F2I(o->x), oy = F2I(o->y);
        if (b > ox + 3 && a < ox + o->w - 3 && yBot > oy + o->a && yTop < oy + o->h) {
            /* try the keys */
            int color = o->b, item = -1;
            static const u8 map[6] = { ITEM_RED, ITEM_BLUE, ITEM_GREEN, ITEM_PURPLE, ITEM_YELLOW, 255 };
            /* data order of door colours: red, blue? -> follow the original type ranges */
            static const u8 dataColor[6] = { 0, 1, 2, 3, 4, 5 };
            (void)dataColor;
            if (color < 5) item = map[color];
            if (o->state == 0) {
                if (item >= 0 && G.items[item]) { G.items[item]--; o->state = 1; }
                else if (color < 5 && G.items[ITEM_MASTER]) { G.items[ITEM_MASTER]--; o->state = 1; }
                if (o->state == 1) {
                    obj_set_toggled(o->idx, !obj_is_toggled(o->idx));
                    sfx(SFX_DOOR);
                }
            }
            return 1;
        }
    }
    return 0;
}

Obj *platform_under(s32 x0, s32 x1, s32 yFeet, s32 vy)
{
    int a = F2I(x0), b = F2I(x1), y = F2I(yFeet), y2 = F2I(yFeet + vy);
    for (int i = 0; i < g_nobj; i++) {
        Obj *o = &g_obj[i];
        if (!(o->flags & OF_FLOOR) || !(o->flags & OF_ALIVE)) continue;
        int ox = F2I(o->x), oy = F2I(o->y);
        if (b > ox && a < ox + o->w && y <= oy + 2 && y2 >= oy - 1)
            return o;
    }
    return 0;
}

Obj *obj_at_hero(u8 type, int range)
{
    int hx = F2I(H.x), hy = F2I(H.y);
    for (int i = 0; i < g_nobj; i++) {
        Obj *o = &g_obj[i];
        if (o->type != type || !(o->flags & OF_ALIVE)) continue;
        int cx = F2I(o->x) + o->w / 2, by = F2I(o->y) + o->h;
        if (iabs(cx - hx) < range && iabs(by - hy) < 20) return o;
    }
    return 0;
}

/* ------------------------------------------------------------------ levers */

static void zappers_set(int mode)
{
    for (int i = 0; i < g_nobj; i++) {
        Obj *o = &g_obj[i];
        if (o->type != OT_ZAPH && o->type != OT_ZAPV) continue;
        int on = mode == 2 ? !obj_is_toggled(o->idx) : mode;
        obj_set_toggled(o->idx, !on);
        o->state = (u8)on;
    }
    G.zappersOn = (u8)(mode != 0);
}

static int act_on(Obj *t, int action)  /* action: 0 toggle, 1 open/start, 2 stop */
{
    switch (t->type) {
    case OT_DOOR: {
        int open = t->state != 0;
        int want = action == 0 ? !open : 1;
        if (want != open) {
            door_set_open(t, 0);
            t->state = want ? 1 : 3;     /* animate */
            if (!want) { t->a = t->h; t->flags |= OF_SOLID; }
            obj_set_toggled(t->idx, !obj_is_toggled(t->idx));
            sfx(SFX_DOOR);
            return 1;
        }
        return 0;
    }
    case OT_TRAPDOOR:
        if (t->state == 0) {
            t->state = 1;
            t->flags &= (u8)~OF_FLOOR;
            obj_set_toggled(t->idx, 1);
            sfx(SFX_DOOR);
            return 1;
        }
        return 0;
    case OT_ZAPH: case OT_ZAPV: {
        int on = action == 0 ? !t->state : action == 1;
        t->state = (u8)on;
        obj_set_toggled(t->idx, !on);
        return 1;
    }
    case OT_PLATFORM: {
        int mv = action == 0 ? !t->state : action == 1;
        t->state = (u8)mv;
        obj_set_toggled(t->idx, mv != t->p[2]);
        return 1;
    }
    case OT_SKELETON:
        if (t->state == 0) { t->state = 1; t->timer = 40; }
        return 1;
    }
    return 0;
}

static Obj *target_of(Obj *lever)
{
    u8 ti = lever->p[1];
    if (ti == 0xFF) return 0;
    for (int i = 0; i < g_nobj; i++)
        if (g_obj[i].idx == ti) return &g_obj[i];
    return 0;
}

static void gray_doors(int mode)   /* 0 open, 1 close, 2 toggle */
{
    for (int i = 0; i < g_nobj; i++) {
        Obj *o = &g_obj[i];
        if (o->type == OT_DOOR && o->b == 5) {
            int open = o->state != 0;
            if (mode == 0 && !open) act_on(o, 1);
            else if (mode == 1 && open) act_on(o, 0);
            else if (mode == 2) act_on(o, 0);
        }
    }
}

static void lever_action(Obj *o, int isSwitch)
{
    u8 a = o->p[0];
    Obj *t = target_of(o);
    if (!isSwitch) {
        switch (a) {
        case 0: if (t) act_on(t, 0); break;
        case 1: if (t) { t->dx = -t->dx; t->dy = -t->dy; } break;
        case 2: for (int i = 0; i < g_nobj; i++) if (g_obj[i].type == OT_PLATFORM) { g_obj[i].dx = -g_obj[i].dx; g_obj[i].dy = -g_obj[i].dy; } break;
        case 3: G.conveyorDir = (s8)-G.conveyorDir; break;
        case 4: for (int i = 0; i < g_nobj; i++) if (g_obj[i].type == OT_PLATFORM) act_on(&g_obj[i], 0); break;
        case 5: G.conveyorsOn = !G.conveyorsOn; break;
        case 6: zappers_set(2); break;
        case 7: G.goldOn = !G.goldOn; G.silverOn = !G.silverOn; G.dirty = 1; break;
        case 8: for (int i = 0; i < g_nobj; i++) if (g_obj[i].type == OT_TRAPDOOR) act_on(&g_obj[i], 1); break;
        case 9: gray_doors(0); break;
        case 10: gray_doors(2); break;
        case 11: break;
        }
    } else {
        switch (a) {
        case 0: if (t) act_on(t, 1); break;
        case 1: if (t) act_on(t, 1); break;
        case 2: if (t) act_on(t, 2); break;
        case 3: G.conveyorDir = 1; break;
        case 4: G.conveyorDir = -1; break;
        case 5: for (int i = 0; i < g_nobj; i++) if (g_obj[i].type == OT_PLATFORM) act_on(&g_obj[i], 1); break;
        case 6: for (int i = 0; i < g_nobj; i++) if (g_obj[i].type == OT_PLATFORM) act_on(&g_obj[i], 2); break;
        case 7: G.conveyorsOn = 1; break;
        case 8: G.conveyorsOn = 0; break;
        case 9: zappers_set(1); break;
        case 10: zappers_set(0); break;
        case 11: G.silverOn = 1; G.goldOn = 0; G.dirty = 1; break;
        case 12: G.silverOn = 0; G.goldOn = 1; G.dirty = 1; break;
        case 13: for (int i = 0; i < g_nobj; i++) if (g_obj[i].type == OT_TRAPDOOR) act_on(&g_obj[i], 1); break;
        case 14: gray_doors(0); break;
        case 15: gray_doors(1); break;
        case 22: for (int i = 0; i < g_nobj; i++) if (g_obj[i].type == OT_SKELETON) act_on(&g_obj[i], 1); break;
        default: break;
        }
    }
}

void lever_pull(Obj *o, int silently)
{
    if ((o->p[2] & 4) && o->state) { if (!silently) sfx(SFX_THUD); return; }   /* one-shot, used */
    o->state ^= 1;
    if (!(o->p[2] & 1)) obj_set_toggled(o->idx, o->state);
    lever_action(o, o->type == OT_SWITCH);
    if (!silently) sfx(SFX_LEVER);
}

/* ------------------------------------------------------------------ pickups */

static int add_item(int item)
{
    int total = 0;
    for (int i = 0; i < 7; i++) total += G.items[i];
    if (total >= (G.hasBackpack ? 8 : 6)) return 0;
    G.items[item]++;
    return 1;
}

static void puff_at(Obj *o)
{
    if (g_nobj >= MAX_OBJ) return;
    Obj *p = &g_obj[g_nobj++];
    mem_set(p, 0, sizeof *p);
    p->type = OT_PUFF;
    p->idx = 255;
    p->x = o->x + I2F(o->w / 2 - 16);
    p->y = o->y + I2F(o->h / 2 - 8);
    p->w = 32; p->h = 16;
    p->timer = 20;
    p->flags = OF_ALIVE | OF_VISIBLE;
}

static void pickup(Obj *o)
{
    switch (o->type) {
    case OT_SHIELD: if (!add_item(ITEM_SHIELD)) return; sfx(SFX_ITEM); break;
    case OT_KEY: if (!add_item(o->b < 6 ? o->b : 0)) return; sfx(SFX_KEY); break;
    case OT_BACKPACK:
        if (G.hasBackpack) G.score += 500;
        G.hasBackpack = 1;
        sfx(SFX_ITEM);
        break;
    case OT_LANTERN: G.hasLantern = 1; sfx(SFX_ITEM); G.dirty = 1; break;
    case OT_MAP: {
        for (unsigned i = 0; i < mansion_count(G.mansion) && i < MAX_ROOMS; i++)
            if (!g_roomVisited[i]) g_roomVisited[i] = 2;
        sfx(SFX_ITEM);
        break;
    }
    case OT_GEM: G.score += o->p[0] ? 200 : 100; sfx(SFX_GEM); break;
    case OT_COIN: G.score += o->p[0] ? 25 : 50; sfx(SFX_COIN); break;
    case OT_SECRET: G.secretsFound++; sfx(SFX_SECRET); G.flash = 8; break;
    default: return;
    }
    obj_gone(o);
}

/* ------------------------------------------------------------------ enemies */

static int solid_cell(int px, int py)
{
    return cell_is_floor(cell(py >> 4, px >> 4)) || cell(py >> 4, px >> 4) == C_LADDER;
}

static void walker(Obj *o, int turnAtLedges)
{
    int x0, y0, x1, y1;
    /* gravity */
    o->dy += 111;                                   /* 0.43 */
    if (o->dy > I2F(8)) o->dy = I2F(8);
    o->y += o->dy;
    obj_box(o, &x0, &y0, &x1, &y1);
    int fx0 = x0 + o->w / 4, fx1 = x1 - o->w / 4;
    if (o->dy > 0 && (cell_is_floor(cell(y1 >> 4, fx0 >> 4)) || cell_is_floor(cell(y1 >> 4, fx1 >> 4)) ||
                      platform_under(I2F(fx0), I2F(fx1), I2F(y1) - o->dy, o->dy))) {
        o->y = I2F((y1 >> 4) * 16 - o->h);
        Obj *p = platform_under(I2F(fx0), I2F(fx1), I2F(y1) - o->dy, o->dy);
        if (p) { o->y = p->y - I2F(o->h); o->x += p->dx; }
        o->dy = 0;
        o->state = 1;   /* on the ground */
    }
    o->x += o->dx;
    obj_box(o, &x0, &y0, &x1, &y1);
    int front = o->dx > 0 ? x1 - o->w / 4 : x0 + o->w / 4;
    int turn = cell_is_wall(cell((y1 - 6) >> 4, front >> 4));
    if (turnAtLedges && o->dy == 0 && !solid_cell(front, y1 + 2) &&
        !platform_under(I2F(front - 2), I2F(front + 2), I2F(y1), 256))
        turn = 1;
    if (x0 + o->w / 4 < 0 || x1 - o->w / 4 > 640) turn = 1;
    if (turn) { o->x -= o->dx; o->dx = -o->dx; }
    if (o->dx > 0) o->flags |= OF_FLIP; else if (o->dx < 0) o->flags &= (u8)~OF_FLIP;
    if (cell((y1 - 2) >> 4, (x0 + x1) >> 5) == C_LAVA) { puff_at(o); o->flags &= (u8)~OF_ALIVE; }
}

static void flyer(Obj *o)
{
    int x0, y0, x1, y1;
    o->x += o->dx;
    if (o->type == OT_REDRAVEN) {
        /* sine wave: amplitude p1, angle step p2 (degrees*?) */
        extern const s8 g_sin64[64];
        o->b = (s16)(o->b + o->p[2]);
        int ang = (o->b / 6) & 63;
        o->y = I2F(o->a + (g_sin64[ang] * o->p[1]) / 127);
    }
    obj_box(o, &x0, &y0, &x1, &y1);
    int front = o->dx > 0 ? x1 - 6 : x0 + 6;
    int ignore = o->type == OT_REDRAVEN && o->p[3];
    if ((!ignore && cell_is_wall(cell((y0 + y1) >> 5, front >> 4))) || x0 < 0 || x1 > 640) {
        o->x -= o->dx;
        o->dx = -o->dx;
    }
    if (o->dx > 0) o->flags |= OF_FLIP; else o->flags &= (u8)~OF_FLIP;
}

static void eyeball(Obj *o)
{
    int x0, y0, x1, y1;
    o->dy += 55;                                    /* 0.217 */
    o->y += o->dy;
    obj_box(o, &x0, &y0, &x1, &y1);
    if (o->dy > 0 && cell_is_floor(cell(y1 >> 4, (x0 + x1) >> 5))) {
        o->y = I2F((y1 >> 4) * 16 - o->h);
        if (o->c == 0) o->c = (s16)(o->dy > I2F(7) ? o->dy : I2F(7));
        o->dy = -o->c;
        o->timer = 6;                               /* squish */
        sfx(SFX_SPLASH);
    }
    o->x += o->dx;
    obj_box(o, &x0, &y0, &x1, &y1);
    int front = o->dx > 0 ? x1 - 4 : x0 + 4;
    if (cell_is_wall(cell((y0 + y1) >> 5, front >> 4)) || x0 < 0 || x1 > 640) { o->x -= o->dx; o->dx = -o->dx; }
    if (o->timer) o->timer--;
}

static void medusa(Obj *o)
{
    int cx = F2I(o->x) + o->w / 2, cy = F2I(o->y) + o->h / 2;
    int hx = F2I(H.x), hy = F2I(H.y) - HERO_H / 2;
    int dx = hx - cx, dy = hy - cy;
    int dist = iabs(dx) + iabs(dy);
    if (dist < 1) dist = 1;
    s32 speed = (s32)o->a * 256 / 20;               /* pixels/frame * 256 */
    if (H.dead) speed = 0;
    o->dx = dx * speed / dist;
    o->dy = dy * speed / dist;
    o->x += o->dx;
    o->y += o->dy;
    if (o->dx > 0) o->flags |= OF_FLIP; else o->flags &= (u8)~OF_FLIP;
    if ((G.frame + o->idx * 17) % 200 == 0) sfx(SFX_HISS);
}

static void small_spider(Obj *o)
{
    int y1 = F2I(o->y) + o->h, x = F2I(o->x) + o->w / 2;
    switch (o->state) {
    case 0: /* dropping */
        o->dy += (s32)o->p[0] * 256 / 100 + 8;
        if (o->dy > (s32)o->p[2] * 256 / 20 + 64) o->dy = (s32)o->p[2] * 256 / 20 + 64;
        o->y += o->dy;
        y1 = F2I(o->y) + o->h;
        if (cell_is_floor(cell(y1 >> 4, x >> 4)) || y1 >= 430 || cell((y1 + 24) >> 4, x >> 4) == C_LAVA ||
            o->y > I2F(o->a + 16 * 8 + (o->idx & 3) * 16)) {
            o->state = 1;
        }
        break;
    case 1: /* climbing */
        o->dy = -(s32)(o->p[3] ? o->p[3] : 6) * 256 / 6;
        o->y += o->dy;
        if (F2I(o->y) <= o->a) { o->y = I2F(o->a); o->state = 2; o->timer = o->p[4] ? o->p[4] : 30; }
        break;
    case 2: /* waiting */
        if (o->timer) o->timer--;
        else { o->state = 0; o->dy = 0; }
        break;
    }
}

static void big_spider(Obj *o)
{
    int cx = F2I(o->x) + o->w / 2;
    switch (o->state) {
    case 0:
        o->y += 460;    /* 1.8 */
        if (cell_is_floor(cell((F2I(o->y) + o->h) >> 4, cx >> 4)) || F2I(o->y) + o->h > 430) o->state = 1;
        break;
    case 1:
        o->y -= 154;    /* 0.6 */
        if (F2I(o->y) <= o->a) { o->y = I2F(o->a); o->state = 2; o->timer = 60; }
        break;
    case 2:
        if (o->timer) o->timer--; else o->state = 3;
        break;
    case 3: /* watching for prey */
        if (!H.dead && iabs(F2I(H.x) - cx) < 50 && F2I(H.y) > F2I(o->y)) o->state = 0;
        break;
    }
}

static void fish(Obj *o)
{
    if (o->state == 0) {
        if (o->timer) { if (G.frame & 1) o->timer--; return; }
        o->state = 1;
        o->dy = -(s32)o->p[2] * 256 / 3;
        sfx(SFX_SPLASH);
    }
    o->dy += (s32)(o->p[3] ? o->p[3] : 6) * 256 / 20;
    o->y += o->dy;
    if (o->dy > 0 && F2I(o->y) >= o->a) {
        o->y = I2F(o->a);
        o->state = 0;
        o->timer = o->p[1];
    }
}

static void skeleton(Obj *o)
{
    int hx = F2I(H.x), cx = F2I(o->x) + o->w / 2;
    switch (o->state) {
    case 0: /* lying in a heap */
        if (o->p[3] == 1) { if (o->c-- <= 0) { o->state = 1; o->timer = 40; } }
        else if (o->p[3] == 2) { if (iabs(hx - cx) + iabs(F2I(H.y) - F2I(o->y) - o->h) < o->p[1] * 4) { o->state = 1; o->timer = 40; } }
        else if (o->p[3] == 3) { if (iabs(hx - cx) < o->p[1] * 4) o->p[3] = 1; }
        break;
    case 1: /* getting up */
        if (o->timer) o->timer--;
        else { o->state = 2; o->flags |= OF_DEADLY; sfx(SFX_HISS); }
        break;
    default: {
        s32 sp = (s32)o->p[2] * 128;     /* speed/2 */
        if (sp < 128) sp = 128;
        if (H.dead) o->dx = 0;
        else if (hx < cx - 2) o->dx = -sp;
        else if (hx > cx + 2) o->dx = sp;
        else o->dx = 0;
        s32 keep = o->dx;
        walker(o, 0);
        if (keep && o->dx == -keep) o->dx = 0;  /* don't bounce off walls: just wait */
        if (keep > 0) o->flags |= OF_FLIP; else if (keep < 0) o->flags &= (u8)~OF_FLIP;
        break;
    }
    }
}

static void platform(Obj *o)
{
    s32 ox = o->x, oy = o->y;
    o->dx = 0;
    if (!o->state) return;
    s32 vx = o->a, vy = o->b;
    o->x += vx;
    o->y += vy;
    int x0, y0, x1, y1, hit = 0;
    obj_box(o, &x0, &y0, &x1, &y1);
    if (x0 < 0 || x1 > 640 || y0 < 0 || y1 > 432) hit = 1;
    for (int i = 0; i < g_nobj && !hit; i++) {
        Obj *b = &g_obj[i];
        if (b->type != OT_BLOCKER) continue;
        int bx = F2I(b->x), by = F2I(b->y);
        if (x1 > bx && x0 < bx + b->w && y1 > by && y0 < by + b->h) hit = 1;
    }
    if (!hit) {
        int cy = (y0 + y1) >> 1;
        if (vx > 0 && cell_is_wall(cell(cy >> 4, x1 >> 4))) hit = 1;
        if (vx < 0 && cell_is_wall(cell(cy >> 4, x0 >> 4))) hit = 1;
        if (vy > 0 && cell_is_wall(cell(y1 >> 4, (x0 + x1) >> 5))) hit = 1;
        if (vy < 0 && cell_is_wall(cell(y0 >> 4, (x0 + x1) >> 5))) hit = 1;
    }
    if (hit) {
        o->x = ox; o->y = oy;
        o->a = (s16)-o->a; o->b = (s16)-o->b;
        vx = 0;
    }
    o->dx = o->x - ox;
}

static void fallplat(Obj *o)
{
    o->dx = 0;
    if (o->state == 0) {
        if (H.onPlatform && &g_obj[H.platformIdx] == o) { o->state = 1; o->timer = 24; }
    } else if (o->state == 1) {
        if (o->timer) o->timer--; else { o->state = 2; o->dy = 0; }
    } else {
        o->dy += 64;
        o->y += o->dy;
        if (F2I(o->y) > 440) o->flags &= (u8)~(OF_ALIVE | OF_FLOOR);
    }
}

static void zapper(Obj *o)
{
    if (o->flags & OF_ON) { o->state = !obj_is_toggled(o->idx); return; }
    if (obj_is_toggled(o->idx)) { o->state = 0; return; }
    if (G.frame & 1) return;
    if (o->timer) { o->timer--; return; }
    o->state ^= 1;
    o->timer = o->state ? o->p[2] : o->p[3];
    if (o->state) sfx(SFX_ZAP);
}

static void door(Obj *o)
{
    if (o->state == 1) {            /* opening: slide up */
        o->a = (s16)(o->a + 1 + (o->a >> 3));
        if (o->a >= o->h) { o->a = o->h; o->state = 2; o->flags &= (u8)~OF_SOLID; }
    } else if (o->state == 3) {     /* closing */
        o->a = (s16)(o->a - 2);
        o->flags |= OF_SOLID;
        if (o->a <= 0) { o->a = 0; o->state = 0; }
    }
}

/* ------------------------------------------------------------------ update */

void objects_update(void)
{
    for (int i = 0; i < g_nobj; i++) {
        Obj *o = &g_obj[i];
        if (!(o->flags & OF_ALIVE)) continue;
        o->frame++;
        switch (o->type) {
        case OT_SKULLSPIDER: walker(o, 1); break;
        case OT_SCORPION: walker(o, 0); break;
        case OT_SNAKE1: case OT_SNAKE2: walker(o, 1); break;
        case OT_EYEBALL: eyeball(o); break;
        case OT_BLUERAVEN: case OT_REDRAVEN: flyer(o); break;
        case OT_MEDUSA1: case OT_MEDUSA2: medusa(o); break;
        case OT_SMALLSPIDER: small_spider(o); break;
        case OT_BIGSPIDER: big_spider(o); break;
        case OT_FISH: fish(o); break;
        case OT_SKELETON: skeleton(o); break;
        case OT_PLATFORM: platform(o); break;
        case OT_FALLPLAT: fallplat(o); break;
        case OT_ZAPH: case OT_ZAPV: zapper(o); break;
        case OT_DOOR: door(o); break;
        case OT_PUFF: if (o->timer) o->timer--; else o->flags &= (u8)~OF_ALIVE; break;
        default: break;
        }
        if (is_enemy(o->type) && (F2I(o->y) > 470 || F2I(o->y) < -120)) o->flags &= (u8)~OF_ALIVE;
    }
}

/* contact with Jack; returns 1 if Jack died */
int objects_touch_hero(void)
{
    if (H.dead) return 1;
    for (int i = 0; i < g_nobj; i++) {
        Obj *o = &g_obj[i];
        if (!(o->flags & OF_ALIVE)) continue;
        u8 t = o->type;
        if (is_enemy(t)) {
            if (!(o->flags & OF_DEADLY)) continue;
            if (t == OT_FISH && o->state == 0) continue;
            if (!hero_overlap(o, o->w / 5)) continue;
            if (G.items[ITEM_SHIELD]) {
                G.items[ITEM_SHIELD]--;
                sfx(SFX_SHIELD);
                puff_at(o);
                if (t != OT_MEDUSA2) obj_gone(o);
                o->flags &= (u8)~OF_ALIVE;
                G.score += 100;
                continue;
            }
            hero_kill(t == OT_MEDUSA1 || t == OT_MEDUSA2 ? 2 : (t == OT_SMALLSPIDER || t == OT_BIGSPIDER) ? 5 : 1);
            return 1;
        }
        if ((t == OT_ZAPH || t == OT_ZAPV) && o->state) {
            int x0 = F2I(o->x) + 4, y0 = F2I(o->y) + 4, x1 = F2I(o->x) + o->w - 4, y1 = F2I(o->y) + o->h - 4;
            if (t == OT_ZAPH) { x0 += 12; x1 -= 12; } else { y0 += 12; y1 -= 12; }
            int hx = F2I(H.x), hy = F2I(H.y);
            if (hx + 6 > x0 && hx - 6 < x1 && hy > y0 && hy - HERO_H + 8 < y1) { hero_kill(6); return 1; }
            continue;
        }
        if ((t >= OT_SHIELD && t <= OT_MAP) || t == OT_KEY || t == OT_GEM || t == OT_COIN || t == OT_SECRET) {
            if (hero_overlap(o, 2)) pickup(o);
            continue;
        }
        if (t == OT_TREASURE && hero_overlap(o, 4)) {
            obj_gone(o);
            G.score += 5000;
            sfx(SFX_TREASURE);
            G.mode = MODE_WIN;
            G.modeTimer = 0;
            return 0;
        }
        if (t == OT_EXIT && hero_overlap(o, 8) && (G.joy & J_UP) && H.onGround) {
            sfx(SFX_WIN);
            G.mode = MODE_WIN;
            G.modeTimer = 0;
            return 0;
        }
    }
    /* coins and gems in the grid */
    {
        int hx = F2I(H.x), hy = F2I(H.y);
        for (int r = (hy - HERO_H + 6) >> 4; r <= (hy - 2) >> 4; r++) {
            for (int c = (hx - 9) >> 4; c <= (hx + 9) >> 4; c++) {
                u8 k = cell(r, c);
                if (k == C_COIN50 || k == C_COIN25) coin_take(r, c);
                else {
                    /* gems are 2x2: the marker is the top-left cell */
                    for (int dr = 0; dr <= 1; dr++) for (int dc = 0; dc <= 1; dc++) {
                        u8 g = cell(r - dr, c - dc);
                        if (g == C_GEM100 || g == C_GEM200) coin_take(r - dr, c - dc);
                    }
                }
            }
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ drawing */

static const u8 kDoorCol[6] = { 0x44, 0x86, 0xC6, 0x66, 0x1C, 0x08 };
static const u8 kKeyCol[6] = { 0x46, 0x88, 0xC8, 0x68, 0x1E, 0x0E };


static void add_obj(Obj *o, int art, int prio)
{
    int x = F2I(o->x), y = F2I(o->y);
    const Art *a = &g_art[art];
    /* centre the art on the original frame, feet on its bottom */
    int sx = (x + o->w / 2) / 4 - 4;
    int line = ((y + o->h) * 3) / 8 - a->h;
    spr_add(sx, line, art, (o->flags & OF_FLIP) != 0, prio);
}

void objects_draw(void)
{
    int dark = (G.roomFlags & RF_DARK) && !G.hasLantern;
    int hx = F2I(H.x), hy = F2I(H.y);
    for (int i = 0; i < g_nobj; i++) {
        Obj *o = &g_obj[i];
        if (!(o->flags & OF_ALIVE) || !(o->flags & OF_VISIBLE)) continue;
        if (dark) {
            int cx = F2I(o->x) + o->w / 2, cy = F2I(o->y) + o->h / 2;
            if (iabs(cx - hx) > 110 || iabs(cy - hy + 20) > 90) continue;
        }
        int anim = (o->frame >> 3) & 1;
        Spr *s;
        switch (o->type) {
        case OT_SKULLSPIDER: add_obj(o, anim ? ART_SKULLSPIDER2 : ART_SKULLSPIDER1, 40); break;
        case OT_SCORPION: add_obj(o, anim ? ART_SCORPION2 : ART_SCORPION1, 40); break;
        case OT_EYEBALL: add_obj(o, o->timer ? ART_EYEBALL2 : ART_EYEBALL1, 40); break;
        case OT_BLUERAVEN: add_obj(o, anim ? ART_RAVEN2 : ART_RAVEN1, 40); break;
        case OT_REDRAVEN: add_obj(o, anim ? ART_REDRAVEN2 : ART_REDRAVEN1, 40); break;
        case OT_SNAKE1: case OT_SNAKE2: add_obj(o, anim ? ART_SNAKE2 : ART_SNAKE1, 40); break;
        case OT_MEDUSA1: case OT_MEDUSA2: add_obj(o, anim ? ART_MEDUSA2 : ART_MEDUSA1, 45); break;
        case OT_SMALLSPIDER: {
            add_obj(o, ART_SMALLSPIDER, 40);
            /* the thread: one pixel from the top position down to the spider */
            int x = (F2I(o->x) + o->w / 2) / 4;
            int top = (o->a * 3) / 8, bot = ((F2I(o->y) + o->h) * 3) / 8 - g_art[ART_SMALLSPIDER].h;
            if (bot - top > 1) {
                s = spr_last();
                if (s) { s->line = (s16)top; s->h = (u8)(bot - top + g_art[ART_SMALLSPIDER].h); s->gfxp = 0; s->art = ART_SMALLSPIDER; s->clipTop = -1000; }
                /* draw as thread + spider via a custom row buffer */
                extern u8 g_threadBuf[2][80], g_threadCol[2][80];
                static u8 which;
                which ^= 1;
                int h = bot - top + g_art[ART_SMALLSPIDER].h;
                if (h > 80) h = 80;
                for (int k = 0; k < h; k++) {
                    int ar = k - (bot - top);
                    if (ar >= 0) { g_threadBuf[which][k] = g_art[ART_SMALLSPIDER].gfx[ar]; g_threadCol[which][k] = g_art[ART_SMALLSPIDER].col[ar]; }
                    else { g_threadBuf[which][k] = 0x10; g_threadCol[which][k] = 0x0A; }
                }
                if (s) { s->gfxp = g_threadBuf[which]; s->colp = g_threadCol[which]; s->h = (u8)h; s->x = (s16)(x - 4); }
            }
            break;
        }
        case OT_BIGSPIDER: add_obj(o, ART_BIGSPIDER, 40); if ((s = spr_last())) { s->nusiz = 5; s->ch = 2; s->x -= 4; } break;
        case OT_FISH: if (o->state) add_obj(o, ART_FISH1, 40); break;
        case OT_SKELETON:
            if (o->state == 0) add_obj(o, ART_SKELETONPILE, 30);
            else if (o->state == 1) add_obj(o, (o->timer >> 2) & 1 ? ART_SKELETONPILE : ART_SKELETON1, 35);
            else add_obj(o, anim ? ART_SKELETON2 : ART_SKELETON1, 40);
            break;
        case OT_LEVER: add_obj(o, o->state ? ART_LEVER_R : ART_LEVER_L, 20); break;
        case OT_SWITCH: add_obj(o, o->state ? ART_BRICKSWITCH_DOWN : ART_BRICKSWITCH, 20); break;
        case OT_ZAPH: case OT_ZAPV: {
            /* the two nodes */
            int x = F2I(o->x), y = F2I(o->y);
            int line0 = (y * 3) / 8 + 3;
            spr_add(x / 4 - 2, line0, ART_ZAPNODE, 0, 25);
            if (o->type == OT_ZAPH) spr_add((x + o->w - 16) / 4 - 2, line0, ART_ZAPNODE, 0, 25);
            else spr_add(x / 4 - 2, ((y + o->h - 16) * 3) / 8 + 3, ART_ZAPNODE, 0, 25);
            break;
        }
        case OT_SHIELD: add_obj(o, ART_SHIELD, 30); break;
        case OT_BACKPACK: add_obj(o, ART_BACKPACK, 30); break;
        case OT_LANTERN: add_obj(o, ART_LANTERN, 30); break;
        case OT_MAP: add_obj(o, ART_MAPITEM, 30); break;
        case OT_SIGN: add_obj(o, ART_SIGN, 15); break;
        case OT_KEY: add_obj(o, ART_KEY, 32); if ((s = spr_last())) s->colOverride = kKeyCol[o->b < 6 ? o->b : 0]; break;
        case OT_GEM: add_obj(o, o->p[0] ? ART_GEM200 : ART_GEM100, 30); break;
        case OT_COIN: add_obj(o, ART_SPARKLE, 25); break;
        case OT_DOOR:
            if (o->a >= o->h) break;
            add_obj(o, ART_DOOR, 35);
            if ((s = spr_last())) {
                s->colOverride = kDoorCol[o->b < 6 ? o->b : 5];
                s->clipTop = (s16)(s->line + (o->a * 3) / 8);
            }
            break;
        case OT_PLATFORM:
            add_obj(o, ART_PLATFORM, 34);
            if ((s = spr_last())) { s->nusiz = 5; s->ch = 2; s->x = (s16)(F2I(o->x) / 4); s->line = (s16)((F2I(o->y) * 3) / 8); }
            break;
        case OT_FALLPLAT:
            add_obj(o, ART_FALLPLAT, 34);
            if ((s = spr_last())) { s->ch = 2; s->x = (s16)(F2I(o->x) / 4 + ((o->state == 1) ? ((o->timer >> 1) & 1) : 0)); s->line = (s16)((F2I(o->y) * 3) / 8); }
            break;
        case OT_TRAPDOOR:
            if (o->state == 0) {
                add_obj(o, ART_PLATFORM, 33);
                if ((s = spr_last())) { s->nusiz = 7; s->ch = 2; s->x = (s16)(F2I(o->x) / 4); s->line = (s16)((F2I(o->y) * 3) / 8); s->gfx = 0xF0; s->colOverride = 0xF4; s->h = 3; }
            }
            break;
        case OT_PEDESTAL: add_obj(o, ART_PEDESTAL, 15); break;
        case OT_TREASURE: add_obj(o, o->p[0] & 1 ? ART_TREASURE2 : ART_TREASURE1, 50); break;
        case OT_EXIT: add_obj(o, ART_EXIT, 15); break;
        case OT_PUFF: add_obj(o, ART_PUFF, 50); break;
        default: break;
        }
    }
}

/* zapper beams go into the playfield */
void zappers_draw_pf(u8 (*pf)[6][6])
{
    (void)pf;
}
