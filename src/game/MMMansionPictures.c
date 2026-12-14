/*
 * MMMansionPictures.c — pictures for the mansion chooser (MMMansionChooser.c), added by this
 * version: each mansion's first room, and the room a team save was left in.
 *
 * They are taken from the game itself, the way the map takes its rooms' (GameMap.c): between two
 * frames the room is drawn once more without the hero, read back, made small and kept as a JPEG.
 * Drawing it changes nothing in the game. The game's own mansions and the custom ones that come
 * with this version have theirs in Game Data Extras/Mansion Pictures (made with the testing aid
 * MM_DEBUG_MANSION_PICTURES, tools/make_mansion_pictures.sh); any other mansion gets one in the
 * player's Mansion Pictures folder the first time it's played. The PS3 can't read the screen
 * back, so it shows the bundled pictures only. Split screen takes none (each player's view is a
 * part of the window).
 */

#include "MMGame.h"
#include "MMProtos.h"
#include <sys/stat.h>

#define kPictureW   320         ///< the room (640x432) at half size
#define kPictureH   216

static struct {
    char    mansion[256];       ///< the game's mansion, while its first room's picture is wanted
    short   firstLevel;
    short   lastLevel;          ///< the room the last picture was taken in
    Uint8   *room;              ///< the last picture taken (in a game of several: for a save)
} gPics = { "", -1, -1, NULL };

static Boolean Exists(const char *path)
{
    struct stat info;
    return stat(path, &info) == 0 && S_ISREG(info.st_mode);
}

/// A file name for the mansion: its name without ".zip" and, for the game's own, without the
/// difficulty (Falcon Manor Normal, Easy and Hard share a first room).
void MansionPictureKey(const char *mansion, char *key, size_t size)
{
    static const char *difficulties[] = { " Easy", " Normal", " Hard" };
    size_t i, n;
    short m;

    snprintf(key, size, "%s", mansion);
    StripStringFromEndOfCString(".zip", key, NULL);
    StripStringFromEndOfCString(".ZIP", key, NULL);
    for (i = 0; i < SDL_arraysize(difficulties); i++) {
        n = strlen(key);
        if (n > strlen(difficulties[i]) && strcmp(key + n - strlen(difficulties[i]), difficulties[i]) == 0) {
            char base[256];
            snprintf(base, sizeof(base), "%.*s", (int)(n - strlen(difficulties[i])), key);
            for (m = 0; m <= 10; m++) {
                char standard[256];
                SWCopyPascalStringToCString(GetMansionNameFromIndex(m), standard);
                if (strcmp(standard, base) == 0) {
                    snprintf(key, size, "%s", base);
                    break;
                }
            }
        }
    }
    for (i = 0; key[i]; i++)
        if (key[i] == '/' || key[i] == '\\' || key[i] == ':')
            key[i] = '_';
}

static const char *OwnFolder(void)
{
    static char folder[1024];

    if (folder[0] == 0) {
        char base[1024];
        snprintf(base, sizeof(base), "%s", GetAppSupportPath(""));
        MMCreateDirectory(base, "Mansion Pictures");
        snprintf(folder, sizeof(folder), "%s/Mansion Pictures", base);
    }
    return folder;
}

/// The picture of the mansion's first room, if there is one: this computer's, else the bundled one.
const char *MansionPicturePath(const char *mansion)
{
    static char path[1400];
    char key[256], rel[300];
    const char *bundled;

    MansionPictureKey(mansion, key, sizeof(key));
    snprintf(path, sizeof(path), "%s/%s.jpg", OwnFolder(), key);
    if (Exists(path))
        return path;
    snprintf(rel, sizeof(rel), "Mansion Pictures/%s.jpg", key);
    bundled = GetExtrasFilePath(rel);
    if (bundled == NULL)
        return NULL;
    snprintf(path, sizeof(path), "%s", bundled);
    return path;
}

/// A save's picture ("<save>.jpg" next to it), if it has one.
const char *SavePicturePath(const char *savePath)
{
    static char path[1600];

    snprintf(path, sizeof(path), "%s", savePath);
    StripStringFromEndOfCString(".txt", path, NULL);
    StripStringFromEndOfCString(".mmteam", path, NULL);
    strcat(path, ".jpg");
    return Exists(path) ? path : NULL;
}

/// Half size, each pixel the average of four.
static void Shrink(const Uint8 *in, int w, int h, Uint8 *out)
{
    int x, y, c;

    for (y = 0; y < kPictureH; y++)
        for (x = 0; x < kPictureW; x++) {
            int sx = x * w / kPictureW, sy = y * h / kPictureH;
            int sx1 = SDL_min(sx + 1, w - 1), sy1 = SDL_min(sy + 1, h - 1);
            for (c = 0; c < 4; c++)
                out[(y * kPictureW + x) * 4 + c] =
                    (Uint8)((in[(sy * w + sx) * 4 + c] + in[(sy * w + sx1) * 4 + c] + in[(sy1 * w + sx) * 4 + c] +
                             in[(sy1 * w + sx1) * 4 + c] + 2) / 4);
            out[(y * kPictureW + x) * 4 + 3] = 255;
        }
}

/// RenderRoomForPicture's take(): the drawn room, made small (into gPics.room).
static void TakeRoom(short levelNumber)
{
    int w, h;
    Uint8 *pixels = SWReadWorkAreaPixels(gSpriteWorldP, &gSpriteWorldP->visScrollRect, &w, &h);

    (void)levelNumber;
    if (pixels == NULL)
        return;
    if (gPics.room == NULL)
        gPics.room = (Uint8 *)malloc(kPictureW * kPictureH * 4);
    if (gPics.room != NULL && w >= kPictureW && h >= kPictureH)
        Shrink(pixels, w, h, gPics.room);
    free(pixels);
}

/// A game starts in its mansion's first room (levelNumber): its picture is taken there if this
/// computer has none.
void MansionPicturesGameStarted(short levelNumber)
{
    gPics.mansion[0] = 0;
    gPics.lastLevel = -1;
    if (gPics.room != NULL) {
        free(gPics.room);
        gPics.room = NULL;
    }
#ifndef MM_PS3
    if (getenv("MM_DEBUG_START_ROOM") == NULL && (MansionPicturePath(gCurOpenMansionFileName) == NULL ||
                                                    getenv("MM_DEBUG_MANSION_PICTURES") != NULL)) {
        snprintf(gPics.mansion, sizeof(gPics.mansion), "%s", gCurOpenMansionFileName);
        gPics.firstLevel = levelNumber;
    }
#else
    (void)levelNumber;
#endif
}

/// Between frames (RunAnimationCore): in a room for the first time, its picture is taken if it's
/// the first room of a mansion without one, or in a game of several players (for a save).
void MansionPicturesBetweenFrames(void)
{
#ifndef MM_PS3
    Boolean first, team;
    const char *folder = getenv("MM_DEBUG_MANSION_PICTURES");

    if (gCurrentGameMode != kPlayingGameMode || gGameIsPaused || gSpriteWorldP == NULL || gSWSkipDrawing ||
        SplitScreenActive() || gCurrentLevel == gPics.lastLevel || gNumFrames < 2)
        return;
    first = gPics.mansion[0] && gCurrentLevel == gPics.firstLevel;
    team = IsMultiplayerGame();
    if (!first && !team)
        return;
    gPics.lastLevel = gCurrentLevel;
    RenderRoomForPicture(gCurrentLevel, TakeRoom);
    if (first && gPics.room != NULL) {
        char key[256], path[1400];
        MansionPictureKey(gPics.mansion, key, sizeof(key));
        snprintf(path, sizeof(path), "%s/%s.jpg", folder != NULL ? folder : OwnFolder(), key);
        if (PictureWriteJPEG(path, gPics.room, kPictureW, kPictureH, 86))
            printf("Mansion picture: %s\n", path);
        gPics.mansion[0] = 0;
        if (folder != NULL && getenv("MM_DEBUG_QUIT_AFTER_PICTURE") != NULL)
            gQuitGame = true;           // (tools/make_mansion_pictures.sh: one mansion a run)
    }
#endif
}

/// A save was made (savePath: the save, or its .txt or .mmteam): the room the players are in
/// goes next to it as its picture.
void MansionPicturesSaveMade(const char *savePath)
{
    char path[1600];

    if (gPics.room == NULL)
        return;
    snprintf(path, sizeof(path), "%s", savePath);
    StripStringFromEndOfCString(".txt", path, NULL);
    StripStringFromEndOfCString(".mmteam", path, NULL);
    strcat(path, ".jpg");
    PictureWriteJPEG(path, gPics.room, kPictureW, kPictureH, 82);
}
