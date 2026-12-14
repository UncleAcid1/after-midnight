/*
 * MMRoomSync.c — Arcade Split Screen (co-op): everyone in a room sees the same room, added by
 * this version.
 *
 * Each player runs their own copy of the room they are in (MMSplit.c), and things that move by
 * themselves — moving and falling platforms, trap doors, enemies, zappers — would drift apart
 * between the copies: a platform under one player's feet could be somewhere else in another
 * player's view. So the player who has been in a room longest keeps it: after each of their
 * frames the state of everything that moves there is noted down (a RoomSnapshot), and the
 * others in that room take it at the start of their frame, then run one frame of their own
 * from there (which comes out the same, unless their own player changed something). A player
 * who walks in takes the room as it is at once. If the keeper leaves, opens the map or is
 * saving, the next player in the room keeps it, from where it was.
 *
 * Enemies chase and notice the keeper's player (theirs is the copy that counts); a player who
 * kills one or steps on a falling block still does it for everyone (MMCoopSync.c).
 *
 * On several computers the keeper's computer sends the snapshot to the others in the room a
 * few times a second (kMsgRoomSnap); in between each runs the room on its own. Snapshots are
 * written field by field in a fixed byte order (the PS3 is big-endian), procs by number
 * (MMProcTable.h, the same list on every computer running this version).
 */

#include <stddef.h>
#include <time.h>
#include "MMGame.h"
#include "MMProtos.h"
#include "MMProcTable.h"

#define kSendEvery      3       ///< frames between the snapshots sent to other computers
#define kMaxAge         30      ///< frames a snapshot from another computer stays good
#define kHistoryFrames  30      ///< frames of this game's room kept to compare another computer's snapshot with
#define kSameKeeperMs   1000    ///< players who came into a room this close together: the first player keeps it
#define kResinceMs      500     ///< a remote player's time in a room is only re-estimated when it's this far off
#define kComeBackMs     2000    ///< a player back in a room this soon counts as never having left it

// ---------------------------------------------------------------------------
// Procs by number

#define X(name) name,
static const MoveProcPtr kMoveProcs[] = { NULL, MM_MOVE_PROCS };
static const FrameProcPtr kFrameProcs[] = { NULL, MM_FRAME_PROCS };
#undef X

enum { kUnknownProc = 0xffff };

static Uint16 MoveProcNumber(MoveProcPtr proc)
{
    Uint16 i;
    for (i = 0; i < (Uint16)SDL_arraysize(kMoveProcs); i++)
        if (kMoveProcs[i] == proc)
            return i;
    return kUnknownProc;
}

static Uint16 FrameProcNumber(FrameProcPtr proc)
{
    Uint16 i;
    for (i = 0; i < (Uint16)SDL_arraysize(kFrameProcs); i++)
        if (kFrameProcs[i] == proc)
            return i;
    return kUnknownProc;
}

// ---------------------------------------------------------------------------
// What is kept for each kind of sprite: its own fields, without the ones that point at other
// sprites (each copy has its own)

typedef struct SyncField {
    Uint16  offset;
    Uint8   size;           ///< 1, 2, 4 (a long or a float) or 8 (a double)
    Uint8   count;
} SyncField;

#define F(type, field)      { (Uint16)offsetof(type, field), (Uint8)sizeof(((type *)0)->field), 1 }
#define FA(type, field, n)  { (Uint16)offsetof(type, field), (Uint8)sizeof(((type *)0)->field[0]), n }
#define RECT(type, field)   F(type, field.top), F(type, field.left), F(type, field.bottom), F(type, field.right)
#define END                 { 0, 0, 0 }

static const SyncField kPlatform[] = {
    RECT(PlatformSpriteRec, collisionInset), F(PlatformSpriteRec, isMoving), F(PlatformSpriteRec, startVertLoc),
    F(PlatformSpriteRec, reappearTimer), F(PlatformSpriteRec, fallDelay), F(PlatformSpriteRec, moveDeltaH),
    F(PlatformSpriteRec, moveDeltaV), END
};
static const SyncField kSkullSpider[] = {
    RECT(SkullSpiderSpriteRec, collisionInset), F(SkullSpiderSpriteRec, stepSound), F(SkullSpiderSpriteRec, frameTimer),
    F(SkullSpiderSpriteRec, frameDirection), F(SkullSpiderSpriteRec, frameDelay), END
};
static const SyncField kCrawler[] = {
    F(CrawlerSpriteRec, frameTimer), F(CrawlerSpriteRec, frameDirection), RECT(CrawlerSpriteRec, collisionInset), END
};
static const SyncField kEyeball[] = {
    RECT(EyeballSpriteRec, collisionInset), F(EyeballSpriteRec, bounceSpeed), F(EyeballSpriteRec, normalHeight),
    F(EyeballSpriteRec, normalWidth), F(EyeballSpriteRec, landedVertLoc), F(EyeballSpriteRec, landedHorizLoc),
    FA(EyeballSpriteRec, squishHeights, kMaxEyeballSquishFrames), F(EyeballSpriteRec, numSquishFrames),
    F(EyeballSpriteRec, squishTimer), END
};
static const SyncField kRaven[] = {
    RECT(RavenSpriteRec, collisionInset), F(RavenSpriteRec, frameTimer), F(RavenSpriteRec, frameDirection),
    F(RavenSpriteRec, baseVertLoc), F(RavenSpriteRec, angle), F(RavenSpriteRec, amplitude),
    F(RavenSpriteRec, angleStep), F(RavenSpriteRec, ignoresWalls), END
};
static const SyncField kMedusa[] = {
    F(MedusaSpriteRec, frameDelay), F(MedusaSpriteRec, frameTimer), F(MedusaSpriteRec, frameDirection),
    RECT(MedusaSpriteRec, collisionInset), F(MedusaSpriteRec, soundTimer), F(MedusaSpriteRec, speed),
    F(MedusaSpriteRec, fallSpeed), F(MedusaSpriteRec, fallAccel), F(MedusaSpriteRec, ignoresWalls), END
};
static const SyncField kFish[] = {
    F(FishSpriteRec, restVertLoc), F(FishSpriteRec, firstFrame), F(FishSpriteRec, frameDelay),
    F(FishSpriteRec, frameTimer), F(FishSpriteRec, frameDirection), F(FishSpriteRec, waitTime),
    F(FishSpriteRec, waitTimer), F(FishSpriteRec, jumpSpeed), F(FishSpriteRec, gravity), F(FishSpriteRec, hasTurned),
    END
};
static const SyncField kSkeleton[] = {
    F(SkeletonSpriteRec, frameDelay), F(SkeletonSpriteRec, frameTimer), F(SkeletonSpriteRec, frameDirection),
    RECT(SkeletonSpriteRec, collisionInset), F(SkeletonSpriteRec, facingRight), F(SkeletonSpriteRec, hasUncollapsed),
    F(SkeletonSpriteRec, shakeCount), F(SkeletonSpriteRec, wakeMode), F(SkeletonSpriteRec, wakeDelay),
    F(SkeletonSpriteRec, wakeDistance), F(SkeletonSpriteRec, speed), F(SkeletonSpriteRec, wakeTimer), END
};
static const SyncField kZapper[] = {
    F(ZapperNodeSpriteRec, onTime), F(ZapperNodeSpriteRec, offTime), F(ZapperNodeSpriteRec, timer),
    F(ZapperNodeSpriteRec, frameCounter), F(ZapperNodeSpriteRec, isOn), F(ZapperNodeSpriteRec, isDisabled),
    F(ZapperNodeSpriteRec, beamLength), F(ZapperNodeSpriteRec, distance), END
};

typedef struct SyncKind {
    long             first, last;   ///< sprite types
    size_t           recordSize;
    const SyncField *fields;
} SyncKind;

static const SyncKind kKinds[] = {
    { kFirstMovingPlatformSprite, kLastFallingPlatformSprite, sizeof(PlatformSpriteRec), kPlatform },
    { kFirstTrapDoorSprite, kLastTrapDoorSprite, sizeof(PlatformSpriteRec), kPlatform },
    { kSkullSpiderSprite, kSkullSpiderSprite, sizeof(SkullSpiderSpriteRec), kSkullSpider },
    { kScorpionSprite, kScorpionSprite, sizeof(CrawlerSpriteRec), kCrawler },
    { kSnakeSprite1, kSnakeSprite2, sizeof(CrawlerSpriteRec), kCrawler },
    { kEyeballSprite, kEyeballSprite, sizeof(EyeballSpriteRec), kEyeball },
    { kBlueRavenSprite, kRedRavenSprite, sizeof(RavenSpriteRec), kRaven },
    { kMedusaHeadSprite1, kMedusaHeadSprite2, sizeof(MedusaSpriteRec), kMedusa },
    { kSkeletonFishSprite, kSkeletonFishSprite, sizeof(FishSpriteRec), kFish },
    { kWalkingSkeletonSprite, kWalkingSkeletonSprite, sizeof(SkeletonSpriteRec), kSkeleton },
    { kFirstZapperNodeSprite, kLastZapperNodeSprite, sizeof(ZapperNodeSpriteRec), kZapper },
};

static const SyncKind *KindOf(SpritePtr spriteP)
{
    size_t i;

    if ((size_t)spriteP->spriteRecSize < sizeof(GameSpriteRec) || GAME_SPRITE(spriteP)->objectID <= 0)
        return NULL;            // only what the level placed (the others' copies have the same)
    for (i = 0; i < SDL_arraysize(kKinds); i++)
        if (spriteP->userData >= kKinds[i].first && spriteP->userData <= kKinds[i].last)
            return (size_t)spriteP->spriteRecSize >= kKinds[i].recordSize ? &kKinds[i] : NULL;
    return NULL;
}

/// The kind's fields, little-endian, into out (returns the length).
static int WriteFields(SpritePtr spriteP, const SyncField *f, Uint8 *out, int room)
{
    const unsigned char *rec = (const unsigned char *)spriteP;
    int n = 0, i;

    for (; f->size != 0; f++)
        for (i = 0; i < f->count; i++) {
            const unsigned char *at = rec + f->offset + (size_t)i * f->size;
            if (n + f->size > room)
                return n;
            switch (f->size) {
                case 1: out[n] = *at; break;
                case 2: { Uint16 v; memcpy(&v, at, 2); NetPutU16(out + n, v); break; }
                case 4: { Uint32 v; memcpy(&v, at, 4); NetPutU32(out + n, v); break; }
                default: { double v; memcpy(&v, at, 8); NetPutF64(out + n, v); break; }
            }
            n += f->size;
        }
    return n;
}

static int FieldsLength(const SyncField *f)
{
    int n = 0;
    for (; f->size != 0; f++)
        n += f->size * f->count;
    return n;
}

static void ReadFields(SpritePtr spriteP, const SyncField *f, const Uint8 *in)
{
    unsigned char *rec = (unsigned char *)spriteP;
    int n = 0, i;

    for (; f->size != 0; f++)
        for (i = 0; i < f->count; i++) {
            unsigned char *at = rec + f->offset + (size_t)i * f->size;
            switch (f->size) {
                case 1: *at = in[n]; break;
                case 2: { Uint16 v = NetGetU16(in + n); memcpy(at, &v, 2); break; }
                case 4: { Uint32 v = NetGetU32(in + n); memcpy(at, &v, 4); break; }
                default: { double v = NetGetF64(in + n); memcpy(at, &v, 8); break; }
            }
            n += f->size;
        }
}

// ---------------------------------------------------------------------------
// Snapshots

#define kMaxSyncSprites 96
#define kMaxSyncBytes   128
#define kSnapHeader     60      ///< bytes of a sprite in a kMsgRoomSnap before its fields

typedef struct SyncSprite {
    Sint32  objectID;
    Sint32  type;
    float   x, y;
    Sint32  frame;
    Sint32  frameAdvance, frameTime;
    float   scaleW, scaleH;
    Uint32  translucency;
    Uint16  moveProc, frameProc;
    Uint8   visible, flipped, numBytes, unused;
    float   moveDX, moveDY;         ///< its speed (a fish's jump, a platform's way): without it a
                                    ///< sprite put where the keeper has it drifted off again
    Sint32  firstFrame, lastFrame;  ///< the frames it's going through
    Uint8   bytes[kMaxSyncBytes];   ///< the kind's fields (WriteFields)
} SyncSprite;

typedef struct RoomSnapshot {
    short       room;           ///< level number, -1 none
    Uint32      frame;          ///< when it was taken (or arrived)
    Uint32      serial;         ///< a new one each time
    Boolean     remote;         ///< from another computer (late by the network's delay)
    int         count;
    SyncSprite  sprites[kMaxSyncSprites];
} RoomSnapshot;

typedef struct RoomSyncState {
    Uint32      frame;
    struct {
        short   room;           ///< the room this player's game is running, -1 none
        Uint32  since;          ///< when they came in (SDL_GetTicks: computers' frame counts drift apart)
    } players[kMaxPlayers];
    RoomSnapshot snapshots[kMaxPlayers];    ///< each keeper's room
    Uint32      serial;
} RoomSyncState;

static RoomSyncState gSync;     // shared by every player's game (RoomSyncShareState)
static Uint32 gLastApplied[kMaxPlayers];   // per player's game: the snapshots already taken

void RoomSyncShareState(void (*share)(void *, size_t))
{
    share(&gSync, sizeof(gSync));
}

void RoomSyncReset(void)
{
    int i;

    memset(&gSync, 0, sizeof(gSync));
    memset(gLastApplied, 0, sizeof(gLastApplied));
    for (i = 0; i < kMaxPlayers; i++) {
        gSync.players[i].room = -1;
        gSync.snapshots[i].room = -1;
    }
}

/// Once a frame, before the players' games run.
void RoomSyncFrameBegin(void)
{
    gSync.frame++;
}

static Boolean SyncOn(void)
{
    static int off = -1;

    if (off < 0)
        off = getenv("MM_DEBUG_NO_ROOM_SYNC") != NULL;     // testing aid: each copy on its own
    return !off && SplitScreenActive() && SplitScreenMode() == kSplitModeCoop;
}

/// Whether this player's game is running its room now (not on the map, a sign, saving, ...).
static Boolean RunningRoom(void)
{
    return gCurrentGameMode == kPlayingGameMode && !gLayersArePausedForSaveAnim;
}

/// Who keeps a room: of the players running it, the one there longest (within a second of
/// each other, the first player: computers hear of each other a little late, and must agree).
/// In milliseconds, not frames: a computer that falls behind skips frames, and counting them
/// made the computers disagree after a while (both kept the room, and corrected each other).
static int KeeperOf(short room)
{
    int i, keeper = -1;

    for (i = 0; i < kMaxPlayers; i++) {
        if (gSync.players[i].room != room)
            continue;
        if (keeper < 0 || (Sint32)(gSync.players[i].since - gSync.players[keeper].since) < -kSameKeeperMs)
            keeper = i;
    }
    return keeper;
}

static void TakeSprite(SpritePtr spriteP, const SyncKind *kind, SyncSprite *out)
{
    memset(out, 0, sizeof(*out));
    out->objectID = GAME_SPRITE(spriteP)->objectID;
    out->type = (Sint32)spriteP->userData;
    out->x = spriteP->drawData->horizLoc;
    out->y = spriteP->drawData->vertLoc;
    out->frame = (Sint32)spriteP->curFrameIndex;
    out->frameAdvance = (Sint32)spriteP->frameAdvance;
    out->frameTime = (Sint32)spriteP->frameTimeInterval;
    out->scaleW = spriteP->drawData->scaledWidthFactor;
    out->scaleH = spriteP->drawData->scaledHeightFactor;
    out->translucency = (Uint32)spriteP->drawData->translucencyLevel;
    out->moveProc = MoveProcNumber(spriteP->realSpriteMoveProc);
    out->frameProc = FrameProcNumber(spriteP->frameChangeProc);
    out->visible = spriteP->isVisible ? 1 : 0;
    out->flipped = spriteP->drawData->flippedHorizontal ? 1 : 0;
    out->moveDX = spriteP->drawData->horizMoveDelta;
    out->moveDY = spriteP->drawData->vertMoveDelta;
    out->firstFrame = (Sint32)spriteP->firstFrameIndex;
    out->lastFrame = (Sint32)spriteP->lastFrameIndex;
    out->numBytes = (Uint8)WriteFields(spriteP, kind->fields, out->bytes, kMaxSyncBytes);
}

static Boolean IsHeroLayer(SpriteLayerPtr layerP)
{
    return layerP == gHeroSpriteLayerP || layerP == gHeroOnPlatformSpriteLayerP || layerP == gDeadHeroSpriteLayerP;
}

static void TakeSnapshot(RoomSnapshot *snap)
{
    SpriteLayerPtr layerP;
    SpritePtr spriteP;
    const SyncKind *kind;

    snap->room = gCurrentLevel;
    snap->remote = false;
    snap->frame = gSync.frame;
    snap->serial = ++gSync.serial;
    snap->count = 0;
    for (layerP = SWGetNextSpriteLayer(gSpriteWorldP, NULL); layerP != NULL;
         layerP = SWGetNextSpriteLayer(gSpriteWorldP, layerP)) {
        if (IsHeroLayer(layerP))
            continue;
        for (spriteP = SWGetNextSprite(layerP, NULL); spriteP != NULL && snap->count < kMaxSyncSprites;
             spriteP = SWGetNextSprite(layerP, spriteP)) {
            if (spriteP->spriteRemoval != kDontRemoveSprite || (kind = KindOf(spriteP)) == NULL)
                continue;
            TakeSprite(spriteP, kind, &snap->sprites[snap->count++]);
        }
    }
}

/// Where this game had the room's sprites in its last frames (on several computers, while
/// someone else keeps the room): one player's game's own, like every global (MMSplit.c).
typedef struct HistorySprite {
    Sint32  objectID;
    Sint16  x, y;
    Sint16  frame;
    Uint8   moveProc, visible;
    Sint8   dirH, dirV;         ///< which way it was going (-1, 0, +1)
    Uint8   flipped, unused;
} HistorySprite;

/// -1, 0 or +1: which way a speed goes.
static Sint8 Direction(float delta)
{
    return (Sint8)(delta > 0.001f ? 1 : delta < -0.001f ? -1 : 0);
}

static struct {
    short           room;
    int             next, filled;
    Uint8           counts[kHistoryFrames];
    HistorySprite   sprites[kHistoryFrames][kMaxSyncSprites];
} gHistory;

static Boolean CorrectEveryTime(void)
{
    static int always = -1;

    if (always < 0)     // testing aid: take every snapshot as it comes, as before
        always = getenv("MM_DEBUG_ROOMSYNC_ALWAYS") != NULL;
    return always != 0;
}

static void NoteHistory(short room, Boolean keeper)
{
    SpriteLayerPtr layerP;
    SpritePtr spriteP;
    HistorySprite *out;
    int n = 0;

    if (room < 0 || keeper || !NetArcadeActive() || CorrectEveryTime()) {
        gHistory.room = -1;
        return;
    }
    if (gHistory.room != room) {
        gHistory.room = room;
        gHistory.next = gHistory.filled = 0;
    }
    out = gHistory.sprites[gHistory.next];
    for (layerP = SWGetNextSpriteLayer(gSpriteWorldP, NULL); layerP != NULL;
         layerP = SWGetNextSpriteLayer(gSpriteWorldP, layerP)) {
        if (IsHeroLayer(layerP))
            continue;
        for (spriteP = SWGetNextSprite(layerP, NULL); spriteP != NULL && n < kMaxSyncSprites;
             spriteP = SWGetNextSprite(layerP, spriteP)) {
            if (spriteP->spriteRemoval != kDontRemoveSprite || KindOf(spriteP) == NULL)
                continue;
            out[n].objectID = GAME_SPRITE(spriteP)->objectID;
            out[n].x = (Sint16)floorf(spriteP->drawData->horizLoc + 0.5f);
            out[n].y = (Sint16)floorf(spriteP->drawData->vertLoc + 0.5f);
            out[n].frame = (Sint16)spriteP->curFrameIndex;
            out[n].moveProc = (Uint8)MoveProcNumber(spriteP->realSpriteMoveProc);
            out[n].visible = spriteP->isVisible ? 1 : 0;
            out[n].dirH = Direction(spriteP->drawData->horizMoveDelta);
            out[n].dirV = Direction(spriteP->drawData->vertMoveDelta);
            out[n].flipped = spriteP->drawData->flippedHorizontal ? 1 : 0;
            n++;
        }
    }
    gHistory.counts[gHistory.next] = (Uint8)n;
    gHistory.next = (gHistory.next + 1) % kHistoryFrames;
    if (gHistory.filled < kHistoryFrames)
        gHistory.filled++;
}

/// Whether this game had the sprite just as the snapshot has it, a few frames ago: the same place
/// and frame, going the same way. (Without the way, a platform sliding in and out of a wall, or
/// an enemy pacing, was "in step" half a trip off: it passes every place twice, once each way.)
static Boolean InHistory(const SyncSprite *in)
{
    int age, i;
    Sint16 x = (Sint16)floorf(in->x + 0.5f), y = (Sint16)floorf(in->y + 0.5f);

    if (gHistory.room != gCurrentLevel)
        return false;
    for (age = 1; age <= gHistory.filled; age++) {
        int slot = (gHistory.next - age + kHistoryFrames) % kHistoryFrames;
        const HistorySprite *h = gHistory.sprites[slot];
        for (i = 0; i < gHistory.counts[slot]; i++)
            if (h[i].objectID == in->objectID) {
                if (abs(h[i].x - x) <= 1 && abs(h[i].y - y) <= 1 && abs(h[i].frame - in->frame) <= 1 &&
                    h[i].visible == (in->visible != 0) && h[i].moveProc == (Uint8)in->moveProc &&
                    h[i].dirH == Direction(in->moveDX) && h[i].dirV == Direction(in->moveDY) &&
                    h[i].flipped == (in->flipped != 0))
                    return true;
                break;
            }
    }
    return false;
}

static Boolean RectsTouch(const SWRect *a, float dx, float dy, const SWRect *b)
{
    float left = a->left + dx, right = a->right + dx, top = a->top + dy, bottom = a->bottom + dy;

    return left < b->right && right > b->left && top < b->bottom && bottom > b->top;
}

/// Testing aid (MM_DEBUG_ROOMSYNC_LOG): how often, and how far, this game's room is corrected.
static struct { Uint32 applied, moved, kept, guarded, received, sent; double distance; Uint32 since; } gSyncStats;

static void ReportSyncStats(void)
{
    if (getenv("MM_DEBUG_ROOMSYNC_LOG") == NULL || SDL_GetTicks() - gSyncStats.since < 5000)
        return;
    GameLog("roomsync: %u snapshots, %u sprites moved (%.1f px on average), %u in step, %u kept off the "
            "player; %u received, %u sent", (unsigned)gSyncStats.applied, (unsigned)gSyncStats.moved,
            gSyncStats.moved ? gSyncStats.distance / gSyncStats.moved : 0.0, (unsigned)gSyncStats.kept,
            (unsigned)gSyncStats.guarded, (unsigned)gSyncStats.received, (unsigned)gSyncStats.sent);
    memset(&gSyncStats, 0, sizeof(gSyncStats));
    gSyncStats.since = SDL_GetTicks();
}

static void ApplySprite(SpritePtr spriteP, const SyncKind *kind, const SyncSprite *in, SpritePtr heroP,
                        Boolean remote)
{
    float dx = in->x - spriteP->drawData->horizLoc, dy = in->y - spriteP->drawData->vertLoc;

        // Another computer's snapshot is a few frames old when it arrives. A sprite this game
        // had in just that state a moment ago is running in step, only ahead: pulling it back
        // made things jitter for the guest (and the player standing on a platform with them).
    if (remote && InHistory(in)) {
        gSyncStats.kept++;
        return;
    }
        // ...and an enemy isn't put down on this computer's player from an old snapshot (it
        // would hit them where it never was on screen): next time
    if (remote && heroP != NULL && kind->fields != kPlatform && (dx != 0 || dy != 0) &&
        !RectsTouch(&spriteP->destFrameRect, 0, 0, &heroP->destFrameRect) &&
        RectsTouch(&spriteP->destFrameRect, dx, dy, &heroP->destFrameRect)) {
        gSyncStats.guarded++;
        return;
    }
    if (dx != 0 || dy != 0) {
        gSyncStats.moved++;
        gSyncStats.distance += sqrt((double)(dx * dx + dy * dy));
    }

    if (dx != 0 || dy != 0) {
        SWSetSpriteLocation(spriteP, in->x, in->y);
            // the player standing on it goes with it
        if (heroP != NULL && HERO(heroP)->platformP == spriteP && fabsf(dx) < 16 && fabsf(dy) < 16)
            SWSetSpriteLocation(heroP, heroP->drawData->horizLoc + dx, heroP->drawData->vertLoc + dy);
    }
    if ((spriteP->firstFrameIndex != in->firstFrame || spriteP->lastFrameIndex != in->lastFrame) &&
        in->firstFrame >= 0 && in->firstFrame <= in->lastFrame && in->lastFrame < spriteP->maxFrames) {
        spriteP->firstFrameIndex = in->firstFrame;
        spriteP->lastFrameIndex = in->lastFrame;
    }
    if (spriteP->drawData->horizMoveDelta != in->moveDX || spriteP->drawData->vertMoveDelta != in->moveDY)
        SWSetSpriteMoveDelta(spriteP, in->moveDX, in->moveDY);
    if (spriteP->curFrameIndex != in->frame && in->frame >= 0 && in->frame < spriteP->maxFrames)
        SWSetCurrentFrameIndex(spriteP, in->frame);
    spriteP->frameAdvance = in->frameAdvance;
    if (spriteP->frameTimeInterval != in->frameTime)
        SWSetSpriteFrameTime(spriteP, in->frameTime);
    if (spriteP->drawData->scaledWidthFactor != in->scaleW || spriteP->drawData->scaledHeightFactor != in->scaleH)
        SWSetSpriteScaledFactor(spriteP, in->scaleW, in->scaleH);
    if (spriteP->drawData->translucencyLevel != in->translucency)
        SWSetSpriteTranslucencyLevel(spriteP, in->translucency);
    if (in->moveProc < SDL_arraysize(kMoveProcs) && spriteP->realSpriteMoveProc != kMoveProcs[in->moveProc] &&
        MoveProcNumber(spriteP->realSpriteMoveProc) != kUnknownProc)
        SWSetSpriteMoveProc(spriteP, kMoveProcs[in->moveProc]);
    if (in->frameProc < SDL_arraysize(kFrameProcs) && spriteP->frameChangeProc != kFrameProcs[in->frameProc] &&
        FrameProcNumber(spriteP->frameChangeProc) != kUnknownProc)
        SWSetSpriteFrameProc(spriteP, kFrameProcs[in->frameProc]);
    if ((spriteP->isVisible != 0) != (in->visible != 0))
        SWSetSpriteVisible(spriteP, in->visible != 0);
    if ((spriteP->drawData->flippedHorizontal != 0) != (in->flipped != 0))
        SWSetSpriteFlipX(spriteP, in->flipped != 0);
    if (in->numBytes == FieldsLength(kind->fields))
        ReadFields(spriteP, kind->fields, in->bytes);
}

static void ApplySnapshot(const RoomSnapshot *snap)
{
    SpriteLayerPtr layerP;
    SpritePtr spriteP, heroP = GetHeroSprite();
    const SyncKind *kind;
    int i, start = 0;

    if (snap->count == 0)
        return;
    gSyncStats.applied++;
    ReportSyncStats();
    for (layerP = SWGetNextSpriteLayer(gSpriteWorldP, NULL); layerP != NULL;
         layerP = SWGetNextSpriteLayer(gSpriteWorldP, layerP)) {
        if (IsHeroLayer(layerP))
            continue;
        for (spriteP = SWGetNextSprite(layerP, NULL); spriteP != NULL; spriteP = SWGetNextSprite(layerP, spriteP)) {
            if (spriteP->spriteRemoval != kDontRemoveSprite || (kind = KindOf(spriteP)) == NULL)
                continue;
                // the same sprites in the same order, as a rule: look from where the last one was
            for (i = 0; i < snap->count; i++) {
                const SyncSprite *in = &snap->sprites[(start + i) % snap->count];
                if (in->objectID == GAME_SPRITE(spriteP)->objectID && in->type == spriteP->userData) {
                    ApplySprite(spriteP, kind, in, heroP, snap->remote);
                    start = (start + i + 1) % snap->count;
                    break;
                }
            }
        }
    }
}

/// From the player's game, before its frame: the keeper's room, if someone else keeps it.
void RoomSyncBeforeFrame(void)
{
    int me = SplitCurrentPlayer(), keeper;
    const RoomSnapshot *snap;

    if (!SyncOn() || !RunningRoom())
        return;
    keeper = KeeperOf(gCurrentLevel);
    {
        static short loggedRoom[kMaxPlayers];
        static int loggedKeeper[kMaxPlayers];
        if (me >= 0 && me < kMaxPlayers && (loggedRoom[me] != gCurrentLevel || loggedKeeper[me] != keeper)) {
            loggedRoom[me] = gCurrentLevel;
            loggedKeeper[me] = keeper;
            if (keeper >= 0)
                GameLog("rooms: room %d is kept by player %d (player %d is there)", gCurrentLevel, keeper + 1, me + 1);
        }
    }
    if (keeper < 0 || keeper == me)
        return;
    snap = &gSync.snapshots[keeper];
    if (snap->room != gCurrentLevel || gSync.frame - snap->frame > kMaxAge || snap->serial == gLastApplied[keeper])
        return;
    gLastApplied[keeper] = snap->serial;        // once: in between, this game runs the room itself
    ApplySnapshot(snap);
}

/// Testing aid (MM_DEBUG_ROOMSYNC_TRACE=<file>): every frame, the wall-clock time and where this
/// computer has each synced sprite of its player's room, to compare two computers' files.
static void TraceRoom(short room)
{
    static FILE *file;
    static int tried;
    SpriteLayerPtr layerP;
    SpritePtr spriteP;
    struct timespec now;

    if (!tried) {
        tried = 1;
        if (getenv("MM_DEBUG_ROOMSYNC_TRACE") != NULL)
            file = fopen(getenv("MM_DEBUG_ROOMSYNC_TRACE"), "w");
    }
    if (file == NULL || room < 0 || SplitCurrentPlayer() != NetLocalPlayer())
        return;
    clock_gettime(CLOCK_REALTIME, &now);
    for (layerP = SWGetNextSpriteLayer(gSpriteWorldP, NULL); layerP != NULL;
         layerP = SWGetNextSpriteLayer(gSpriteWorldP, layerP)) {
        if (IsHeroLayer(layerP))
            continue;
        for (spriteP = SWGetNextSprite(layerP, NULL); spriteP != NULL; spriteP = SWGetNextSprite(layerP, spriteP))
            if (spriteP->spriteRemoval == kDontRemoveSprite && KindOf(spriteP) != NULL)
                fprintf(file, "%.3f %d %ld %d %.1f %.1f\n", now.tv_sec * 1000.0 + now.tv_nsec / 1e6, room,
                        (long)GAME_SPRITE(spriteP)->objectID, (int)spriteP->userData, spriteP->drawData->horizLoc,
                        spriteP->drawData->vertLoc);
    }
    fflush(file);
}

/// From the player's game, after its frame: which room it's running, and the snapshot if it
/// keeps that room.
void RoomSyncAfterFrame(void)
{
    static struct { short room; Uint32 since, leftAt; } before[kMaxPlayers];     // the room just left
    int me = SplitCurrentPlayer();
    short room = RunningRoom() ? gCurrentLevel : -1;
    Uint32 now = SDL_GetTicks();

    if (!SyncOn() || me < 0 || me >= kMaxPlayers)
        return;
    if (gSync.players[me].room != room) {
            // A player stepping out through a doorway and straight back in (or opening the map
            // for a moment) is still the one who has been there longest. Counted as new, they
            // handed the room to someone else and took it back, and every handover made each
            // computer correct its room towards the other's: things jumped back and forth.
        Uint32 since = now;
        if (room >= 0 && room == before[me].room && now - before[me].leftAt < kComeBackMs)
            since = before[me].since;
        if (gSync.players[me].room >= 0) {
            before[me].room = gSync.players[me].room;
            before[me].since = gSync.players[me].since;
            before[me].leftAt = now;
        }
        gSync.players[me].room = room;
        gSync.players[me].since = since;
    }
    NoteHistory(room, KeeperOf(room) == me);
    TraceRoom(room);
    if (room >= 0 && KeeperOf(room) == me)
        TakeSnapshot(&gSync.snapshots[me]);
    else
        gSync.snapshots[me].room = -1;
}

// ---------------------------------------------------------------------------
// Several computers

/// Arcade Split Screen on several computers: the room a player elsewhere is running (from
/// their kMsgPhantom), and for how long.
void RoomSyncSetRemotePlayer(int player, short room, Uint32 roomMs)
{
    Uint32 now = SDL_GetTicks(), since = now - (roomMs < now ? roomMs : now);

    if (player < 0 || player >= kMaxPlayers)
        return;
        // Each message's estimate of when they came in is off by the network's delay, which
        // varies. Taken every time, it wobbled: with two players who came in about a second apart
        // (kSameKeeperMs) the room changed hands every message, and the room jumped back and forth
        // with it. The first estimate stays, unless one is far off (they left and came back).
    if (gSync.players[player].room != room || abs((Sint32)(since - gSync.players[player].since)) > kResinceMs)
        gSync.players[player].since = since;
    gSync.players[player].room = room;
    if (room < 0)
        gSync.snapshots[player].room = -1;
}

/// How long this computer's player has been running their room (for the others' keeper choice).
Uint32 RoomSyncLocalRoomMs(int player)
{
    if (player < 0 || player >= kMaxPlayers || gSync.players[player].room < 0)
        return 0;
    return SDL_GetTicks() - gSync.players[player].since;
}

short RoomSyncLocalRoom(int player)
{
    return player >= 0 && player < kMaxPlayers ? gSync.players[player].room : -1;
}

/// Once a frame on several computers: the room this computer's player keeps, to the others in
/// it, now and then.
void RoomSyncNetFrame(void)
{
    static Uint8 data[2 + 2 + kMaxSyncSprites * (kSnapHeader + kMaxSyncBytes)];
    const RoomSnapshot *snap;
    int me = NetLocalPlayer(), i, n, others = 0;

    if (!SyncOn() || !NetArcadeActive() || me < 0 || me >= kMaxPlayers || gSync.frame % kSendEvery != 0)
        return;
    snap = &gSync.snapshots[me];
    if (snap->room < 0 || KeeperOf(snap->room) != me)
        return;
    for (i = 0; i < kMaxPlayers; i++)
        if (i != me && gSync.players[i].room == snap->room)
            others++;
    if (others == 0)
        return;
    NetPutU16(data, (Uint16)snap->room);
    NetPutU16(data + 2, (Uint16)snap->count);
    for (i = 0, n = 4; i < snap->count; i++) {
        const SyncSprite *sp = &snap->sprites[i];
        NetPutU32(data + n, (Uint32)sp->objectID);
        NetPutU16(data + n + 4, (Uint16)sp->type);
        NetPutF32(data + n + 6, sp->x);
        NetPutF32(data + n + 10, sp->y);
        NetPutU32(data + n + 14, (Uint32)sp->frame);
        NetPutU32(data + n + 18, (Uint32)sp->frameAdvance);
        NetPutU32(data + n + 22, (Uint32)sp->frameTime);
        NetPutF32(data + n + 26, sp->scaleW);
        NetPutF32(data + n + 30, sp->scaleH);
        NetPutU32(data + n + 34, sp->translucency);
        NetPutU16(data + n + 38, sp->moveProc);
        NetPutU16(data + n + 40, sp->frameProc);
        data[n + 42] = (Uint8)(sp->visible | sp->flipped << 1);
        data[n + 43] = sp->numBytes;
        NetPutF32(data + n + 44, sp->moveDX);
        NetPutF32(data + n + 48, sp->moveDY);
        NetPutU32(data + n + 52, (Uint32)sp->firstFrame);
        NetPutU32(data + n + 56, (Uint32)sp->lastFrame);
        memcpy(data + n + kSnapHeader, sp->bytes, sp->numBytes);
        n += kSnapHeader + sp->numBytes;
    }
    NetSendRoomSnapshot(data, n);
    gSyncStats.sent++;
    ReportSyncStats();
}

/// A snapshot from another computer's keeper.
void RoomSyncReceive(int from, const Uint8 *data, int length)
{
    RoomSnapshot *snap;
    int count, i, n;

    if (from < 0 || from >= kMaxPlayers || length < 4)
        return;
    snap = &gSync.snapshots[from];
    count = NetGetU16(data + 2);
    if (count > kMaxSyncSprites)
        count = kMaxSyncSprites;
    for (i = 0, n = 4; i < count && n + kSnapHeader <= length; i++) {
        SyncSprite *sp = &snap->sprites[i];
        sp->objectID = (Sint32)NetGetU32(data + n);
        sp->type = (Sint16)NetGetU16(data + n + 4);
        sp->x = NetGetF32(data + n + 6);
        sp->y = NetGetF32(data + n + 10);
        sp->frame = (Sint32)NetGetU32(data + n + 14);
        sp->frameAdvance = (Sint32)NetGetU32(data + n + 18);
        sp->frameTime = (Sint32)NetGetU32(data + n + 22);
        sp->scaleW = NetGetF32(data + n + 26);
        sp->scaleH = NetGetF32(data + n + 30);
        sp->translucency = NetGetU32(data + n + 34);
        sp->moveProc = NetGetU16(data + n + 38);
        sp->frameProc = NetGetU16(data + n + 40);
        sp->visible = data[n + 42] & 1;
        sp->flipped = (data[n + 42] >> 1) & 1;
        sp->numBytes = data[n + 43] > kMaxSyncBytes ? kMaxSyncBytes : data[n + 43];
        sp->moveDX = NetGetF32(data + n + 44);
        sp->moveDY = NetGetF32(data + n + 48);
        sp->firstFrame = (Sint32)NetGetU32(data + n + 52);
        sp->lastFrame = (Sint32)NetGetU32(data + n + 56);
        if (n + kSnapHeader + sp->numBytes > length)
            break;
        memcpy(sp->bytes, data + n + kSnapHeader, sp->numBytes);
        n += kSnapHeader + data[n + 43];
    }
    snap->count = i;
    snap->remote = true;
    gSyncStats.received++;
    ReportSyncStats();
    snap->room = (short)NetGetU16(data);
    snap->frame = gSync.frame;
    snap->serial = ++gSync.serial;
}
