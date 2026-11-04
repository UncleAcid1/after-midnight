/* hero.c - Jack: walking, jumping, falling, ladders, vines, poles, conveyors,
 * room exits and death. Works in the original's pixels (640x432 rooms, 16-pixel
 * tiles) in 24.8 fixed point, with the original's speeds:
 *   walk 2.5, jump -9.8 + 0.55/frame (+1.3 gravity), fall +1.3 up to 12, climb 2.2
 *   a fall of 7 tiles or more kills, 5-6 tiles stuns. */
#include "game.h"
#include "art.h"

#define WALK      640       /* 2.5 */
#define JUMP_H    691       /* 2.5 * 1.08 */
#define JUMP_V0   (-2176)   /* -9.8 + 1.3 */
#define JUMP_ACC  141       /* 0.55 */
#define GRAV      333       /* 1.3 */
#define FALL_MAX  3072      /* 12 */
#define CLIMB     563       /* 2.2 */
#define POLE_V    900
#define CONVEYOR  384       /* 1.5 */

Hero H;
u8 g_pfPriority;

enum { A_STAND, A_WALK, A_JUMP, A_FALL, A_CLIMB, A_VINE, A_POLE, A_PULL, A_PUSHUP, A_DEAD, A_HURT };
enum { D_NONE, D_COLLAPSE, D_STONE, D_LAVA, D_FALL, D_SPIDER, D_ZAP };

int cell_is_wall(u8 k)
{
    switch (k) {
    case C_WALL: case C_CONVL: case C_CONVR: return 1;
    case C_GOLD: return G.goldOn;
    case C_SILVER: return G.silverOn;
    default: return 0;
    }
}

int cell_is_floor(u8 k)
{
    switch (k) {
    case C_WALL: case C_CONVL: case C_CONVR: case C_VINETOP: case C_TRAP: return 1;
    case C_GOLD: return G.goldOn;
    case C_SILVER: return G.silverOn;
    case C_DISAP: return G.disapMode != 2;
    case C_SABER: return G.saberOn;
    default: return 0;
    }
}

static int ladder_top(int r, int c)
{
    return cell(r, c) == C_LADDER && cell(r - 1, c) != C_LADDER;
}

/* is there a floor at pixel row boundary 'row' (feet at row*16) under x0..x1? */
static int floor_under(int row, int x0, int x1, int fromLadder)
{
    for (int c = x0 >> 4; c <= (x1 >> 4); c++) {
        u8 k = cell(row, c);
        if (cell_is_floor(k)) return 1;
        if (!fromLadder && ladder_top(row, c)) return 1;
    }
    return 0;
}

static int wall_at(int px, int y0, int y1)
{
    int c = px >> 4;
    for (int r = y0 >> 4; r <= (y1 >> 4); r++)
        if (cell_is_wall(cell(r, c))) return 1;
    return 0;
}

static int cell_any(u8 k, int x0, int y0, int x1, int y1)
{
    if (x0 < 0) x0 = 0;
    for (int r = y0 >> 4; r <= (y1 >> 4); r++)
        for (int c = x0 >> 4; c <= (x1 >> 4); c++)
            if (cell(r, c) == k) return 1;
    return 0;
}

void hero_reset_at(s32 x, s32 y, u8 facing)
{
    u8 f = facing;
    mem_set(&H, 0, sizeof H);
    H.x = x;
    H.y = y;
    H.facing = f;
    H.onGround = 1;
    H.canJump = 1;
    H.lastGroundY = (s16)F2I(y);
    H.startX = x;
    H.startY = y;
    H.startFacing = f;
}

void hero_kill(u8 type)
{
    if (H.dead) return;
    H.dead = 1;
    H.deathType = type;
    H.deathTimer = 0;
    H.anim = A_DEAD;
    H.vx = 0;
    H.climbing = 0;
    G.mode = MODE_DEAD;
    G.modeTimer = 0;
    G.shake = 8;
    sfx(type == D_ZAP ? SFX_ZAP : SFX_DIE);
}

/* change rooms; returns 1 if there was a room */
static int exit_room(int dr, int dc)
{
    int idx = room_find(G.mansion, G.roomRow + dr, G.roomCol + dc);
    if (idx < 0) return 0;
    H.x -= I2F(dc * 640);
    H.y -= I2F(dr * 432);
    H.lastGroundY = (s16)(H.lastGroundY - dr * 432);
    room_load((unsigned)idx);
    H.startX = H.x;
    H.startY = H.y;
    H.startFacing = H.facing;
    H.onPlatform = 0;
    return 1;
}

static void check_room_edges(void)
{
    int x = F2I(H.x), y = F2I(H.y);
    if (x < 0 && H.vx <= 0) {
        if (!exit_room(0, -1)) H.x = 0;
    } else if (x >= 640 && H.vx >= 0) {
        if (!exit_room(0, 1)) H.x = I2F(639);
    }
    y = F2I(H.y);
    if (y - HERO_H / 2 < 0 && H.vy < 0 && (H.climbing || !H.jumping)) {
        if (!exit_room(-1, 0)) H.y = I2F(HERO_H / 2);
    } else if (y - 20 >= 432 && H.vy > 0) {
        if (!exit_room(1, 0)) {
            if (y > 432 + 100) hero_kill(D_FALL);
        }
    }
}

static void land(int row)
{
    int fallen = row * 16 - H.lastGroundY + 8;
    int tiles = fallen >> 4;
    H.y = I2F(row * 16);
    H.vy = 0;
    H.onGround = 1;
    if (H.jumping) H.jumping = 0;
    H.lastGroundY = (s16)(row * 16);
    if (tiles >= 7) {
        hero_kill(D_FALL);
        return;
    }
    if (tiles >= 5) {
        H.animTimer = tiles == 5 ? 15 : 24;
        H.anim = A_HURT;
        sfx(SFX_THUD);
    } else if (tiles >= 2) {
        sfx(SFX_LAND);
    }
    H.vx = 0;
}

static void start_climb(int ladderCol)
{
    /* centre on the ladder: find its left edge */
    int c = ladderCol;
    while (cell((F2I(H.y) - 8) >> 4, c - 1) == C_LADDER || cell(F2I(H.y) >> 4, c - 1) == C_LADDER) {
        c--;
        if (ladderCol - c > 2) break;
    }
    int w = 1;
    while (w < 3 && (cell((F2I(H.y) - 8) >> 4, c + w) == C_LADDER || cell(F2I(H.y) >> 4, c + w) == C_LADDER)) w++;
    H.x = I2F(c * 16 + w * 8);
    H.climbing = 1;
    H.anim = A_CLIMB;
    H.jumping = 0;
    H.onGround = 0;
    H.vx = H.vy = 0;
    H.onPlatform = 0;
}

static void update_climb(u8 joy)
{
    int x = F2I(H.x), c = x >> 4;
    int dy = (joy & J_DOWN) ? CLIMB : (joy & J_UP) ? -CLIMB : 0;
    int oldy = F2I(H.y);
    H.vy = dy;
    H.vx = 0;
    if (dy) H.frame++;
    if (dy < 0) {
        H.y += dy;
        int y = F2I(H.y);
        /* climbed above the top rung: stand on the ladder top */
        int r = (y - 1) >> 4;
        if (cell(r, c) != C_LADDER && cell(r, c - 1) != C_LADDER && cell(r, c + 1) != C_LADDER) {
            int top = (oldy - 1) >> 4;
            if (y >> 4 != oldy >> 4 || cell(r + 1, c) == C_LADDER) {
                H.y = I2F((top) * 16 + 16 * ((y & 15) ? 1 : 0));
                H.y = I2F(((y + 15) >> 4) * 16);
            }
            H.climbing = 0;
            H.onGround = 1;
            H.lastGroundY = (s16)F2I(H.y);
            H.anim = A_STAND;
            sfx(SFX_LADDER);
        }
    } else if (dy > 0) {
        H.y += dy;
        int y = F2I(H.y);
        if ((y >> 4) != (oldy >> 4) || (y & 15) == 0) {
            int row = y >> 4;
            /* a floor under the feet, and no ladder going on below */
            if (cell(row, c) != C_LADDER && floor_under(row, x - 8, x + 8, 1)) {
                H.y = I2F(row * 16);
                H.climbing = 0;
                H.onGround = 1;
                H.lastGroundY = (s16)(row * 16);
                H.anim = A_STAND;
                sfx(SFX_LADDER);
                return;
            }
            if (cell(row, c) != C_LADDER && cell(row - 1, c) != C_LADDER && cell(row - 2, c) != C_LADDER) {
                H.climbing = 0;     /* off the bottom: fall */
                H.lastGroundY = (s16)y;
                H.anim = A_FALL;
            }
        }
    }
    if (G.fire && !G.firePrev && (joy & (J_LEFT | J_RIGHT))) {
        /* jump off sideways */
        H.climbing = 0;
        H.jumping = 1;
        H.vy = JUMP_V0 / 2;
        H.vx = (joy & J_LEFT) ? -JUMP_H : JUMP_H;
        H.facing = (joy & J_LEFT) ? 0 : 1;
        H.lastGroundY = (s16)F2I(H.y);
        sfx(SFX_JUMP);
    }
}

static int vine_here(int x, int y)
{
    return cell_any(C_VINE, x - 6, y - 40, x + 6, y - 8) || cell_any(C_VINETOP, x - 6, y - 40, x + 6, y - 8);
}

static void update_vine(u8 joy)
{
    int x = F2I(H.x), y = F2I(H.y);
    int dy = (joy & J_DOWN) ? CLIMB : (joy & J_UP) ? -CLIMB : 0;
    int dx = (joy & J_LEFT) ? -WALK / 2 : (joy & J_RIGHT) ? WALK / 2 : 0;
    if (dy || dx) H.frame++;
    H.vx = dx;
    H.vy = dy;
    if (dx < 0) H.facing = 0;
    if (dx > 0) H.facing = 1;
    if (dx) {
        int nx = F2I(H.x + dx);
        if (vine_here(nx, y) && !wall_at(dx < 0 ? nx - 10 : nx + 10, y - 10, y - 1)) H.x += dx;
    }
    if (dy < 0) {
        if (vine_here(x, F2I(H.y + dy))) H.y += dy;
        else {
            /* reached the top of the vine: stand on the vine top */
            if (cell((y - 1) >> 4, x >> 4) == C_VINETOP || floor_under(y >> 4, x - 8, x + 8, 0)) {
                H.climbing = 0; H.onGround = 1; H.anim = A_STAND;
            }
        }
    } else if (dy > 0) {
        H.y += dy;
        int ny = F2I(H.y);
        if ((ny >> 4) != (y >> 4) && floor_under(ny >> 4, x - 8, x + 8, 1) &&
            cell(ny >> 4, x >> 4) != C_VINETOP) {
            H.y = I2F((ny >> 4) * 16);
            H.climbing = 0; H.onGround = 1; H.anim = A_STAND;
            H.lastGroundY = (s16)F2I(H.y);
            return;
        }
        if (!vine_here(x, ny)) { H.climbing = 0; H.lastGroundY = (s16)ny; }
    }
    if (G.fire && !G.firePrev) {
        H.climbing = 0;
        H.jumping = 1;
        H.vy = JUMP_V0 * 3 / 4;
        H.vx = (joy & J_LEFT) ? -JUMP_H : (joy & J_RIGHT) ? JUMP_H : 0;
        H.lastGroundY = (s16)F2I(H.y);
        sfx(SFX_JUMP);
    }
    if (!H.climbing && H.anim == A_VINE) H.anim = A_FALL;
}

static void update_pole(u8 joy)
{
    int x = F2I(H.x);
    H.vy = (joy & J_UP) ? POLE_V / 3 : POLE_V;
    H.vx = 0;
    H.frame++;
    int oy = F2I(H.y);
    H.y += H.vy;
    int y = F2I(H.y);
    if ((y >> 4) != (oy >> 4) && floor_under(y >> 4, x - 8, x + 8, 1)) {
        H.y = I2F((y >> 4) * 16);
        H.climbing = 0; H.onGround = 1; H.anim = A_STAND;
        H.lastGroundY = (s16)F2I(H.y);
        sfx(SFX_LAND);
        return;
    }
    if (!cell_any(C_POLE, x - 4, y - 40, x + 4, y - 4)) {
        H.climbing = 0;
        H.anim = A_FALL;
        H.lastGroundY = (s16)y;
    }
    H.lastGroundY = (s16)y;     /* sliding down a pole never hurts */
    if (G.fire && !G.firePrev) {
        H.climbing = 0;
        H.jumping = 1;
        H.vy = JUMP_V0 / 2;
        H.vx = (joy & J_LEFT) ? -JUMP_H : (joy & J_RIGHT) ? JUMP_H : (H.facing ? JUMP_H : -JUMP_H);
        sfx(SFX_JUMP);
    }
}

void hero_update(void)
{
    u8 joy = G.joy;
    int x, y;

    if (H.dead) return;

    if (H.leverTimer > 0) {         /* pulling a lever */
        H.leverTimer--;
        H.anim = A_PULL;
        return;
    }
    if (H.anim == A_HURT && H.animTimer > 0) {
        H.animTimer--;
        if (!H.animTimer) H.anim = A_STAND;
        return;
    }

    if (H.climbing == 1) { update_climb(joy); goto done; }
    if (H.climbing == 2) { update_vine(joy); goto done; }
    if (H.climbing == 3) { update_pole(joy); goto done; }

    x = F2I(H.x);
    y = F2I(H.y);

    /* ride a platform */
    if (H.onPlatform) {
        Obj *p = &g_obj[H.platformIdx];
        if ((p->flags & OF_FLOOR) && (p->flags & OF_ALIVE)) {
            H.x += p->dx;
            H.y = p->y;
        } else H.onPlatform = 0;
    }

    /* push-ups (down with nothing to climb) */
    if (H.onGround && (joy & J_DOWN) && !(joy & (J_LEFT | J_RIGHT))) {
        int c = x >> 4, row = y >> 4;
        if (cell(row, c) == C_LADDER || cell(row, c - 1) == C_LADDER || cell(row, c + 1) == C_LADDER) {
            int lc = cell(row, c) == C_LADDER ? c : cell(row, c - 1) == C_LADDER ? c - 1 : c + 1;
            start_climb(lc);
            H.y += CLIMB;
            goto done;
        }
        if (cell_any(C_VINE, x - 6, y + 2, x + 6, y + 14) || cell(row, c) == C_VINETOP) {
            H.climbing = 2; H.anim = A_VINE; H.onGround = 0; H.y += CLIMB;
            goto done;
        }
        H.anim = A_PUSHUP;
        H.vx = 0;
        H.pushups++;
        goto physics;
    }

    /* up: ladders, vines */
    if ((joy & J_UP) && H.onGround) {
        int c = x >> 4;
        for (int dc = 0; dc <= 1; dc++) {
            int cc = dc ? (x - 6) >> 4 : c;
            if (cell((y - 8) >> 4, cc) == C_LADDER || cell((y - 24) >> 4, cc) == C_LADDER) {
                start_climb(cc);
                goto done;
            }
        }
        if (vine_here(x, y)) {
            H.climbing = 2; H.anim = A_VINE; H.onGround = 0;
            goto done;
        }
    }
    /* grabbing vines and poles in the air */
    if (!H.onGround) {
        if ((joy & J_UP) && vine_here(x, y)) {
            H.climbing = 2; H.anim = A_VINE; H.jumping = 0; H.vx = H.vy = 0;
            goto done;
        }
        if (cell_any(C_POLE, x - 3, y - 36, x + 3, y - 12) && H.vy > -256) {
            int c = x >> 4;
            int pc = cell((y - 24) >> 4, c) == C_POLE ? c : ((x - 3) >> 4);
            H.x = I2F(pc * 16 + 8);
            H.climbing = 3; H.anim = A_POLE; H.jumping = 0; H.vx = 0;
            sfx(SFX_LADDER);
            goto done;
        }
    }

    /* walking */
    if (H.onGround) {
        int dir = (joy & J_LEFT) ? -1 : (joy & J_RIGHT) ? 1 : 0;
        H.vx = dir * WALK;
        if (dir) {
            H.facing = dir > 0;
            H.frame++;
            H.anim = A_WALK;
            if ((H.frame & 15) == 0) sfx(SFX_STEP);
        } else {
            H.anim = A_STAND;
            H.frame = 0;
        }
        H.pushups = 0;
        /* conveyors */
        int row = y >> 4;
        u8 k1 = cell(row, (x - 6) >> 4), k2 = cell(row, (x + 6) >> 4);
        if (G.conveyorsOn && !H.onPlatform) {
            if (k1 == C_CONVL || k2 == C_CONVL) H.vx -= CONVEYOR * G.conveyorDir;
            else if (k1 == C_CONVR || k2 == C_CONVR) H.vx += CONVEYOR * G.conveyorDir;
        }
        /* jump (a press shortly before landing still counts) */
        if (G.fire && !G.firePrev) H.jumpBuf = 10;
        if (H.jumpBuf && H.canJump) {
            H.jumping = 1;
            H.onGround = 0;
            H.jumpFrames = 0;
            H.vy = JUMP_V0;
            H.vx = dir * JUMP_H + (H.vx - dir * WALK);
            H.jumpDir = (u8)(dir + 1);
            H.lastGroundY = (s16)y;
            H.onPlatform = 0;
            H.jumpBuf = 0;
            sfx(SFX_JUMP);
        }
    } else {
        /* steering in the air */
        if (H.jumping) {
            int dir = (joy & J_LEFT) ? -1 : (joy & J_RIGHT) ? 1 : 0;
            if (dir) { H.vx = dir * JUMP_H; H.facing = dir > 0; }
        }
        if (G.fire && !G.firePrev) H.jumpBuf = 10;
    }
    if (H.jumpBuf) H.jumpBuf--;

physics:
    /* gravity */
    if (!H.onGround) {
        if (H.jumping) { H.jumpFrames++; H.vy += JUMP_ACC; }
        else H.vy += GRAV;
        if (H.vy > FALL_MAX) H.vy = FALL_MAX;
        H.anim = H.jumping ? A_JUMP : (F2I(H.y) - H.lastGroundY > 20 ? A_FALL : H.anim);
    }

    /* horizontal move, blocked by walls at the feet (the original checks the bottom 10 pixels) */
    if (H.vx) {
        s32 nx = H.x + H.vx;
        int px = F2I(nx), py = F2I(H.y);
        int edge = H.vx < 0 ? px - HERO_W / 2 : px + HERO_W / 2;
        if (wall_at(edge, py - 10, py - 1) || hero_blocked_by_door(nx - I2F(HERO_W / 2), nx + I2F(HERO_W / 2), py - HERO_H + 13, py)) {
            if (H.vx < 0) H.x = I2F(((edge >> 4) + 1) * 16 + HERO_W / 2);
            else H.x = I2F((edge >> 4) * 16 - HERO_W / 2 - 1);
            if (wall_at(F2I(H.x) + (H.vx < 0 ? -HERO_W / 2 : HERO_W / 2), py - 10, py - 1)) H.x = nx - H.vx;
            if (hero_blocked_by_door(H.x - I2F(HERO_W / 2), H.x + I2F(HERO_W / 2), py - HERO_H + 13, py)) H.x = nx - H.vx;
            if (H.jumping) H.vx = 0;
        } else {
            H.x = nx;
        }
    }

    /* vertical move */
    if (!H.onGround) {
        int oy = F2I(H.y);
        H.y += H.vy;
        int ny = F2I(H.y), xx = F2I(H.x);
        if (H.vy > 0) {
            /* falling: land on the first floor crossed */
            for (int row = (oy >> 4) + ((oy & 15) ? 1 : 0); row * 16 <= ny; row++) {
                if (row * 16 <= oy && !(oy == row * 16)) continue;
                if (floor_under(row, xx - 9, xx + 9, 0)) {
                    land(row);
                    break;
                }
            }
            if (!H.onGround) {
                Obj *p = platform_under(H.x - I2F(9), H.x + I2F(9), I2F(oy), H.vy);
                if (p) {
                    land(F2I(p->y) >> 4);
                    H.y = p->y;
                    H.lastGroundY = (s16)F2I(p->y);
                    H.onPlatform = 1;
                    H.platformIdx = (u8)(p - g_obj);
                }
            }
        } else if (H.vy < 0) {
            /* rising: thin floors let Jack through, thick walls stop him */
            int head = ny - HERO_H + 4;
            int r = head >> 4;
            if (head >= 0 && (cell_is_wall(cell(r, (xx - 6) >> 4)) || cell_is_wall(cell(r, (xx + 6) >> 4))) &&
                (cell_is_wall(cell(r - 1, xx >> 4)) && cell_is_wall(cell(r + 1, xx >> 4)))) {
                H.y = I2F(oy);
                H.vy = 0;
            }
        }
    } else if (!H.onPlatform) {
        /* walked off a ledge? */
        int xx = F2I(H.x), yy = F2I(H.y);
        if (!floor_under(yy >> 4, xx - 9, xx + 9, 0) && !platform_under(H.x - I2F(9), H.x + I2F(9), H.y - 256, 256)) {
            H.onGround = 0;
            H.jumping = 0;
            H.vy = 0;
            H.lastGroundY = (s16)yy;
        }
    } else {
        Obj *p = &g_obj[H.platformIdx];
        int xx = F2I(H.x);
        if (xx + 9 < F2I(p->x) || xx - 9 > F2I(p->x) + p->w) {
            H.onPlatform = 0;
            H.onGround = 0;
            H.vy = 0;
            H.lastGroundY = (s16)F2I(H.y);
        }
    }

done:
    x = F2I(H.x);
    y = F2I(H.y);

    /* lava */
    if (cell((y - 4) >> 4, x >> 4) == C_LAVA || cell((y + 2) >> 4, x >> 4) == C_LAVA) {
        if (!H.onGround || cell(y >> 4, x >> 4) == C_LAVA) hero_kill(D_LAVA);
    }

    /* respawn point: on safe ground well inside the room */
    if (H.onGround && !H.onPlatform && x > 24 && x < 616 && y > 48 && y < 430 &&
        (G.frame & 7) == 0 && floor_under(y >> 4, x - 9, x + 9, 0)) {
        H.startX = H.x;
        H.startY = H.y;
        H.startFacing = H.facing;
    }

    /* secret passages: Jack goes behind the front walls */
    g_pfPriority = cell_any(C_FRONT, x - 8, y - 40, x + 8, y - 4);

    check_room_edges();
}

/* ------------------------------------------------------------------ drawing */

void hero_draw(void)
{
    int art;
    int x = F2I(H.x), y = F2I(H.y);
    int flicker = 0;

    switch (H.anim) {
    case A_WALK: {
        static const u8 cyc[4] = { ART_JACK_WALK1, ART_JACK_WALK2, ART_JACK_WALK3, ART_JACK_WALK2 };
        art = cyc[(H.frame >> 3) & 3];
        break;
    }
    case A_JUMP: art = ART_JACK_JUMP; break;
    case A_FALL: art = ART_JACK_FALL; break;
    case A_CLIMB: case A_VINE: art = (H.frame >> 3) & 1 ? ART_JACK_CLIMB2 : ART_JACK_CLIMB1; break;
    case A_POLE: art = ART_JACK_CLIMB1; break;
    case A_PULL: art = ART_JACK_PULL; break;
    case A_PUSHUP: art = ART_JACK_PUSHUP; break;
    case A_HURT: art = ART_JACK_PUSHUP; break;
    case A_DEAD:
        if (H.deathType == D_STONE) art = H.deathTimer < 50 ? ART_JACK_STONE : ART_RUBBLE;
        else if (H.deathType == D_LAVA) art = ART_JACK_FALL;
        else if (H.deathType == D_ZAP) { art = (H.deathTimer >> 2) & 1 ? ART_JACK_SKEL : ART_JACK_STAND; }
        else art = H.deathTimer < 40 ? ART_JACK_SKEL : ART_BONES;
        break;
    default:
        art = ART_JACK_STAND;
        if (H.idle > 200 && ((G.frame >> 5) & 1)) art = ART_JACK_PULL;
    }
    (void)flicker;
    int line = (y * 3) / 8 - g_art[art].h;
    int sx = x / 4 - 4;
    if (H.dead && H.deathType == D_LAVA) line += H.deathTimer / 6;
    spr_add(sx, line, art, !H.facing, 60);
    /* player 2 (co-op) wears a green shirt */
    if (G.curPlayer == 1) {
        extern void spr_tint_player2(void);
        spr_tint_player2();
    }
}
