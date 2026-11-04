/* game.h - Midnight Mansion 2600: shared declarations for the ARM code. */
#ifndef GAME_H
#define GAME_H
#include <stdint.h>
#include "layout.h"
#include "mansion_data.h"

typedef uint8_t  u8;
typedef int8_t   s8;
typedef uint16_t u16;
typedef int16_t  s16;
typedef uint32_t u32;
typedef int32_t  s32;

/* ------------------------------------------------------------------ data */

typedef struct {
    const char *name;
    u8  diff;           /* 0 easy, 1 normal, 2 hard */
    u16 firstRoom;      /* index into the room table */
    u16 count;
    u16 start;          /* starting room (index in this mansion) */
    u16 heroX, heroY;   /* Jack's starting position, original pixels */
    u32 gridBase, objBase;
    u8  refMansion;     /* Normal version of this mansion, 0xFF if none */
    u8  secrets;
} MansionRec;
extern const MansionRec g_mansions[];

#define ROOM_REC_SIZE 7   /* row, col, flags, gridLen(2), objLen(2) */
#define RF_DARK     0x01
#define RF_OUTDOOR  0x02
#define RF_SAME     0x04
#define RF_BG(f)    (((f) >> 3) & 7)
#define RF_MUSIC(f) ((f) >> 6)

/* cell classes (tools/build_data.py) */
enum {
    C_EMPTY, C_WALL, C_LADDER, C_VINE, C_POLE, C_LAVA, C_CONVL, C_CONVR, C_DISAP, C_GOLD,
    C_SILVER, C_SABER, C_FRONT, C_WEB, C_VINETOP, C_COIN50, C_COIN25, C_GEM100, C_GEM200,
    C_TORCH, C_GEMPART, NUM_CELL_CLASSES,
    C_TRAP = 30,        /* runtime only: a closed trap door */
};
#define EDGE  21
#define NOREF 22

/* object types (tools/build_data.py) */
enum {
    OT_NONE, OT_SKULLSPIDER, OT_SCORPION, OT_EYEBALL, OT_BLUERAVEN, OT_REDRAVEN, OT_SNAKE1,
    OT_SNAKE2, OT_MEDUSA1, OT_MEDUSA2, OT_SMALLSPIDER, OT_BIGSPIDER, OT_FISH, OT_SKELETON,
    OT_LEVER, OT_SWITCH, OT_ZAPH, OT_ZAPV, OT_SHIELD, OT_BACKPACK, OT_LANTERN, OT_MAP,
    OT_SIGN, OT_KEY, OT_DOOR, OT_PLATFORM, OT_BLOCKER, OT_FALLPLAT, OT_TRAPDOOR,
    OT_PEDESTAL, OT_TREASURE, OT_EXIT, OT_SECRET, OT_GEM, OT_COIN,
    OT_PUFF = 40,       /* runtime only: effects */
    OT_SPARKLE,
};
#define OT_FALLING 0x80

#define ROWS 27
#define COLS 40
#define NCELLS (ROWS * COLS)
#define MAX_OBJ 56
#define MAX_ROOMS 128

/* fixed point: original pixels << 8 */
#define FP 8
#define I2F(v) ((s32)(v) << FP)
#define F2I(v) ((v) >> FP)

typedef struct {
    u8  type, idx;      /* idx: position in the room's object list (persistence) */
    u8  p[6];           /* parameters from the data */
    u8  state, timer, frame, flags;
    s32 x, y;           /* top-left, original pixels in 24.8 */
    s32 dx, dy;
    s16 w, h;           /* size in original pixels */
    s16 a, b, c, d;     /* per-type scratch */
} Obj;

/* object flags */
#define OF_ALIVE   0x01
#define OF_SOLID   0x02     /* blocks Jack sideways (doors) */
#define OF_FLOOR   0x04     /* can be stood on (platforms) */
#define OF_DEADLY  0x08
#define OF_VISIBLE 0x10
#define OF_FLIP    0x20
#define OF_ON      0x40

/* ------------------------------------------------------------------ state */

enum { MODE_TITLE, MODE_SELECT, MODE_ENTER, MODE_PLAY, MODE_DEAD, MODE_MAP, MODE_SIGN,
       MODE_WIN, MODE_GAMEOVER, MODE_PAUSE, MODE_SWAP };

enum { ITEM_RED, ITEM_BLUE, ITEM_GREEN, ITEM_PURPLE, ITEM_YELLOW, ITEM_MASTER, ITEM_SHIELD };

typedef struct {
    s32 x, y;           /* feet centre, 24.8 original pixels */
    s32 vx, vy;
    u8  onGround, jumping, climbing, facing, dead, deathType;
    u8  onPlatform, platformIdx, landHurt;
    s16 lastGroundY;    /* for fall damage */
    s16 jumpFrames, deathTimer, animTimer, leverTimer;
    u8  anim, frame, canJump, jumpBuf, jumpDir;
    u8  upDelay, onLadderTop, pushups, idle;
    s32 startX, startY; u8 startFacing; /* respawn point in this room */
} Hero;

typedef struct {
    u8  mode, prevMode;
    u32 frame;
    u8  joy, joyPrev, fire, firePrev, swchb, swchbPrev;   /* active player's input */
    u8  joy1, fire1;
    u8  players, curPlayer, coop;
    s16 lives;
    u32 score;
    u8  items[7];
    u8  hasLantern, hasBackpack;
    u8  mansion;                /* 0..30 */
    u8  family, diff;
    u16 roomIndex;              /* in this mansion */
    u8  roomRow, roomCol, roomFlags;
    u8  silverOn, goldOn;       /* gold/silver floors */
    s8  conveyorDir;            /* -1, 0, 1 */
    u8  conveyorsOn, zappersOn, platformsOn;
    u8  disapMode; u16 disapTimer;
    u8  saberOn; u16 saberTimer;
    u8  secretsFound;
    u16 coinsTaken;
    u16 modeTimer;
    u8  signText; u16 signScroll;
    u8  fade;                   /* 0 = full brightness .. 7 = black */
    u8  shake;
    u8  menuSel, menuFamily, menuDiff, menuPlayers;
    u8  flash;
    u8  dirty;                  /* playfield needs rebuilding */
    u8  lavaRoom;
    u8  winTimer;
} Game;

extern Game G;
extern Hero H;
extern u8  g_grid[NCELLS];
extern Obj g_obj[MAX_OBJ];
extern u8  g_nobj;
extern u8  g_roomVisited[MAX_ROOMS];
/* per room persistence: objects gone (8 bytes), objects toggled (8), coins taken (16) */
extern u8  g_roomState[MAX_ROOMS][32];

/* ------------------------------------------------------------------ api */

/* data.c */
const u8 *room_rec(unsigned mansion, unsigned index);
int  room_find(unsigned mansion, unsigned row, unsigned col);
void room_decode(unsigned mansion, unsigned index, u8 *grid, u8 (*recs)[10], u8 *nrec);
unsigned mansion_count(unsigned m);
extern u8 g_recs[MAX_OBJ][10];
extern u8 g_nrecs;

/* room.c */
void room_load(unsigned index);
void room_rebuild_pf(void);
static inline u8 cell(int r, int c)
{
    if (c < 0 || c >= COLS || r >= ROWS) return C_WALL;
    if (r < 0) return C_EMPTY;
    return g_grid[r * COLS + c];
}
int  cell_is_floor(u8 k);
int  cell_is_wall(u8 k);
void coin_take(int r, int c);
int  coin_index(int r, int c);
void obj_gone(Obj *o);
int  obj_is_gone(unsigned idx);
void obj_set_toggled(unsigned idx, int on);
int  obj_is_toggled(unsigned idx);

/* hero.c */
void hero_reset_at(s32 x, s32 y, u8 facing);
void hero_update(void);
void hero_kill(u8 type);
#define HERO_W 20
#define HERO_H 46

/* objects.c */
void objects_create(void);
void objects_update(void);
int  objects_touch_hero(void);
Obj *obj_at_hero(u8 type, int range);
void lever_pull(Obj *o, int silently);
int  hero_blocked_by_door(s32 x0, s32 x1, s32 yTop, s32 yBot);
Obj *platform_under(s32 x0, s32 x1, s32 yFeet, s32 vy);

/* render.c */
typedef struct {
    s16 x, line;            /* left pixel, first line (may be < 0) */
    u8  h, art, flip, nusiz;
    u8  prio;               /* higher first */
    u8  ch;                 /* 0 = either, 1 = P0 only, 2 = P1 only */
    u8  colOverride;        /* 0 = the art's colours */
    u8  gfx;                /* nonzero: one repeated graphics byte with colOverride */
    const u8 *gfxp, *colp;  /* custom rows */
    s16 clipTop;            /* lines above this are hidden */
} Spr;
void render_frame(void);
void render_init(void);
void spr_add(int x, int line, int art, int flip, int prio);
Spr *spr_last(void);
Spr *spr_new(int x, int line, int h, int prio);
u8 fadecol(u8 c);
extern u8 g_text[3][12];
extern u8 g_textCol[3][2];
extern u8 g_pfPriority;
extern u8 g_canvas[162][5];
extern u8 g_canvasCol[162];
void hero_draw(void);
void objects_draw(void);

/* screens.c */
void screens_update(void);
void game_new(void);
void game_enter_mansion(void);
void text_line(int line, const char *s, u8 c0, u8 c1);
void text_line_rom(int line, const u8 *s, u8 c0, u8 c1);
void text_number(char *buf, u32 v, int digits);

/* sound.c */
enum { SFX_NONE, SFX_JUMP, SFX_LAND, SFX_COIN, SFX_GEM, SFX_KEY, SFX_DOOR, SFX_DIE, SFX_LEVER,
       SFX_ZAP, SFX_FALL, SFX_SECRET, SFX_ITEM, SFX_SPLASH, SFX_HISS, SFX_STEP, SFX_SHIELD,
       SFX_WIN, SFX_THUD, SFX_SELECT, SFX_TREASURE, SFX_LADDER };
void sfx(u8 id);
void sound_update(void);
void music_play(u8 song);
extern u8 g_aud[6];

/* util */
u32  rnd(void);
void mem_set(void *d, int v, unsigned n);
void mem_copy(void *d, const void *s, unsigned n);
static inline int iabs(int v) { return v < 0 ? -v : v; }

/* input bits (joy: 1 = pressed) */
#define J_UP    1
#define J_DOWN  2
#define J_LEFT  4
#define J_RIGHT 8

#endif
