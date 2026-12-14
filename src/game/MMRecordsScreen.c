/*
 * MMRecordsScreen.c — the online leaderboard in the game, added by this version: one mansion's
 * best records on the lobby server (MMLeaderboard.c sends them, MMOnline.c asks for them), for
 * each way of playing (alone, together, Arcade; Ghost Race once races send records) and each
 * difficulty.
 *
 * Opened from the High Scores screen (the "Online records" line, R, or a controller's Triangle /
 * Y) and from Choose a Mansion (Triangle / Y, or R, on a mansion). Drawn with the Players &
 * Friends screen's kit (MMUIKit.inc), in design coordinates (1280x960).
 */

#include "MMGame.h"
#include "MMProtos.h"
#include "MMFont.h"
#include "BlitKernel.h"

#include "MMUIKit.inc"

#if !defined(MM_PS3)
#define kAskOnThread 1      ///< the lobby is asked on a thread (the PS3 waits, the screen saying so)
#endif

#define kNumModes   4
enum { kIDBack = 1, kIDMode = 0x100, kIDDifficulty = 0x200 };
enum { kAskNone, kAsking, kAnswered, kFailed };

static const char *kModeKeys[kNumModes] = { "solo", "coop", "arcade", "race" };
static const char *kModeNames[kNumModes] = { "Alone", "Together", "Arcade", "Ghost Race" };
static const char *kDifficultyNames[3] = { "Easy", "Normal", "Hard" };

/// The table's place (design units).
static const Rect kTable = { 124, 292, 1156, 840 };

static struct {
    Boolean     active;
    char        mansion[256];       ///< as shown
    Boolean     standard;           ///< one of the game's mansions (its name has the difficulty)
    int         mode, difficulty;
    GLuint      picture;

        // the lobby's answer for each difficulty
    int         state[3];
    OnlineBoard boards[3][kNumModes];
    int         numBoards[3];
    char        why[3][200];
    Uint32      answeredAt[3];

        // the question on its way (asking: which difficulty, -1 none)
    int         asking, askFrames;
    SDL_atomic_t done;
    SDL_Thread  *thread;
    char        askName[300], askKey[17];
    OnlineBoard askBoards[kNumModes];
    int         askCount;
    char        askWhy[200];

    Uint32      openedAt;
    int         keyPresses;
    CallBackPtr savedPostDraw;
    MMEventCallbackPtr savedCallback;
} gRS;

// ---------------------------------------------------------------------------
// Asking the lobby

/// The name the records were sent with: a standard mansion's has its difficulty after it.
static void RecordName(int difficulty, char *out, size_t size)
{
    if (gRS.standard)
        snprintf(out, size, "%s %s", gRS.mansion, kDifficultyNames[difficulty]);
    else
        snprintf(out, size, "%s", gRS.mansion);
}

static int AskWorker(void *unused)
{
    (void)unused;
    gRS.askCount = OnlineGetRecords(gRS.askName, gRS.askKey, gRS.asking, gRS.askBoards, kNumModes, gRS.askWhy,
                                     sizeof(gRS.askWhy));
    SDL_AtomicSet(&gRS.done, 1);
    return 0;
}

static void Ask(int difficulty)
{
    if (gRS.asking >= 0 || gRS.state[difficulty] == kAsking || gRS.state[difficulty] == kAnswered)
        return;
    gRS.asking = difficulty;
    gRS.state[difficulty] = kAsking;
    RecordName(difficulty, gRS.askName, sizeof(gRS.askName));
    snprintf(gRS.askKey, sizeof(gRS.askKey), "%s", LeaderboardKnownKey(gRS.askName));
    gRS.askWhy[0] = 0;
    gRS.askFrames = 0;
    SDL_AtomicSet(&gRS.done, 0);
#ifdef kAskOnThread
    gRS.thread = SDL_CreateThread(AskWorker, "records", NULL);
    if (gRS.thread == NULL)
        AskWorker(NULL);
#endif
}

/// Once a frame: takes in the answer when it came. (On the PS3, asks now: the screen already
/// says it's asking.)
static void PumpAsk(void)
{
    int d = gRS.asking, i, j;

    if (d < 0)
        return;
#ifndef kAskOnThread
    if (++gRS.askFrames == 3)          // (once the screen saying so was drawn)
        AskWorker(NULL);
#endif
    if (!SDL_AtomicGet(&gRS.done))
        return;
    if (gRS.thread != NULL) {
        SDL_WaitThread(gRS.thread, NULL);
        gRS.thread = NULL;
    }
    gRS.asking = -1;
    gRS.answeredAt[d] = SDL_GetTicks();
    if (gRS.askCount < 0) {
        gRS.state[d] = kFailed;
        snprintf(gRS.why[d], sizeof(gRS.why[d]), "%s", gRS.askWhy[0] ? gRS.askWhy : "No answer from the lobby.");
        return;
    }
    gRS.state[d] = kAnswered;
    memset(gRS.boards[d], 0, sizeof(gRS.boards[d]));
    gRS.numBoards[d] = 0;
    for (i = 0; i < gRS.askCount; i++)          // (kept in the order of kModeKeys)
        for (j = 0; j < kNumModes; j++)
            if (strcmp(gRS.askBoards[i].mode, kModeKeys[j]) == 0) {
                gRS.boards[d][j] = gRS.askBoards[i];
                gRS.numBoards[d]++;
            }
    if (d == gRS.difficulty && gRS.boards[d][gRS.mode].count == 0)     // (shows a way that has records)
        for (j = 0; j < kNumModes; j++)
            if (gRS.boards[d][j].count > 0) {
                gRS.mode = j;
                break;
            }
}

/// Ghost Race records aren't sent yet (a race's score isn't the team's): its tab shows only when
/// the lobby has some.
static Boolean ModeShown(int mode)
{
    return mode != 3 || gRS.boards[gRS.difficulty][3].count > 0;
}

// ---------------------------------------------------------------------------
// Drawing

static void TimeText(long seconds, char *out, size_t size)
{
    if (seconds >= 3600)
        snprintf(out, size, "%ld:%02ld:%02ld", seconds / 3600, seconds / 60 % 60, seconds % 60);
    else
        snprintf(out, size, "%ld:%02ld", seconds / 60, seconds % 60);
}

static void ScoreText(long score, char *out, size_t size)
{
    if (score >= 1000000)
        snprintf(out, size, "%ld,%03ld,%03ld", score / 1000000, score / 1000 % 1000, score % 1000);
    else if (score >= 1000)
        snprintf(out, size, "%ld,%03ld", score / 1000, score % 1000);
    else
        snprintf(out, size, "%ld", score);
}

/// The places' medals: gold, silver, bronze, then a plain number.
static void Medal(int place, float x, float y, float alpha)
{
    static const Uint32 tops[] = { 0xffe27a, 0xeef1f5, 0xf0b27a }, bottoms[] = { 0xc8901e, 0x9aa3ad, 0xa8642a };
    char text[8];

    snprintf(text, sizeof(text), "%d", place);
    if (place <= 3) {
        Shadow(R(x - 17, y - 17, x + 17, y + 17), 4, alpha * 0.35f);
        Card(R(x - 17, y - 17, x + 17, y + 17), 17, 2, Alpha(Bright(Hex(bottoms[place - 1]), 0.7f), alpha),
             Alpha(Hex(tops[place - 1]), alpha), Alpha(Hex(bottoms[place - 1]), alpha));
        TextAt(gUI.titleFont, 22, text, x, y + 8, 1, Alpha(Hex(0x3a2714), alpha), 0, 0);
    } else
        TextAt(gUI.titleFont, 22, text, x, y + 8, 1, Alpha(kInkSoft, alpha), 0, 0);
}

static void DrawSpinner(float x, float y, float alpha)
{
    float t = SDL_GetTicks() / 1000.0f;
    int i;

    for (i = 0; i < 8; i++) {
        float a = t * 5 + i * kPi / 4, fade = (float)(i + 1) / 8;
        Disc(x + cosf(a) * 18, y + sinf(a) * 18, 4.5f, Alpha(kGoldDark, alpha * fade));
    }
}

static void DrawTable(SpriteWorldPtr w, float alpha)
{
    static const float kCol[] = { 182, 230, 790, 930, 1062 };      // place, players, score, time, secrets
    int d = gRS.difficulty, i, p;
    const OnlineBoard *board = &gRS.boards[d][gRS.mode];
    float rowH = 50, y0 = kTable.y0 + 58, appear = gRS.answeredAt[d] ? EaseOut(Since(gRS.answeredAt[d]) / 0.35f) : 0;
    char text[300];

    (void)w;
    Shadow(Inset(kTable, -8), 12, alpha * 0.4f);
    RoundRect(Inset(kTable, -8), 14, Alpha(kParchTop, alpha), Alpha(kParchBottom, alpha));
    TextAt(gUI.font, 15, "PLAYERS", kCol[1], kTable.y0 + 34, 0, Alpha(kInkSoft, alpha), 0, 0);
    TextAt(gUI.font, 15, "SCORE", kCol[2], kTable.y0 + 34, 2, Alpha(kInkSoft, alpha), 0, 0);
    TextAt(gUI.font, 15, "TIME", kCol[3], kTable.y0 + 34, 2, Alpha(kInkSoft, alpha), 0, 0);
    TextAt(gUI.font, 15, "SECRETS", kCol[4] + 40, kTable.y0 + 34, 2, Alpha(kInkSoft, alpha), 0, 0);
    Fill(R(kTable.x0 + 22, kTable.y0 + 46, kTable.x1 - 22, kTable.y0 + 47), Alpha(Hex(0xc8a868), alpha));

    if (gRS.state[d] == kAsking || gRS.state[d] == kAskNone) {
        DrawSpinner(640, 520, alpha);
        Text(20, "Asking the lobby for the records...", 640, 590, 1, Alpha(kInkSoft, alpha));
        return;
    }
    if (gRS.state[d] == kFailed) {
        TextAt(gUI.titleFont, 32, "The lobby can't be reached", 640, 500, 1, Alpha(kInk, alpha), 0, 0);
        Paragraph(18, gRS.why[d], 640, 546, 760, 26, Alpha(kInkSoft, alpha));
        Text(16, "Records are kept on the lobby server: the game needs to be online to show them.", 640, 640, 1,
             Alpha(kInkSoft, alpha * 0.85f));
        return;
    }
    if (board->count == 0) {
        TextAt(gUI.titleFont, 34, "No records yet", 640, 500, 1, Alpha(kInk, alpha * appear), 0, 0);
        snprintf(text, sizeof(text), "Beat %s on %s, %s, with nothing changed, and yours will be the first.",
                 gRS.mansion, kDifficultyNames[d],
                 gRS.mode == 0 ? "on your own" : gRS.mode == 1 ? "together" : gRS.mode == 2 ? "in Arcade"
                                                                                       : "in a Ghost Race");
        Paragraph(18, text, 640, 548, 760, 26, Alpha(kInkSoft, alpha * appear));
        return;
    }
    for (i = 0; i < board->count && i < kOnlineBoardSize; i++) {
        const OnlineRecordLine *l = &board->lines[i];
        float a = alpha * EaseOut(Clamp((Since(gRS.answeredAt[d]) - i * 0.03f) / 0.3f, 0, 1));
        float y = y0 + i * rowH, base = y + rowH / 2 + 7, slide = (1 - a / (alpha > 0 ? alpha : 1)) * 18;
        Rect row = R(kTable.x0 + 12, y + 3, kTable.x1 - 12, y + rowH - 3);

        if (i % 2 == 0)
            RoundRect(row, 8, Alpha(Hex(0xf1e2bc), a * 0.7f), Alpha(Hex(0xe8d4a4), a * 0.7f));
        if (i == 0)
            Glow(row, 6, Alpha(kGold, a * 0.25f));
        Medal(i + 1, kCol[0] + slide, y + rowH / 2, a);
        text[0] = 0;
        for (p = 0; p < l->numPlayers; p++) {
            if (p > 0)
                strncat(text, p == l->numPlayers - 1 ? " & " : ", ", sizeof(text) - strlen(text) - 1);
            strncat(text, l->players[p], sizeof(text) - strlen(text) - 1);
        }
        TextAt(gUI.font, 21, text, kCol[1] + slide, base, 0, Alpha(kInk, a), 0, kCol[2] - kCol[1] - 140);
        ScoreText(l->score, text, sizeof(text));
        TextAt(gUI.titleFont, 25, text, kCol[2] + slide, base, 2, Alpha(Hex(0x8a5a12), a), 0, 0);
        TimeText(l->seconds, text, sizeof(text));
        TextAt(gUI.font, 20, text, kCol[3] + slide, base, 2, Alpha(kInk, a), 0, 0);
        snprintf(text, sizeof(text), "%d%%", l->secrets);
        TextAt(gUI.font, 20, text, kCol[4] + 40 + slide, base, 2, Alpha(kInk, a), 0, 0);
    }
}

static void RecordsPostDraw(SpriteWorldPtr w)
{
    float alpha = EaseOut(Since(gRS.openedAt) / 0.25f), nameX;
    int i;

    if (gRS.savedPostDraw != NULL)
        gRS.savedPostDraw(w);
    if (w != gSpriteWorldP || !gRS.active)
        return;
    BeginDesign(w);
    gUI.numTargets = 0;
    Fill(R(-200, -200, 1480, 1160), Alpha(Hex(0x05020a), 0.72f * alpha));
    glPushMatrix();         // the window grows into place
    glTranslatef(640, 480, 0);
    glScalef(0.96f + 0.04f * alpha, 0.96f + 0.04f * alpha, 1);
    glTranslatef(-640, -480, 0);
    DrawFrame("Online Records", alpha);
    Button(kIDBack, R(116, 96, 206, 134), "Back", kStyleGray, true, alpha, 16);

        // the mansion: its picture and name
    nameX = kTable.x0;
    if (gRS.picture != 0) {
        Rect pic = R(kTable.x0, 176, kTable.x0 + 104, 246);
        Shadow(pic, 6, alpha * 0.5f);
        Card(Inset(pic, -3), 6, 2, Alpha(kGoldDark, alpha), Alpha(kGold, alpha), Alpha(kGoldDark, alpha));
        Image(gRS.picture, pic, alpha);
        nameX = pic.x1 + 18;
    }
    TextAt(gUI.titleFont, 34, gRS.mansion, nameX, 212, 0, Alpha(kWhite, alpha), 0.6f, 560 - (nameX - kTable.x0));
    Text(15, gRS.standard ? "One of the game's mansions" : "A custom mansion", nameX, 238, 0,
         Alpha(kLilac, alpha));

        // the way of playing, the difficulty
    for (i = 0; i < 3; i++) {
        Rect b = R(724 + i * 144, 176, 860 + i * 144, 210);
        if (i == 0)
            Text(14, "DIFFICULTY", b.x0 - 14, b.y1 - 12, 2, Alpha(kLilac, alpha));
        Button(kIDDifficulty + i, b, kDifficultyNames[i], gRS.difficulty == i ? kStyleGold : kStyleGray, true,
               alpha, 16);
    }
    for (i = 0; i < kNumModes; i++) {
        const OnlineBoard *board = &gRS.boards[gRS.difficulty][i];
        Rect b = R(724 + i * 108, 222, 828 + i * 108, 260);
        char label[40];
        if (!ModeShown(i))
            continue;
        if (gRS.state[gRS.difficulty] == kAnswered && board->count > 0)
            snprintf(label, sizeof(label), "%s (%d)", kModeNames[i], board->count);
        else
            snprintf(label, sizeof(label), "%s", kModeNames[i]);
        if (i == 0)
            Text(14, "PLAYED", b.x0 - 14, b.y1 - 13, 2, Alpha(kLilac, alpha));
        Button(kIDMode + i, b, label, gRS.mode == i ? kStyleBlue : kStyleGray, true, alpha, 15);
    }
    DrawTable(w, alpha);
    DrawFooter("Click a way of playing or a difficulty  -  Esc goes back",
#ifdef MM_PS3
               "Circle: back    L1/R1: way of playing    Triangle: difficulty",
#else
               "B: back    LB/RB: way of playing    Y: difficulty",
#endif
               alpha);
    glPopMatrix();
    EndDesign();
    DrawCursorOnTop();
}

// ---------------------------------------------------------------------------
// Input

static void Choose(int id)
{
    if (id == kIDBack)
        gRS.active = false;
    else if (id >= kIDMode && id < kIDMode + kNumModes) {
        gRS.mode = id - kIDMode;
        MMPlaySound(0x0b, 8, 1);
    } else if (id >= kIDDifficulty && id < kIDDifficulty + 3) {
        gRS.difficulty = id - kIDDifficulty;
        Ask(gRS.difficulty);
        if (!ModeShown(gRS.mode))
            gRS.mode = 0;
        MMPlaySound(0x0b, 8, 1);
    }
}

/// Keys and controllers move along the buttons: Back, the difficulties, the ways of playing.
static int Step(int from, int by)
{
    static const int order[] = { kIDBack, kIDDifficulty, kIDDifficulty + 1, kIDDifficulty + 2, kIDMode,
                                 kIDMode + 1, kIDMode + 2, kIDMode + 3 };
    int n = (int)SDL_arraysize(order), i;

    for (i = 0; i < n && order[i] != from; i++)
        ;
    if (i == n)
        return kIDMode + gRS.mode;
    do
        i = (i + by + n) % n;
    while (order[i] >= kIDMode && !ModeShown(order[i] - kIDMode));
    return order[i];
}

static void HandleInput(void)
{
    SWPoint mouse;
    Boolean down, clicked, released, moved;
    int presses = gRS.keyPresses | TakeControllerMenuPresses(), i;

    gRS.keyPresses = 0;
    down = DesignMouse(gSpriteWorldP, &mouse);
    moved = !gControllerHidesCursor && (mouse.h != gUI.mouse.h || mouse.v != gUI.mouse.v);
    clicked = down && !gUI.mouseWasDown && !gControllerHidesCursor;
    released = !down && gUI.mouseWasDown;
    if (moved || clicked)
        gUI.pointer = true;
    gUI.hover = 0;
    for (i = gUI.numTargets - 1; i >= 0; i--)
        if (Inside(gUI.targets[i].r, mouse.h, mouse.v)) {
            gUI.hover = gUI.targets[i].id;
            break;
        }
    if (clicked && gUI.hover != 0)
        gUI.focus = gUI.hover;
    gUI.mouseWasDown = down;
    gUI.mouse = mouse;
    if (released && gUI.hover != 0 && gUI.hover == gUI.focus && gUI.pointer) {
        Choose(gUI.hover);
        return;
    }
    if (presses & (kPadUp | kPadDown | kPadLeft | kPadRight)) {
        gUI.pointer = false;
        if (presses & (kPadLeft | kPadRight))
            gUI.focus = Step(gUI.focus, presses & kPadLeft ? -1 : 1);
        else if (presses & kPadUp)
            gUI.focus = gUI.focus >= kIDMode ? kIDDifficulty + gRS.difficulty : kIDBack;
        else
            gUI.focus = gUI.focus == kIDBack ? kIDDifficulty + gRS.difficulty : kIDMode + gRS.mode;
        MMPlaySound(0x0b, 8, 1);
    }
    if (presses & (kPadPageUp | kPadPageDown)) {
        do
            gRS.mode = (gRS.mode + (presses & kPadPageDown ? 1 : kNumModes - 1)) % kNumModes;
        while (!ModeShown(gRS.mode));
        if (gUI.focus >= kIDMode && gUI.focus < kIDMode + kNumModes)
            gUI.focus = kIDMode + gRS.mode;
        MMPlaySound(0x0b, 8, 1);
    }
    if (presses & kPadAlt2) {
        Choose(kIDDifficulty + (gRS.difficulty + 1) % 3);
        if (gUI.focus >= kIDDifficulty && gUI.focus < kIDDifficulty + 3)
            gUI.focus = kIDDifficulty + gRS.difficulty;
    }
    if (presses & kPadAccept) {
        gUI.pointer = false;
        if (gUI.focus == 0)
            gUI.focus = kIDMode + gRS.mode;
        else
            Choose(gUI.focus);
    }
    if (presses & kPadBack)
        gRS.active = false;
}

static Boolean RecordsEventCallback(SDL_Event *event)
{
    switch (event->type) {
        case SDL_MOUSEWHEEL:
            return true;
        case SDL_KEYUP:
            return !(event->key.keysym.mod & (KMOD_GUI | KMOD_CTRL | KMOD_ALT));
        case SDL_KEYDOWN:
            if (event->key.keysym.mod & (KMOD_GUI | KMOD_CTRL | KMOD_ALT))
                return false;
            switch (event->key.keysym.sym) {
                case SDLK_UP: case SDLK_KP_8:       gRS.keyPresses |= kPadUp; break;
                case SDLK_DOWN: case SDLK_KP_2:     gRS.keyPresses |= kPadDown; break;
                case SDLK_LEFT: case SDLK_KP_4:     gRS.keyPresses |= kPadLeft; break;
                case SDLK_RIGHT: case SDLK_KP_6:    gRS.keyPresses |= kPadRight; break;
                case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: gRS.keyPresses |= kPadAccept; break;
                case SDLK_ESCAPE: case SDLK_BACKSPACE: case SDLK_r: gRS.keyPresses |= kPadBack; break;
                case SDLK_TAB:                      gRS.keyPresses |= kPadAlt2; break;
                case SDLK_PAGEUP:                   gRS.keyPresses |= kPadPageUp; break;
                case SDLK_PAGEDOWN:                 gRS.keyPresses |= kPadPageDown; break;
                default: break;
            }
            return true;
        default:
            return false;
    }
}

/// Shows a mansion's online records until the player goes back: mansion is the name the game
/// shows (one of the game's own, or a custom mansion's file name without .zip), difficulty
/// 0 Easy, 1 Normal, 2 Hard.
void LeaderboardShowRecords(const char *mansion, int difficulty)
{
    char name[256];
    const char *pic;
    int i;

    memset(&gRS, 0, sizeof(gRS));
    snprintf(gRS.mansion, sizeof(gRS.mansion), "%s", mansion);
    StripStringFromEndOfCString(".zip", gRS.mansion, NULL);
    StripStringFromEndOfCString(".ZIP", gRS.mansion, NULL);
    for (i = 0; i <= 10; i++) {
        SWCopyPascalStringToCString(GetMansionNameFromIndex((short)i), name);
        if (strcmp(name, gRS.mansion) == 0)
            gRS.standard = true;
    }
    gRS.difficulty = difficulty >= 0 && difficulty <= 2 ? difficulty : 1;
    gRS.asking = -1;
    MakeKit();
    memset(gUI.targets, 0, sizeof(gUI.targets));
    gUI.numTargets = 0;
    gUI.focus = gUI.hover = 0;
    gUI.pointer = !gControllerHidesCursor;
    gUI.mouseWasDown = true;        // (the click that opened this isn't one here)
    pic = MansionPicturePath(gRS.mansion);
    if (pic != NULL && pic[0]) {
        PictureImage img;
        char why[200];
        memset(&img, 0, sizeof(img));
        if (PictureLoadFile(pic, &img, why, sizeof(why)))
            gRS.picture = PictureMakeTexture(img.rgba, img.w, img.h);
        PictureFree(&img);
    }
    gRS.active = true;
    gRS.openedAt = SDL_GetTicks();
    Ask(gRS.difficulty);
    gRS.savedPostDraw = gSpriteWorldP->postDrawCallBack;
    gRS.savedCallback = GetMMEventCallback();
    SWSetPostDrawCallBack(gSpriteWorldP, RecordsPostDraw);
    SetMMEventCallback(RecordsEventCallback);
    ControllerUseRawMenuInput(true);
    MMSetCursorForGame();

    while (gRS.active && !gQuitGame) {
        SWProcessSpriteWorld(gSpriteWorldP);
        SWAnimateSpriteWorld(gSpriteWorldP);
        ProcessSDLEvents();
        if (NetGameActive())
            NetPump();
        if (!gSpriteWorldP->frameHasOccurred) {
            SDL_Delay(1);
            continue;
        }
        PumpAsk();
        HandleInput();
    }

    gRS.active = false;
    if (gRS.thread != NULL) {
        SDL_WaitThread(gRS.thread, NULL);
        gRS.thread = NULL;
    }
    ControllerUseRawMenuInput(false);
    SetMMEventCallback(gRS.savedCallback);
    SWSetPostDrawCallBack(gSpriteWorldP, gRS.savedPostDraw);
    if (gRS.picture != 0)
        glDeleteTextures(1, &gRS.picture);
    gRS.picture = 0;
}
