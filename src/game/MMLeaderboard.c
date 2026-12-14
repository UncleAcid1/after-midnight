/*
 * MMLeaderboard.c — the online leaderboard (added by this version).
 *
 * When a mansion is beaten, the game's record (mansion, difficulty, way of playing, score, time,
 * secrets, players) goes to the lobby server, which keeps the best of each board and shows them
 * to everyone (MMOnline.c talks to it; server/mmhd_lobby.py keeps them).
 *
 * Only games played as shipped count: not when a cheat code or testing key was used, a testing
 * aid (MM_DEBUG_...) is on, a Fun setting changes how the game plays, or it's a replay. A mansion
 * is known by a hash of its rooms (every tile layer and sprite list), so a changed copy of a
 * mansion has a board of its own that nobody else is shown. (A changed program could still send
 * anything; the server checks every value and limits how often a player sends.)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "MMGame.h"
#include "MMProtos.h"
#include "MMGameProtos.h"
#include "MMExtras.h"

extern char **environ;

static Boolean gSpoiled = false;        ///< a cheat code or testing key in this game
static Boolean gSentThisGame = false;   ///< (one record a game, even if the end is shown twice)
static Boolean gArcadeGame = false;     ///< Arcade (split screen or online; also over by then)
static Boolean gGuestGame = false;      ///< played on another computer's game (the host sends; the
                                        ///  session has ended by the Mansion Complete screen)

/// A new game starts: nothing spoils it yet.
void LeaderboardNewGame(void)
{
    gSpoiled = false;
    LeaderboardContinuedGame();
}

/// A saved game goes on (its cheats are in gDidCheat): it can send a record of its own.
void LeaderboardContinuedGame(void)
{
    gSentThisGame = false;
    gGuestGame = (NetIsConnected() || NetPlayedTogether()) && NetLocalPlayer() != 0;
    gArcadeGame = SplitScreenMode() == kSplitModeCoop || NetArcadeActive();
}

/// A cheat code or testing key was used: this game's record isn't sent.
void LeaderboardNoteCheat(void)
{
    gSpoiled = true;
}

/// A testing aid is on (MM_DEBUG_..., also from the PS3's settings file).
static Boolean TestingAidsOn(void)
{
    char **e;

    for (e = environ; e != NULL && *e != NULL; e++)
        if (strncmp(*e, "MM_DEBUG_", 9) == 0)
            return true;
    return false;
}

/// A Fun setting that changes how the game plays (the ones a shared game takes from its host).
static Boolean FunChangesPlay(void)
{
    return gExtras.medusaLate || gExtras.piracyMedusas || gExtras.tooScared || gExtras.nineLives ||
           gExtras.espresso || gExtras.pinata || gExtras.moonGravity || gExtras.allSpiders || gExtras.pitchBlack;
}

/// Testing aid: MM_DEBUG_LEADERBOARD=1 sends records even with cheats and testing aids, but only
/// to a lobby server on this computer or the home network (MM_LOBBY), never the real one.
static Boolean TestLobbyTakesAnything(void)
{
    const char *lobby = OnlineLobbyAddress();

    if (getenv("MM_DEBUG_LEADERBOARD") == NULL)
        return false;
    return strncmp(lobby, "127.", 4) == 0 || strncmp(lobby, "localhost", 9) == 0 ||
           strncmp(lobby, "192.168.", 8) == 0 || strncmp(lobby, "10.", 3) == 0;
}

/// Why this game's record can't go to the online leaderboard (NULL: it can).
const char *LeaderboardWhyNot(void)
{
    if (TestLobbyTakesAnything())
        return NULL;
    if (gSpoiled || gDidCheat)
        return "cheats were used";
    if (TestingAidsOn())
        return "testing aids are on";
    if (FunChangesPlay())
        return "Fun settings change the game";
    if (gPlayingGameMovie || IsMoviePlaying())
        return "it's a replay";
    if (gEditorIsRunning)
        return "the editor is open";
    if (SplitScreenMode() == kSplitModeRace || (NetRaceActive() && !NetArcadeActive()))
        return "races aren't on the leaderboard yet";
    return NULL;
}

// ---------------------------------------------------------------------------
// Which mansion: a hash of its rooms

static Uint64 Mix(Uint64 h, const void *data, size_t n)
{
    const Uint8 *p = (const Uint8 *)data;

    while (n-- > 0) {
        h ^= *p++;
        h *= 1099511628211ULL;          // FNV-1a, 64 bits
    }
    return h;
}

static Uint64 MixInt(Uint64 h, long v)
{
    Uint8 b[4];

    b[0] = (Uint8)(v >> 24); b[1] = (Uint8)(v >> 16); b[2] = (Uint8)(v >> 8); b[3] = (Uint8)v;
    return Mix(h, b, 4);                // (the same bytes on every computer, PS3 included)
}

/// The open mansion's key: 16 hex digits from every room's tile layers and sprites, read the
/// way the game reads them (from folders, a .zip or the PS3's packs alike). Kept for later.
const char *LeaderboardMansionKey(void)
{
    static const char *const kTypes[7] = { "TMAP", "TMAQ", "TMAR", "TMAS", "TMAT", "TMAU", "TMAV" };
    static char key[17], keyPath[600];
    TileMapStructPtr t;
    Uint64 h = 14695981039346656037ULL;
    char path[800];
    short level, resID, row, col;
    int layer, rooms = 0;

    if (key[0] != 0 && strcmp(keyPath, gCurOpenMansionFilePath) == 0)
        return key;
    for (level = 0; level < 32000; level++) {
        unsigned char *data;
        long size;
        resID = GEGetLevelResID(level, 1, 200);
        if (!Resource1Exists("TMAP", resID))
            continue;
        rooms++;
        h = MixInt(h, level);
        for (layer = 0; layer < 7; layer++) {
            snprintf(path, sizeof(path), "%s'%s'/%05d", gCurOpenMansionFilePath, kTypes[layer], resID);
            t = NULL;
            if (SWLoadTileMap(path, &t) != kNoError || t == NULL) {
                h = MixInt(h, -1);
                continue;
            }
            h = MixInt(h, t->numRows);
            h = MixInt(h, t->numCols);
            for (row = 0; row < t->numRows; row++)
                for (col = 0; col < t->numCols; col++)
                    h = MixInt(h, t->tileMap[row][col]);
            SWDisposeTileMap(&t);
        }
        size = GetSPRTResourceSize(resID);
        data = size > 0 ? (unsigned char *)MMGetResource("SPRT", resID, (size_t)size + 4) : NULL;
        h = MixInt(h, size);
        if (data != NULL) {
            h = Mix(h, data, (size_t)size);
            free(data);
        }
    }
    snprintf(key, sizeof(key), "%016llx", (unsigned long long)h);
    snprintf(keyPath, sizeof(keyPath), "%s", gCurOpenMansionFilePath);
    printf("Leaderboard: mansion %s has %d rooms, key %s\n", gMansionFilename, rooms, key);
    return key;
}

/// The keys of mansions finished on this computer (to show their boards later): one line each,
/// key, a tab, the mansion's name.
static const char *KeysPath(void)
{
    static char path[1200];

    snprintf(path, sizeof(path), "%s/Online Records.txt", GetAppSupportPath(""));
    return path;
}

static void RememberKey(const char *mansion, const char *key)
{
    char lines[200][96], line[200];
    int n = 0, i;
    FILE *f = fopen(KeysPath(), "r");

    while (f != NULL && n < 199 && fgets(line, sizeof(line), f) != NULL) {
        char *tab = strchr(line, '\t');
        line[strcspn(line, "\r\n")] = 0;
        if (tab != NULL && strcmp(tab + 1, mansion) != 0)
            snprintf(lines[n++], sizeof(lines[0]), "%s", line);
    }
    if (f != NULL)
        fclose(f);
    snprintf(lines[n++], sizeof(lines[0]), "%s\t%s", key, mansion);
    f = fopen(KeysPath(), "w");
    if (f == NULL)
        return;
    for (i = 0; i < n; i++)
        fprintf(f, "%s\n", lines[i]);
    fclose(f);
}

/// The key remembered for a mansion (by name), or "" (the server then uses the shipped one).
const char *LeaderboardKnownKey(const char *mansion)
{
    static char key[17];
    char line[200];
    FILE *f = fopen(KeysPath(), "r");

    key[0] = 0;
    while (f != NULL && fgets(line, sizeof(line), f) != NULL) {
        char *tab = strchr(line, '\t');
        line[strcspn(line, "\r\n")] = 0;
        if (tab != NULL && tab - line == 16 && strcmp(tab + 1, mansion) == 0) {
            memcpy(key, line, 16);
            key[16] = 0;
        }
    }
    if (f != NULL)
        fclose(f);
    return key;
}

// ---------------------------------------------------------------------------
// Sending

static void Ordinal(char *out, size_t size, int n)
{
    const char *suffix = (n % 100 >= 11 && n % 100 <= 13) ? "th" : n % 10 == 1 ? "st" : n % 10 == 2 ? "nd" :
                         n % 10 == 3 ? "rd" : "th";
    snprintf(out, size, "%d%s", n, suffix);
}

/*  A mansion was beaten: sends the record (if it counts), and says what happened in line (for
    the Mansion Complete screen). In a game on several computers, the host sends it. */
void LeaderboardMansionBeaten(char *line, size_t size)
{
    OnlineRecord r;
    const char *why = LeaderboardWhyNot();
    char error[200], place[16];
    int i, result;

    line[0] = 0;
    if (gSentThisGame)
        return;
    gSentThisGame = true;
    if (gGuestGame || ((NetIsConnected() || NetPlayedTogether()) && NetLocalPlayer() != 0)) {
        snprintf(line, size, "Online leaderboard: the host sends this game's record.");
        return;
    }
    if (why != NULL) {
        snprintf(line, size, "Not on the online leaderboard: %s.", why);
        GameLog("leaderboard: not sent (%s)", why);
        return;
    }
    memset(&r, 0, sizeof(r));
    snprintf(r.mansion, sizeof(r.mansion), "%s", gMansionFilename);
    StripStringFromEndOfCString(".zip", r.mansion, NULL);
    StripStringFromEndOfCString(".ZIP", r.mansion, NULL);
    snprintf(r.mkey, sizeof(r.mkey), "%s", LeaderboardMansionKey());
    r.difficulty = gDifficultySetting;
    r.mode = gArcadeGame || SplitScreenMode() == kSplitModeCoop || NetArcadeActive() ? "arcade" :
             GetNumPlayers() > 1 ? "coop" : "solo";
    r.score = gScore;
    r.seconds = gTimeSpentInMansion > 5 ? gTimeSpentInMansion : 5;
    r.secrets = GetPercentSecrets();
    r.numPlayers = GetNumPlayers() > 1 ? GetNumPlayers() : 1;
    if (r.numPlayers == 1) {
        SWCopyPascalStringToCString((ConstStringPtr)gCurrentPlayerName, r.players[0]);
        if (r.players[0][0] == 0)
            snprintf(r.players[0], sizeof(r.players[0]), "Player");
    } else {
        for (i = 0; i < r.numPlayers && i < kMaxPlayers; i++)
            snprintf(r.players[i], sizeof(r.players[i]), "%s", GetPlayerDisplayName(i));
    }
    snprintf(r.build, sizeof(r.build), "%s", __DATE__);
    RememberKey(r.mansion, r.mkey);
    result = OnlineSendRecord(&r, error, sizeof(error));
    if (result < 0) {
        snprintf(line, size, "Online leaderboard: not sent (%s)", error);
        GameLog("leaderboard: not sent: %s", error);
    } else if (result == 0) {
        snprintf(line, size, "Online leaderboard: sent (not in the top %d)", 50);
        GameLog("leaderboard: sent, not on the board");
    } else {
        Ordinal(place, sizeof(place), result);
        snprintf(line, size, "Online leaderboard: %s place!", place);
        GameLog("leaderboard: %s place", place);
    }
}
