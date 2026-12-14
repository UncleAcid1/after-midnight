/*
 * MMFriendsScreen.c — Players & Friends, added by this version: your profile card with your
 * picture and level, your friends (who's online, join or invite them), the players you've
 * played with, and choosing and cropping a picture (any photo: from Pictures, the Desktop or
 * Downloads, dropped on the window, or on the PS3 from a USB flash drive).
 *
 * Drawn with OpenGL over whatever screen opened it (the Options dialog in a game, or the
 * Multiplayer screen), in the game's colours: wood, midnight purple, parchment and gold.
 * Everything is in design coordinates (1280x960), like the Multiplayer screen. Mouse,
 * keyboard and controller all work: a controller moves between buttons by direction.
 */

#include "MMGame.h"
#include "MMProtos.h"
#include "MMFont.h"
#include "BlitKernel.h"
#include <dirent.h>
#include <sys/stat.h>
#include <time.h>

#include "MMUIKit.inc"

#if !defined(MM_PS3)
#define kThumbThread 1      ///< photos are decoded on a thread (the PS3 does one a frame)
#endif

#define kMaxPhotos      600
#define kThumbSize      160
#define kGridCols       4
#define kGridRows       2
#define kPhotoCols      5
#define kPhotoRows      3

enum { kPageFriends, kPagePicker, kPageCrop };
enum { kTabFriends, kTabPlayed };
#define kConfirmMachineID   1000

    // what a button does (the target's id: kind << 16 | index)
enum {
    kIDClose = 1, kIDTabFriends, kIDTabPlayed, kIDChangePicture, kIDRemovePicture, kIDCopyCode, kIDPagePrev,
    kIDPageNext, kIDAddByCode, kIDConfirmYes, kIDConfirmNo, kIDBack, kIDLookAgain, kIDRotate, kIDSave,
    kIDZoomIn, kIDZoomOut, kIDCropArea, kIDSlider, kIDUseOldCode, kIDMachineID, kIDUseOtherMachineID,
    kIDCardButton = 0x100, kIDCardRemove = 0x200, kIDPhoto = 0x300, kIDDropZone = 0x400
};
#define KIND(id)    ((id) & 0xff00)
#define INDEX(id)   ((id) & 0xff)

/// A person on a card: a friend, or someone played with.
typedef struct Person {
    char    id[16], name[64];
    Boolean friend, online, inThisGame, hosting;
    char    code[32];
    int     level;
    Uint32  lastPlayed;
} Person;

typedef struct PhotoFile {
    char    path[600];
    Uint32  mtime;
} PhotoFile;

typedef struct Thumb {
    volatile int state;         ///< 0 not asked, 1 asked, 2 decoding, 3 ready, 4 failed
    Uint8   *pixels;
    GLuint  texture;
} Thumb;

static struct {
    Boolean     active;
    int         page, tab, gridPage, photoPage;
    Uint32      pageShownAt, openedAt;
    CallBackPtr savedPostDraw;
    MMEventCallbackPtr savedCallback;
    int         keyPresses;
    float       wheel;
    char        dropped[1024];

        // the friends page
    Person      people[80];
    int         numPeople, numFriends;
    Boolean     canJoin, wantJoin;
    char        joinCode[32];
    int         confirmIndex;           ///< asking whether to remove people[confirmIndex] (-1 no;
                                        ///< kConfirmMachineID: whether to give the computer a new ID)
    Uint32      confirmAt;

    char        toast[160];
    Uint32      toastAt;

        // the picker
    PhotoFile   *photos;
    Thumb       *thumbs;
    int         numPhotos;
    Boolean     scanned;
    char        sources[200];
    SDL_mutex   *thumbLock;
    SDL_Thread  *thumbThread;
    volatile int thumbStop;
    int         wanted[kPhotoCols * kPhotoRows];
    int         numWanted;

        // cropping
    PictureImage image;
    GLuint      imageTexture, previewTexture;
    float       cropL, cropT, cropS;
    Boolean     dragging, sliding;
    float       dragDX, dragDY;
    Boolean     previewDirty;
    Uint8       preview[kPictureSize * kPictureSize * 4];
    char        problem[200];
} gFS = { false };

int PlayerLevel(const LifetimeStats *s)
{
    double xp;
    int level;

    if (s == NULL)
        return 1;
    xp = s->coinsCollected + 400.0 * s->mansionsBeaten + 10.0 * s->keysTurned + 4.0 * s->doorsOpened +
         20.0 * s->gamesStarted + s->secondsPlayed / 30.0;
    level = 1 + (int)sqrt(xp / 120.0);
    return level > 999 ? 999 : level;
}


/// A gold star with a number on it.
static void LevelStar(float x, float y, float size, int level, float alpha)
{
    char text[8];
    float wobble = sinf((float)SDL_GetTicks() / 900.0f) * 4;

    snprintf(text, sizeof(text), "%d", level);
    glPushMatrix();
    glTranslatef(x, y, 0);
    glRotatef(wobble, 0, 0, 1);
    glBindTexture(GL_TEXTURE_2D, gUI.star);
    {
        Rect s = R(-size / 2, -size / 2, size / 2, size / 2), d = Offset(s, 1.5f, 2.5f);
        glBegin(GL_QUADS);
        glColor4f(0, 0, 0, alpha * 0.4f);
        glTexCoord2f(0, 0); glVertex2f(d.x0, d.y0);
        glTexCoord2f(1, 0); glVertex2f(d.x1, d.y0);
        glTexCoord2f(1, 1); glVertex2f(d.x1, d.y1);
        glTexCoord2f(0, 1); glVertex2f(d.x0, d.y1);
        glColor4f(1.0f, 0.93f, 0.55f, alpha); glTexCoord2f(0, 0); glVertex2f(s.x0, s.y0);
        glTexCoord2f(1, 0); glVertex2f(s.x1, s.y0);
        glColor4f(0.93f, 0.62f, 0.12f, alpha); glTexCoord2f(1, 1); glVertex2f(s.x1, s.y1);
        glTexCoord2f(0, 1); glVertex2f(s.x0, s.y1);
        glEnd();
    }
    TextAt(gUI.font, size * (level >= 100 ? 0.27f : 0.34f), text, 0, size * 0.14f, 1, Alpha(kWhite, alpha), 0.7f, 0);
    glPopMatrix();
}

/// A player's picture in a white frame, with their online light.
static void Portrait(const char *id, Rect b, float alpha, int online, int level)
{
    float frame = (b.x1 - b.x0) * 0.04f + 1.5f;

    Shadow(b, 6, alpha * 0.35f);
    RoundRect(Inset(b, -frame), 12 + frame, Alpha(kWhite, alpha), Alpha(Hex(0xece6da), alpha));
    Image(PictureTexture(id), b, alpha);
    if (online > 0) {
        Color c = online == 2 ? kHosting : kOnline;
        float pulse = 1 + 0.15f * Pulse(4);
        Disc(b.x1 - 4, b.y1 - 4, 10, Alpha(kWhite, alpha));
        Disc(b.x1 - 4, b.y1 - 4, 7 * pulse, Alpha(c, alpha));
    }
    if (level > 0)
        LevelStar(b.x0 + 4, b.y0 + 4, (b.x1 - b.x0) * 0.36f, level, alpha);
}

/// Dashes round a rectangle (the "add" card, the drop zone, the friend code).
static void Dashes(Rect b, Color c)
{
    float x, y, dash = 10, gap = 7, t = 2;

    for (x = b.x0 + 6; x + dash <= b.x1 - 6; x += dash + gap) {
        Fill(R(x, b.y0, x + dash, b.y0 + t), c);
        Fill(R(x, b.y1 - t, x + dash, b.y1), c);
    }
    for (y = b.y0 + 6; y + dash <= b.y1 - 6; y += dash + gap) {
        Fill(R(b.x0, y, b.x0 + t, y + dash), c);
        Fill(R(b.x1 - t, y, b.x1, y + dash), c);
    }
}

static void Toast(const char *text)
{
    snprintf(gFS.toast, sizeof(gFS.toast), "%s", text);
    gFS.toastAt = SDL_GetTicks();
    MMPlaySound(0x0b, 8, 1);
}

// ---------------------------------------------------------------------------
// The people on the cards

static void TimeAgo(Uint32 when, char *out, size_t size)
{
    long ago = when ? (long)(time(NULL) - (time_t)when) : -1;

    if (ago < 0)
        snprintf(out, size, "Offline");
    else if (ago < 3600)
        snprintf(out, size, "Played just now");
    else if (ago < 86400)
        snprintf(out, size, "Played %ldh ago", ago / 3600);
    else if (ago < 86400 * 60)
        snprintf(out, size, "Played %ldd ago", ago / 86400);
    else
        snprintf(out, size, "Played long ago");
}

static void GatherPeople(void)
{
    OnlineFriend list[kMaxOnlineFriends];
    OnlineFriendStatus st;
    const char *myID = OnlineMyID();
    int n, i, p;

    gFS.numPeople = 0;
    gFS.numFriends = OnlineGetFriends(list, kMaxOnlineFriends);
    if (gFS.tab == kTabFriends) {
        n = gFS.numFriends;
        for (i = 0; i < n && gFS.numPeople < (int)SDL_arraysize(gFS.people); i++) {
            Person *q = &gFS.people[gFS.numPeople++];
            memset(q, 0, sizeof(*q));
            snprintf(q->id, sizeof(q->id), "%s", list[i].id);
            snprintf(q->name, sizeof(q->name), "%s", list[i].name);
            q->friend = true;
            q->lastPlayed = list[i].lastPlayed;
            if (OnlineFriendStatusFor(list[i].id, &st)) {
                q->online = st.online;
                q->hosting = st.code[0] != 0;
                snprintf(q->code, sizeof(q->code), "%s", st.code);
                q->level = st.level;
                if (st.online && st.name[0])
                    snprintf(q->name, sizeof(q->name), "%s", st.name);
            }
        }
            // online first, then the ones played with lately
        for (i = 1; i < gFS.numPeople; i++)
            for (p = i; p > 0; p--) {
                Person *a = &gFS.people[p - 1], *b = &gFS.people[p];
                int ka = a->hosting * 2 + a->online, kb = b->hosting * 2 + b->online;
                if (kb > ka || (kb == ka && b->lastPlayed > a->lastPlayed)) {
                    Person t = *a;
                    *a = *b;
                    *b = t;
                } else
                    break;
            }
        return;
    }
        // played with: whoever is in this game first, then the others
    for (p = 0; NetIsConnected() && p < NetNumPlayers(); p++) {
        const char *id = NetPlayerID(p);
        Person *q;
        if (id == NULL || !id[0] || strcmp(id, myID) == 0 || gFS.numPeople >= (int)SDL_arraysize(gFS.people))
            continue;
        q = &gFS.people[gFS.numPeople++];
        memset(q, 0, sizeof(*q));
        snprintf(q->id, sizeof(q->id), "%s", id);
        snprintf(q->name, sizeof(q->name), "%s", NetPlayerName(p));
        q->inThisGame = q->online = true;
        q->friend = OnlineIsFriend(id);
    }
    n = OnlineGetRecentPlayers(list, kMaxOnlineFriends);
    for (i = 0; i < n && gFS.numPeople < (int)SDL_arraysize(gFS.people); i++) {
        Person *q;
        for (p = 0; p < gFS.numPeople && strcmp(gFS.people[p].id, list[i].id) != 0; p++)
            ;
        if (p < gFS.numPeople || strcmp(list[i].id, myID) == 0)
            continue;
        q = &gFS.people[gFS.numPeople++];
        memset(q, 0, sizeof(*q));
        snprintf(q->id, sizeof(q->id), "%s", list[i].id);
        snprintf(q->name, sizeof(q->name), "%s", list[i].name);
        q->friend = OnlineIsFriend(list[i].id);
        q->lastPlayed = list[i].lastPlayed;
        if (OnlineFriendStatusFor(list[i].id, &st))
            q->level = st.level;
    }
}

static int CardsPerPage(void)
{
    return kGridCols * kGridRows;
}

static int NumGridPages(void)
{
    int items = gFS.numPeople + (gFS.tab == kTabFriends ? 1 : 0);      // (+ the "add a friend" card)
    return items <= 0 ? 1 : (items + CardsPerPage() - 1) / CardsPerPage();
}

// ---------------------------------------------------------------------------
// Drawing the pages




/// A small text link (centred on x), underlined when lit.
static void Link(int id, float x, float y, const char *label, Color litColor, float alpha)
{
    float w = TextWidth(gUI.font, 14, label);
    Rect r = R(x - w / 2 - 8, y - 21, x + w / 2 + 8, y + 9);
    Boolean lit = Lit(id);

    AddTarget(id, r, true);
    if (Focused(id))
        FocusRing(Inset(r, 3), 10, alpha * 0.6f);
    Text(14, label, x, y, 1, Alpha(lit ? litColor : kInkSoft, alpha));
    if (lit)
        Fill(R(x - w / 2, y + 3, x + w / 2, y + 4), Alpha(litColor, alpha));
}

static void DrawProfileCard(float alpha)
{
    Rect card = R(124, 190, 446, 842), polaroid, photo;
    LifetimeStats *s = ActiveStats();
    const char *myID = OnlineMyID();
    char text[96], name[256];
    float y;
    long minutes = s != NULL ? s->secondsPlayed / 60 : 0;
    int i;

    Shadow(card, 14, alpha * 0.5f);
    Card(card, 16, 2, Alpha(Hex(0xd4b878), alpha), Alpha(kParchTop, alpha), Alpha(kParchBottom, alpha));
    TextAt(gUI.titleFont, 26, "My Profile", 285, 232, 1, Alpha(kInk, alpha), 0, 0);

        // the picture, as a photo pinned a little crooked
    polaroid = R(195, 250, 375, 448);
    photo = R(207, 262, 363, 418);
    glPushMatrix();
    glTranslatef(285, 349, 0);
    glRotatef(-3.5f, 0, 0, 1);
    glTranslatef(-285, -349, 0);
    Shadow(polaroid, 10, alpha * 0.45f);
    RoundRect(polaroid, 6, Alpha(kWhite, alpha), Alpha(Hex(0xf0ebe0), alpha));
    Image(PictureTexture(myID), photo, alpha);
    glPopMatrix();
        // a pin
    Disc(286, 254, 8, Alpha(Hex(0x8e1d1d), alpha));
    Disc(284, 252, 3, Alpha(Hex(0xff8a7a), alpha));
    Shadow(R(343, 296, 397, 314), 4, alpha * 0.35f);
    RoundRect(R(343, 296, 397, 314), 9, Alpha(Hex(0x4a2f6e), alpha), Alpha(Hex(0x2c1a45), alpha));
    TextAt(gUI.font, 11, "LEVEL", 370, 310, 1, Alpha(Hex(0xf3d27a), alpha), 0, 0);
    LevelStar(370, 262, 66, PlayerLevel(s), alpha);

    SWCopyPascalStringToCString((ConstStringPtr)gCurrentPlayerName, name);
    TextAt(gUI.font, 28, name[0] ? name : "Player", 285, 488, 1, Alpha(kInk, alpha), 0, 290);

        // stats, each with a little sign
    y = 526;
    for (i = 0; i < 3; i++) {
        static const Uint32 dots[] = { 0x8e44ad, 0xe6b422, 0x2e86c1 };
        const char *label = i == 0 ? "Mansions beaten" : i == 1 ? "Coins found" : "Time played";
        if (i == 0)
            snprintf(text, sizeof(text), "%ld", s != NULL ? s->mansionsBeaten : 0L);
        else if (i == 1)
            snprintf(text, sizeof(text), "%ld", s != NULL ? s->coinsCollected : 0L);
        else
            snprintf(text, sizeof(text), "%ldh %02ldm", minutes / 60, minutes % 60);
        Fill(R(150, y + 8, 420, y + 9), Alpha(Hex(0xd6c294), alpha));
        Disc(160, y - 6, 7, Alpha(Hex(dots[i]), alpha));
        Disc(158, y - 8, 2.5f, Alpha(Hex(0xffffff), alpha * 0.6f));
        Text(16, label, 176, y, 0, Alpha(kInkSoft, alpha));
        Text(18, text, 420, y, 2, Alpha(kInk, alpha));
        y += 34;
    }

        // the friend code, on a ticket
    {
        Rect ticket = R(146, 628, 424, 702);
        RoundRect(ticket, 10, Alpha(Hex(0xfffaf0), alpha), Alpha(Hex(0xf6ecd4), alpha));
        Dashes(Inset(ticket, 4), Alpha(Hex(0xc8a868), alpha));
        Text(13, "MY FRIEND CODE", 166, 654, 0, Alpha(kInkSoft, alpha));
        TextAt(gUI.font, 22, myID, 166, 686, 0, Alpha(kInk, alpha), 0, 186);
#ifndef MM_PS3
        Button(kIDCopyCode, R(354, 650, 414, 690), "Copy", kStyleBlue, true, alpha, 14);
#endif
    }
    Button(kIDChangePicture, R(160, 714, 410, 764), PictureIsOwnPicture(myID) ? "Change Picture" : "Add a Picture",
           kStyleGreen, true, alpha, 20);
    if (PictureIsOwnPicture(myID)) {
        Link(kIDRemovePicture, 215, 794, "Remove picture", Hex(0xb03a2e), alpha);
        Link(kIDUseOldCode, 355, 794, "Moved computers?", Hex(0x5a3a8e), alpha);
    } else {
        Link(kIDUseOldCode, 285, 794, "Moved from another computer?", Hex(0x5a3a8e), alpha);
    }
    if (!PictureIsOwnPicture(myID) && PicturesUploadError()[0])
        TextAt(gUI.font, 12, PicturesUploadError(), 285, 822, 1, Alpha(Hex(0xb03a2e), alpha), 0, 280);
    else
        Link(kIDMachineID, 285, 822, "This computer's ID", Hex(0x5a3a8e), alpha);
}

static void DrawTab(int id, Rect b, const char *label, Boolean active, float alpha)
{
    Boolean lit = Lit(id);

    AddTarget(id, b, true);
    if (Focused(id))
        FocusRing(R(b.x0, b.y0 + 2, b.x1, b.y1 - 2), 10, alpha);
    if (active)
        RoundRect(R(b.x0, b.y0, b.x1, b.y1 + 14), 12, Alpha(kParchTop, alpha), Alpha(kParchTop, alpha));
    else
        RoundRect(R(b.x0, b.y0 + 4, b.x1, b.y1 + 6), 12, Alpha(lit ? Hex(0x5d4482) : Hex(0x45325f), alpha),
                  Alpha(Hex(0x33244a), alpha));
    TextAt(gUI.font, 18, label, (b.x0 + b.x1) / 2, b.y1 - 14, 1, Alpha(active ? kInk : (lit ? kWhite : kLilac), alpha),
           active ? 0 : 0.4f, b.x1 - b.x0 - 16);
}

static void DrawPersonCard(int slot, const Person *q, int index, Rect b, float alpha)
{
    Boolean litCard = Lit(kIDCardButton | index) || Lit(kIDCardRemove | index);
    float lift = litCard ? 3 : 0;
    Rect photo;
    char status[64];
    Color statusColor = kOffline;
    int online = 0;

    (void)slot;
    b = Offset(b, 0, -lift);
    if (Focused(kIDCardButton | index) || Focused(kIDCardRemove | index))
        FocusRing(b, 12, alpha);
    Shadow(b, litCard ? 12 : 8, alpha * (litCard ? 0.45f : 0.3f));
    Card(b, 12, 1.5f, Alpha(litCard ? Hex(0xe0b85a) : Hex(0xdccba2), alpha), Alpha(kWhite, alpha),
         Alpha(Hex(0xfbf3e3), alpha));
    if (q->inThisGame) {        // a ribbon across the corner
        Rect ribbon = R(b.x0 + 6, b.y0 + 6, b.x0 + 80, b.y0 + 24);
        RoundRect(ribbon, 6, Alpha(Hex(0x7d5bc2), alpha), Alpha(Hex(0x553a92), alpha));
        TextAt(gUI.font, 11, "PLAYING NOW", (ribbon.x0 + ribbon.x1) / 2, ribbon.y1 - 5, 1, Alpha(kWhite, alpha), 0, 70);
    }
    photo = R((b.x0 + b.x1) / 2 - 50, b.y0 + 22, (b.x0 + b.x1) / 2 + 50, b.y0 + 122);
    if (q->hosting) {
        online = 2;
        statusColor = kHosting;
        snprintf(status, sizeof(status), "Hosting a game!");
    } else if (q->online) {
        online = 1;
        statusColor = kOnline;
        snprintf(status, sizeof(status), q->inThisGame ? "In this game" : "Online now");
    } else {
        TimeAgo(q->lastPlayed, status, sizeof(status));
    }
    Portrait(q->id, photo, alpha, online, q->level);
    TextAt(gUI.font, 18, q->name[0] ? q->name : q->id, (b.x0 + b.x1) / 2, b.y0 + 152, 1, Alpha(kInk, alpha), 0,
           b.x1 - b.x0 - 18);
    TextAt(gUI.font, 13, status, (b.x0 + b.x1) / 2, b.y0 + 172, 1, Alpha(Bright(statusColor, 0.85f), alpha), 0,
           b.x1 - b.x0 - 18);

        // the button: join, invite, add; or nothing to do
    {
        Rect button = R(b.x0 + 12, b.y1 - 50, b.x1 - 12, b.y1 - 12);
        if (gFS.tab == kTabFriends) {
            if (q->hosting && gFS.canJoin)
                Button(kIDCardButton | index, button, "Join", kStyleOrange, true, alpha, 18);
            else if (OnlineHostedCode() != NULL && q->online && !q->inThisGame)
                Button(kIDCardButton | index, button, "Invite", kStyleBlue, true, alpha, 18);
            else
                TextAt(gUI.font, 12, q->id, (b.x0 + b.x1) / 2, button.y1 - 12, 1, Alpha(kInkSoft, alpha * 0.8f), 0,
                       b.x1 - b.x0 - 18);
            CloseButton(kIDCardRemove | index, b.x1 - 4, b.y0 + 4, 12, alpha, true);
        } else if (q->friend) {
            Button(kIDCardButton | index, button, "Friends", kStyleGray, false, alpha, 17);
        } else {
            Button(kIDCardButton | index, button, "Add Friend", kStyleGreen, true, alpha, 17);
        }
    }
}

static void DrawAddCard(Rect b, float alpha)
{
    Boolean lit = Lit(kIDAddByCode);
    float cx = (b.x0 + b.x1) / 2, pulse = Pulse(2.5f);

    AddTarget(kIDAddByCode, b, true);
    if (Focused(kIDAddByCode))
        FocusRing(b, 12, alpha);
    RoundRect(b, 12, Alpha(lit ? Hex(0xfffaf0) : Hex(0xf3e7cb), alpha * (Focused(kIDAddByCode) ? 1 : 0.9f)),
              Alpha(Hex(0xeadbb8), alpha * (Focused(kIDAddByCode) ? 1 : 0.9f)));
    Dashes(Inset(b, 5), Alpha(Hex(0xb89a5a), alpha));
    Disc(cx, b.y0 + 72, 34 + (lit ? 3 : 0) + pulse * 2, Alpha(Hex(0x6cc644), alpha));
    Disc(cx, b.y0 + 72, 30 + (lit ? 3 : 0), Alpha(Hex(0x4fa82e), alpha));
    Fill(R(cx - 14, b.y0 + 69, cx + 14, b.y0 + 75), Alpha(kWhite, alpha));
    Fill(R(cx - 3, b.y0 + 58, cx + 3, b.y0 + 86), Alpha(kWhite, alpha));
    TextAt(gUI.font, 18, "Add a Friend", cx, b.y0 + 146, 1, Alpha(kInk, alpha), 0, b.x1 - b.x0 - 16);
    Paragraph(12, "With their friend code", cx, b.y0 + 168, b.x1 - b.x0 - 20, 15, Alpha(kInkSoft, alpha));
}

static void DrawFriendsPage(float alpha)
{
    Rect content = R(470, 240, 1156, 842), grid = R(488, 258, 1140, 770);
    char label[64];
    float cw = (grid.x1 - grid.x0 - (kGridCols - 1) * 14) / kGridCols;
    float ch = (grid.y1 - grid.y0 - (kGridRows - 1) * 16) / kGridRows;
    int first, i, slot, pages = NumGridPages(), online = 0;

    DrawFrame("Players & Friends", alpha);
    CloseButton(kIDClose, 1150, 108, 20, alpha, false);
    DrawProfileCard(alpha);

    snprintf(label, sizeof(label), "Friends (%d)", gFS.numFriends);
    DrawTab(kIDTabFriends, R(470, 192, 650, 240), label, gFS.tab == kTabFriends, alpha);
    DrawTab(kIDTabPlayed, R(658, 192, 860, 240), "Played With", gFS.tab == kTabPlayed, alpha);
        // who's on
    for (i = 0; i < gFS.numPeople; i++)
        online += gFS.people[i].online;
    if (gFS.tab == kTabFriends && OnlineIsReady()) {
        snprintf(label, sizeof(label), "%d online", online);
        Disc(1032, 218, 6 + Pulse(3), Alpha(online ? kOnline : kOffline, alpha));
        Text(16, label, 1044, 224, 0, Alpha(kLilac, alpha));
    } else if (OnlineIsConnecting()) {
        Text(15, "Connecting...", 1150, 224, 2, Alpha(kLilac, alpha * (0.5f + 0.5f * Pulse(4))));
    }

    Shadow(content, 12, alpha * 0.4f);
    RoundRect(content, 14, Alpha(kParchTop, alpha), Alpha(kParchBottom, alpha));

    if (gFS.numPeople == 0 && gFS.tab == kTabPlayed) {
        Text(26, gFS.numFriends > 0 ? "All caught up!" : "Nobody yet!", 813, 440, 1, Alpha(kInk, alpha));
        Paragraph(17, gFS.numFriends > 0
                      ? "Everyone you've played with is a friend now. Play online to meet more people."
                      : "Play online, and the people you meet show up here: add them as friends to see when they're on.",
                  813, 480, 520, 24, Alpha(kInkSoft, alpha));
    } else {
        gFS.gridPage = (int)Clamp((float)gFS.gridPage, 0, (float)(pages - 1));
        first = gFS.gridPage * CardsPerPage();
        for (slot = 0; slot < CardsPerPage(); slot++) {
            int index = first + slot, col = slot % kGridCols, row = slot / kGridCols;
            float appear = EaseOut((Since(gFS.pageShownAt) - slot * 0.035f) / 0.3f);
            Rect b = R(grid.x0 + col * (cw + 14), grid.y0 + row * (ch + 16), grid.x0 + col * (cw + 14) + cw,
                       grid.y0 + row * (ch + 16) + ch);
            b = Offset(b, 0, (1 - appear) * 18);
            if (index < gFS.numPeople)
                DrawPersonCard(slot, &gFS.people[index], index, b, alpha * appear);
            else if (index == gFS.numPeople && gFS.tab == kTabFriends)
                DrawAddCard(b, alpha * appear);
        }
        if (gFS.numPeople == 0)
            Paragraph(17, "No friends yet! Give friends your code, or add the players you meet online.",
                      950, 420, 360, 24, Alpha(kInkSoft, alpha));
    }
        // pages, and the lobby's word
    if (pages > 1) {
        snprintf(label, sizeof(label), "Page %d of %d", gFS.gridPage + 1, pages);
        Button(kIDPagePrev, R(686, 786, 736, 826), "<", kStyleGold, gFS.gridPage > 0, alpha, 22);
        Text(17, label, 813, 813, 1, Alpha(kInk, alpha));
        Button(kIDPageNext, R(890, 786, 940, 826), ">", kStyleGold, gFS.gridPage < pages - 1, alpha, 22);
    }
    if (OnlineFailed()) {
        const char *why = OnlineError()[0] ? OnlineError() : "Can't reach the lobby.";
        if (pages <= 1 && TextWidth(gUI.font, 14, why) > 640)     // (a long one on two lines)
            Paragraph(14, why, 813, 800, 640, 19, Alpha(Hex(0xb03a2e), alpha));
        else
            TextAt(gUI.font, 13, why, 1136, 820, 2, Alpha(Hex(0xb03a2e), alpha), 0, pages > 1 ? 220 : 640);
    }
    DrawFooter("Click a button  -  Esc closes",
#ifdef MM_PS3
               "Cross: choose    Circle: back    Triangle: tab    Square: picture    L1/R1: pages",
#else
               "A: choose    B: back    Y: tab    X: picture    LB/RB: pages",
#endif
               alpha);
}

static void DrawConfirmMachineID(float alpha, float t)
{
    Rect card = Offset(R(330, 236, 950, 736), 0, (1 - t) * 20);
    float a = alpha * t, y = card.y0;

    Shadow(card, 22, a * 0.7f);
    Card(card, 18, 3, Alpha(Hex(0xc99a3e), a), Alpha(kParchTop, a), Alpha(kParchBottom, a));
    TextAt(gUI.font, 26, "This computer's ID", 640, y + 50, 1, Alpha(kInk, a), 0, 560);
    TextAt(gUI.font, 30, OnlineMachineID(), 640, y + 98, 1, Alpha(Hex(0x4a2f6e), a), 0, 560);
    Paragraph(15, "The online lobby keeps an account for this computer under this ID: every profile "
                  "on it, and their friend codes, which only this computer can use online. Only the "
                  "lobby's owner sees the ID; other players never do.",
              640, y + 136, 540, 20, Alpha(kInkSoft, a));
    Paragraph(16, "Warning: with a new ID the lobby no longer knows this computer, and its account "
                  "there is erased. Your friend codes and saves on this computer stay.",
              640, y + 226, 540, 21, Alpha(Hex(0xb03a2e), a));
    Paragraph(15, "Moved computers? Use your old computer's ID here (it's under This computer's ID "
                  "there), and both share one account.",
              640, y + 314, 540, 20, Alpha(kInkSoft, a));
    Button(kIDConfirmYes, R(360, y + 372, 630, y + 422), "Get a New ID", kStyleRed, true, a, 19);
    Button(kIDUseOtherMachineID, R(650, y + 372, 920, y + 422), "Use My Old Computer's ID", kStyleBlue,
           true, a, 16);
    Button(kIDConfirmNo, R(505, y + 434, 775, y + 480), "Keep This ID", kStyleGray, true, a, 18);
}

static void DrawConfirm(float alpha)
{
    const Person *q;
    Rect card = R(400, 360, 880, 590);
    char text[160];
    float t = EaseOut(Since(gFS.confirmAt) / 0.2f);

    Fill(R(0, 0, 1280, 960), Alpha(Hex(0x000000), alpha * 0.45f * t));
    if (gFS.confirmIndex == kConfirmMachineID) {
        DrawConfirmMachineID(alpha, t);
        return;
    }
    q = &gFS.people[gFS.confirmIndex];
    card = Offset(card, 0, (1 - t) * 20);
    Shadow(card, 22, alpha * t * 0.7f);
    Card(card, 18, 3, Alpha(Hex(0xc99a3e), alpha * t), Alpha(kParchTop, alpha * t), Alpha(kParchBottom, alpha * t));
    Portrait(q->id, R(430, 400, 510, 480), alpha * t, 0, 0);
    snprintf(text, sizeof(text), "Remove %s?", q->name[0] ? q->name : q->id);
    TextAt(gUI.font, 26, text, 535, 430, 0, Alpha(kInk, alpha * t), 0, 320);
    Paragraph(15, "You can add them again any time with their friend code.", 690, 462, 330, 20,
              Alpha(kInkSoft, alpha * t));
    Button(kIDConfirmYes, R(440, 516, 630, 566), "Remove", kStyleRed, true, alpha * t, 19);
    Button(kIDConfirmNo, R(650, 516, 840, 566), "Keep", kStyleGray, true, alpha * t, 19);
}

static void DrawPickerPage(float alpha)
{
    Rect grid = R(124, 196, 1156, 772);
    float cw = (grid.x1 - grid.x0 - (kPhotoCols - 1) * 16) / kPhotoCols;
    float ch = (grid.y1 - grid.y0 - (kPhotoRows - 1) * 16) / kPhotoRows;
    int perPage = kPhotoCols * kPhotoRows, items, pages, slot, first, extra = 0;
    char label[64];

    DrawFrame("Choose a Picture", alpha);
    Button(kIDBack, R(124, 100, 234, 144), "Back", kStyleGray, true, alpha, 18);
    CloseButton(kIDClose, 1150, 108, 20, alpha, false);
    Text(15, gFS.sources, 640, 184, 1, Alpha(kLilac, alpha * 0.85f));

#ifndef MM_PS3
    extra = 1;          // the drop zone comes first
#endif
    items = gFS.numPhotos + extra;
    pages = items <= 0 ? 1 : (items + perPage - 1) / perPage;
    gFS.photoPage = (int)Clamp((float)gFS.photoPage, 0, (float)(pages - 1));
    first = gFS.photoPage * perPage;
    gFS.numWanted = 0;
    for (slot = 0; slot < perPage; slot++) {
        int item = first + slot, index = item - extra, col = slot % kPhotoCols, row = slot / kPhotoCols;
        float appear = EaseOut((Since(gFS.pageShownAt) - slot * 0.02f) / 0.28f);
        Rect b = R(grid.x0 + col * (cw + 16), grid.y0 + row * (ch + 16), grid.x0 + col * (cw + 16) + cw,
                   grid.y0 + row * (ch + 16) + ch);
        float a = alpha * appear;
        if (item >= items)
            break;
        b = Offset(b, 0, (1 - appear) * 14);
        if (index < 0) {
            Boolean lit = Lit(kIDDropZone);
            AddTarget(kIDDropZone, b, true);
            RoundRect(b, 14, Alpha(lit ? Hex(0x3e2b5c) : Hex(0x2f2047), a), Alpha(Hex(0x24183a), a));
            Dashes(Inset(b, 6), Alpha(kGoldDark, a));
                // a photo falling into a tray
            {
                float cx = (b.x0 + b.x1) / 2, bob = sinf((float)SDL_GetTicks() / 400.0f) * 5;
                RoundRect(R(cx - 22, b.y0 + 34 + bob, cx + 22, b.y0 + 72 + bob), 4, Alpha(kWhite, a), Alpha(Hex(0xdcd3c4), a));
                RoundRect(R(cx - 17, b.y0 + 39 + bob, cx + 17, b.y0 + 62 + bob), 2, Alpha(Hex(0x7fb6e8), a), Alpha(Hex(0x4f8f3a), a));
                Fill(R(cx - 34, b.y0 + 86, cx + 34, b.y0 + 90), Alpha(kGold, a));
                Fill(R(cx - 34, b.y0 + 78, cx - 30, b.y0 + 90), Alpha(kGold, a));
                Fill(R(cx + 30, b.y0 + 78, cx + 34, b.y0 + 90), Alpha(kGold, a));
            }
            Paragraph(15, "Drag a photo onto this window", (b.x0 + b.x1) / 2, b.y0 + 120, cw - 24, 18, Alpha(kGold, a));
            continue;
        }
        {
            Thumb *t = &gFS.thumbs[index];
            int id = kIDPhoto | (slot & 0xff);
            Boolean lit = Lit(id);
            Rect pic = lit ? Inset(b, -4) : b;
            AddTarget(id, b, true);
            if (gFS.numWanted < (int)SDL_arraysize(gFS.wanted))
                gFS.wanted[gFS.numWanted++] = index;
            if (Focused(id))
                FocusRing(Inset(pic, -3), 15, a);
            else if (lit)
                Glow(pic, 12, Alpha(kGold, a * 0.8f));
            Shadow(pic, 8, a * 0.5f);
            if (t->texture != 0) {
                RoundRect(Inset(pic, -3), 15, Alpha(kWhite, a), Alpha(Hex(0xe8e1d4), a));
                Image(t->texture, pic, a);
            } else if (t->state == 4) {
                RoundRect(pic, 12, Alpha(Hex(0x3a2d4c), a), Alpha(Hex(0x2a1f38), a));
                Paragraph(13, "Can't open this one", (pic.x0 + pic.x1) / 2, (pic.y0 + pic.y1) / 2, cw - 30, 16,
                          Alpha(kLilac, a));
            } else {
                    // waiting: a sheen across a blank
                float sweep = fmodf((float)SDL_GetTicks() / 900.0f + col * 0.15f, 1.6f) - 0.3f;
                RoundRect(pic, 12, Alpha(Hex(0x433259), a), Alpha(Hex(0x342646), a));
                RoundRect(R(pic.x0 + (pic.x1 - pic.x0) * Clamp(sweep - 0.2f, 0, 1), pic.y0 + 4,
                            pic.x0 + (pic.x1 - pic.x0) * Clamp(sweep, 0, 1), pic.y1 - 4), 10,
                          Alpha(kWhite, a * 0.06f), Alpha(kWhite, a * 0.06f));
            }
        }
    }
    if (gFS.numPhotos == 0 && gFS.scanned) {
#ifdef MM_PS3
        Paragraph(20, "No photos found. Put some on a USB flash drive (any folder; JPEG or PNG), plug it in, and "
                  "choose Look Again.", 640, 420, 760, 30, Alpha(kParchTop, alpha));
#else
        Paragraph(18, "No photos in Pictures, Desktop or Downloads. Drag one onto this window from anywhere.",
                  760, 330, 640, 26, Alpha(kParchTop, alpha));
#endif
    }
    if (pages > 1) {
        snprintf(label, sizeof(label), "Page %d of %d", gFS.photoPage + 1, pages);
        Button(kIDPagePrev, R(512, 786, 562, 826), "<", kStyleGold, gFS.photoPage > 0, alpha, 22);
        Text(17, label, 640, 813, 1, Alpha(kParchTop, alpha));
        Button(kIDPageNext, R(718, 786, 768, 826), ">", kStyleGold, gFS.photoPage < pages - 1, alpha, 22);
    }
    Button(kIDLookAgain, R(1000, 786, 1156, 826), "Look Again", kStyleBlue, true, alpha, 16);
    if (gFS.problem[0])
        TextAt(gUI.font, 15, gFS.problem, 124, 812, 0, Alpha(Hex(0xff8a7a), alpha), 0, 400);
    DrawFooter("Click a photo to crop it  -  Esc goes back",
#ifdef MM_PS3
               "Cross: choose    Circle: back    L1/R1: pages",
#else
               "A: choose    B: back    LB/RB: pages",
#endif
               alpha);
}

/// Where the photo sits in the crop area, and how big.
static void CropView(float *ox, float *oy, float *k)
{
    const Rect area = { 124, 190, 744, 810 };
    float w = (float)gFS.image.w, h = (float)gFS.image.h;

    *k = SDL_min((area.x1 - area.x0) / w, (area.y1 - area.y0) / h);
    *ox = (area.x0 + area.x1) / 2 - w * *k / 2;
    *oy = (area.y0 + area.y1) / 2 - h * *k / 2;
}

static float MinSide(void)
{
    return SDL_max(40.0f, SDL_min(gFS.image.w, gFS.image.h) * 0.08f);
}

static float MaxSide(void)
{
    return (float)SDL_min(gFS.image.w, gFS.image.h);
}

static void ClampCrop(void)
{
    gFS.cropS = Clamp(gFS.cropS, MinSide(), MaxSide());
    gFS.cropL = Clamp(gFS.cropL, 0, gFS.image.w - gFS.cropS);
    gFS.cropT = Clamp(gFS.cropT, 0, gFS.image.h - gFS.cropS);
    gFS.previewDirty = true;
}

static void DrawCropPage(float alpha)
{
    const Rect area = { 124, 190, 744, 810 };
    Rect box, card, slider = R(816, 548, 1100, 556);
    float ox, oy, k, t, knobX;
    LifetimeStats *s = ActiveStats();
    char name[256];

    DrawFrame("Crop Your Picture", alpha);
    CloseButton(kIDClose, 1150, 108, 20, alpha, false);
    if (gFS.previewDirty && gFS.image.rgba != NULL) {
        PictureCrop(&gFS.image, gFS.cropL, gFS.cropT, gFS.cropS, gFS.preview, kPictureSize);
        PictureRoundCorners(gFS.preview, kPictureSize, 12);
        if (gFS.previewTexture == 0)
            gFS.previewTexture = PictureMakeTexture(gFS.preview, kPictureSize, kPictureSize);
        else {
            glBindTexture(GL_TEXTURE_2D, gFS.previewTexture);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, kPictureSize, kPictureSize, GL_RGBA, GL_UNSIGNED_BYTE, gFS.preview);
        }
        gFS.previewDirty = false;
    }
        // the photo, darkened outside the square
    RoundRect(Inset(area, -6), 14, Alpha(Hex(0x0c0614), alpha), Alpha(Hex(0x0c0614), alpha));
    CropView(&ox, &oy, &k);
    if (gFS.imageTexture != 0)
        Image(gFS.imageTexture, R(ox, oy, ox + gFS.image.w * k, oy + gFS.image.h * k), alpha);
    box = R(ox + gFS.cropL * k, oy + gFS.cropT * k, ox + (gFS.cropL + gFS.cropS) * k, oy + (gFS.cropT + gFS.cropS) * k);
    {
        Color dim = { 0, 0, 0, alpha * 0.6f };
        Rect pic = R(ox, oy, ox + gFS.image.w * k, oy + gFS.image.h * k);
        Fill(R(pic.x0, pic.y0, pic.x1, box.y0), dim);
        Fill(R(pic.x0, box.y1, pic.x1, pic.y1), dim);
        Fill(R(pic.x0, box.y0, box.x0, box.y1), dim);
        Fill(R(box.x1, box.y0, pic.x1, box.y1), dim);
    }
    AddTarget(kIDCropArea, area, true);
        // the square: a border, thirds, and corner handles
    {
        Color line = Alpha(kWhite, alpha * 0.9f), thin = Alpha(kWhite, alpha * 0.3f);
        float w3 = (box.x1 - box.x0) / 3, hl = 18, ht = 4;
        Fill(R(box.x0, box.y0, box.x1, box.y0 + 2), line);
        Fill(R(box.x0, box.y1 - 2, box.x1, box.y1), line);
        Fill(R(box.x0, box.y0, box.x0 + 2, box.y1), line);
        Fill(R(box.x1 - 2, box.y0, box.x1, box.y1), line);
        float lw = 1.0f / gScale + 0.5f;        // at least a pixel wide at any window size
        Fill(R(box.x0 + w3, box.y0, box.x0 + w3 + lw, box.y1), thin);
        Fill(R(box.x0 + 2 * w3, box.y0, box.x0 + 2 * w3 + lw, box.y1), thin);
        Fill(R(box.x0, box.y0 + w3, box.x1, box.y0 + w3 + lw), thin);
        Fill(R(box.x0, box.y0 + 2 * w3, box.x1, box.y0 + 2 * w3 + lw), thin);
        Fill(R(box.x0 - 2, box.y0 - 2, box.x0 + hl, box.y0 + ht), Alpha(kGold, alpha));
        Fill(R(box.x0 - 2, box.y0 - 2, box.x0 + ht, box.y0 + hl), Alpha(kGold, alpha));
        Fill(R(box.x1 - hl, box.y0 - 2, box.x1 + 2, box.y0 + ht), Alpha(kGold, alpha));
        Fill(R(box.x1 - ht, box.y0 - 2, box.x1 + 2, box.y0 + hl), Alpha(kGold, alpha));
        Fill(R(box.x0 - 2, box.y1 - ht, box.x0 + hl, box.y1 + 2), Alpha(kGold, alpha));
        Fill(R(box.x0 - 2, box.y1 - hl, box.x0 + ht, box.y1 + 2), Alpha(kGold, alpha));
        Fill(R(box.x1 - hl, box.y1 - ht, box.x1 + 2, box.y1 + 2), Alpha(kGold, alpha));
        Fill(R(box.x1 - ht, box.y1 - hl, box.x1 + 2, box.y1 + 2), Alpha(kGold, alpha));
    }

        // as friends will see it
    Text(16, "AS YOUR FRIENDS SEE IT", 958, 214, 1, Alpha(kLilac, alpha));
    card = R(876, 230, 1040, 460);
    Shadow(card, 10, alpha * 0.45f);
    Card(card, 12, 1.5f, Alpha(Hex(0xdccba2), alpha), Alpha(kWhite, alpha), Alpha(Hex(0xfbf3e3), alpha));
    {
        Rect photo = R(908, 252, 1008, 352);
        Shadow(photo, 6, alpha * 0.35f);
        RoundRect(Inset(photo, -5), 17, Alpha(kWhite, alpha), Alpha(Hex(0xece6da), alpha));
        if (gFS.previewTexture != 0)
            Image(gFS.previewTexture, photo, alpha);
        Disc(photo.x1 - 4, photo.y1 - 4, 10, Alpha(kWhite, alpha));
        Disc(photo.x1 - 4, photo.y1 - 4, 7, Alpha(kOnline, alpha));
        LevelStar(photo.x0 + 4, photo.y0 + 4, 36, PlayerLevel(s), alpha);
    }
    SWCopyPascalStringToCString((ConstStringPtr)gCurrentPlayerName, name);
    TextAt(gUI.font, 18, name[0] ? name : "Player", 958, 384, 1, Alpha(kInk, alpha), 0, 150);
    TextAt(gUI.font, 13, "Online now", 958, 404, 1, Alpha(Bright(kOnline, 0.85f), alpha), 0, 0);
    if (gFS.previewTexture != 0) {      // and small, as on a game's list
        Rect mini = R(1060, 400, 1110, 450);
        RoundRect(Inset(mini, -3), 10, Alpha(kWhite, alpha), Alpha(kWhite, alpha));
        Image(gFS.previewTexture, mini, alpha);
    }

        // zoom
    Text(16, "ZOOM", 958, 520, 1, Alpha(kLilac, alpha));
    Button(kIDZoomOut, R(776, 534, 808, 570), "-", kStyleGold, true, alpha, 22);
    Button(kIDZoomIn, R(1108, 534, 1140, 570), "+", kStyleGold, true, alpha, 22);
    t = MaxSide() > MinSide() ? (MaxSide() - gFS.cropS) / (MaxSide() - MinSide()) : 0;
    RoundRect(slider, 4, Alpha(Hex(0x120a1c), alpha), Alpha(Hex(0x2b1d3d), alpha));
    RoundRect(R(slider.x0, slider.y0, slider.x0 + (slider.x1 - slider.x0) * t, slider.y1), 4, Alpha(kGold, alpha),
              Alpha(kGoldDark, alpha));
    knobX = slider.x0 + (slider.x1 - slider.x0) * t;
    AddTarget(kIDSlider, R(slider.x0 - 10, slider.y0 - 16, slider.x1 + 10, slider.y1 + 16), true);
    Shadow(R(knobX - 12, 540, knobX + 12, 564), 4, alpha * 0.5f);
    Disc(knobX, 552, 13, Alpha(Hex(0xfff5d6), alpha));
    Disc(knobX, 552, 9, Alpha(Lit(kIDSlider) || gFS.sliding ? kGold : Hex(0xe5c573), alpha));

    Button(kIDRotate, R(816, 600, 1100, 650), "Rotate", kStyleBlue, true, alpha, 19);
    Button(kIDSave, R(816, 700, 1100, 764), "Save Picture", kStyleGreen, true, alpha, 24);
    Button(kIDBack, R(816, 776, 1100, 816), "Choose Another", kStyleGray, true, alpha, 16);
    DrawFooter("Drag the square to move it  -  Scroll to zoom  -  Esc goes back",
#ifdef MM_PS3
               "D-pad: move    L1/R1: zoom    Triangle: rotate    Cross: save    Circle: back",
#else
               "D-pad: move    LB/RB: zoom    Y: rotate    A: save    B: back",
#endif
               alpha);
}


static void FriendsPostDraw(SpriteWorldPtr w)
{
    float alpha = EaseOut(Since(gFS.openedAt) / 0.25f), toastT;

    if (gFS.savedPostDraw != NULL)
        gFS.savedPostDraw(w);
    if (w != gSpriteWorldP || !gFS.active)
        return;
    BeginDesign(w);
    gUI.numTargets = 0;
    Fill(R(-200, -200, 1480, 1160), Alpha(Hex(0x05020a), 0.72f * alpha));
    glPushMatrix();         // the window grows into place
    glTranslatef(640, 480, 0);
    glScalef(0.96f + 0.04f * alpha, 0.96f + 0.04f * alpha, 1);
    glTranslatef(-640, -480, 0);
    switch (gFS.page) {
        case kPagePicker:   DrawPickerPage(alpha); break;
        case kPageCrop:     DrawCropPage(alpha); break;
        default:
            DrawFriendsPage(alpha);
            if (gFS.confirmIndex == kConfirmMachineID || (gFS.confirmIndex >= 0 && gFS.confirmIndex < gFS.numPeople)) {
                gUI.numTargets = 0;     // (only the question's buttons)
                DrawConfirm(alpha);
            }
            break;
    }
    glPopMatrix();
        // the latest news, dropping in from the top
    toastT = Since(gFS.toastAt);
    if (gFS.toast[0] && toastT < 3.2f) {
        float drop = EaseOut(toastT / 0.3f) * (toastT > 2.8f ? 1 - (toastT - 2.8f) / 0.4f : 1);
        float tw = TextWidth(gUI.font, 19, gFS.toast) + 70;
        Rect pill = R(640 - tw / 2, -50 + drop * 76, 640 + tw / 2, -50 + drop * 76 + 46);
        Shadow(pill, 10, 0.5f * drop);
        Card(pill, 23, 2, Alpha(kGold, drop), Alpha(Hex(0x3a2557), drop), Alpha(Hex(0x1e1230), drop));
        Disc(pill.x0 + 24, (pill.y0 + pill.y1) / 2, 7, Alpha(kOnline, drop));
        TextAt(gUI.font, 19, gFS.toast, pill.x0 + 40, pill.y1 - 16, 0, Alpha(kWhite, drop), 0.5f, 0);
    }
    EndDesign();
    DrawCursorOnTop();
}

// ---------------------------------------------------------------------------
// Photos: finding them, and their thumbnails

static int ComparePhotos(const void *a, const void *b)
{
    const PhotoFile *x = (const PhotoFile *)a, *y = (const PhotoFile *)b;
    return x->mtime < y->mtime ? 1 : x->mtime > y->mtime ? -1 : strcmp(x->path, y->path);
}

static void ScanFolder(const char *folder, int depth, int *visited)
{
    DIR *dir = opendir(folder);
    struct dirent *entry;
    char path[600];
    struct stat info;

    if (dir == NULL)
        return;
    while ((entry = readdir(dir)) != NULL && gFS.numPhotos < kMaxPhotos && ++*visited < 6000) {
        const char *name = entry->d_name;
        size_t n = strlen(name);
        if (name[0] == '.' || (n > 13 && strcmp(name + n - 13, ".photoslibrary") == 0) ||
            (n > 4 && strcmp(name + n - 4, ".app") == 0) || strcmp(name, "node_modules") == 0)
            continue;
        snprintf(path, sizeof(path), "%s/%s", folder, name);
        if (stat(path, &info) != 0)
            continue;
        if (S_ISDIR(info.st_mode)) {
            if (depth > 0)
                ScanFolder(path, depth - 1, visited);
        } else if (PictureIsImageFile(name) && info.st_size > 0 && info.st_size < 64 * 1024 * 1024) {
            PhotoFile *p = &gFS.photos[gFS.numPhotos++];
            snprintf(p->path, sizeof(p->path), "%s", path);
            p->mtime = (Uint32)info.st_mtime;
        }
    }
    closedir(dir);
}

static void StopThumbThread(void);

static void FreePhotos(void)
{
    int i;

    StopThumbThread();
    if (gFS.thumbs != NULL)
        for (i = 0; i < gFS.numPhotos; i++) {
            if (gFS.thumbs[i].texture != 0)
                glDeleteTextures(1, &gFS.thumbs[i].texture);
            free(gFS.thumbs[i].pixels);
        }
    free(gFS.thumbs);
    free(gFS.photos);
    gFS.thumbs = NULL;
    gFS.photos = NULL;
    gFS.numPhotos = 0;
    gFS.scanned = false;
}

static void StartThumbThread(void);

static void ScanPhotos(void)
{
    int visited = 0;

    FreePhotos();
    gFS.photos = (PhotoFile *)calloc(kMaxPhotos, sizeof(PhotoFile));
    gFS.thumbs = (Thumb *)calloc(kMaxPhotos, sizeof(Thumb));
    if (gFS.photos == NULL || gFS.thumbs == NULL)
        return;
#ifdef MM_PS3
    {
        char folder[32];
        int i, drives = 0;
        for (i = 0; i < 8; i++) {
            int before = gFS.numPhotos;
            snprintf(folder, sizeof(folder), "/dev_usb%03d", i);
            ScanFolder(folder, 4, &visited);
            DIR *dir = opendir(folder);
            if (dir != NULL) {
                closedir(dir);
                drives++;
            }
            (void)before;
        }
        ScanFolder("/dev_hdd0/photo", 4, &visited);
        snprintf(gFS.sources, sizeof(gFS.sources), "%d photo%s from %s and the PS3's photos", gFS.numPhotos,
                 gFS.numPhotos == 1 ? "" : "s", drives ? "your USB drive" : "USB drives (none plugged in)");
    }
#else
    {
        const char *home = GetHomeDirectory();
        static const char *folders[] = { "Pictures", "Desktop", "Downloads" };
        char folder[600];
        size_t i;
        for (i = 0; home != NULL && i < SDL_arraysize(folders); i++) {
            snprintf(folder, sizeof(folder), "%s/%s", home, folders[i]);
            ScanFolder(folder, 3, &visited);
        }
        snprintf(gFS.sources, sizeof(gFS.sources), "%d photo%s from Pictures, Desktop and Downloads, newest first",
                 gFS.numPhotos, gFS.numPhotos == 1 ? "" : "s");
    }
#endif
    qsort(gFS.photos, (size_t)gFS.numPhotos, sizeof(PhotoFile), ComparePhotos);
    gFS.scanned = true;
    StartThumbThread();
}

static Uint8 *MakeThumb(const char *path)
{
    PictureImage img;
    char why[200];
    Uint8 *out;
    float side;

    if (!PictureLoadFile(path, &img, why, sizeof(why)))
        return NULL;
    out = (Uint8 *)malloc(kThumbSize * kThumbSize * 4);
    if (out != NULL) {
        side = (float)SDL_min(img.w, img.h);
        PictureCrop(&img, (img.w - side) / 2, (img.h - side) / 2, side, out, kThumbSize);
        PictureRoundCorners(out, kThumbSize, 14);
    }
    PictureFree(&img);
    return out;
}

/// The next photo on the page that needs a thumbnail (-1 none).
static int NextWanted(void)
{
    int i;

    for (i = 0; i < gFS.numWanted; i++) {
        int index = gFS.wanted[i];
        if (index >= 0 && index < gFS.numPhotos && gFS.thumbs[index].state <= 1)
            return index;
    }
    return -1;
}

#ifdef kThumbThread
static int ThumbWorker(void *unused)
{
    (void)unused;
    while (!gFS.thumbStop) {
        int index;
        Uint8 *pixels;
        SDL_LockMutex(gFS.thumbLock);
        index = NextWanted();
        if (index >= 0)
            gFS.thumbs[index].state = 2;
        SDL_UnlockMutex(gFS.thumbLock);
        if (index < 0) {
            SDL_Delay(15);
            continue;
        }
        pixels = MakeThumb(gFS.photos[index].path);
        SDL_LockMutex(gFS.thumbLock);
        gFS.thumbs[index].pixels = pixels;
        gFS.thumbs[index].state = pixels != NULL ? 3 : 4;
        SDL_UnlockMutex(gFS.thumbLock);
    }
    return 0;
}
#endif

static void StartThumbThread(void)
{
#ifdef kThumbThread
    if (gFS.thumbLock == NULL)
        gFS.thumbLock = SDL_CreateMutex();
    gFS.thumbStop = 0;
    if (gFS.thumbThread == NULL && gFS.thumbLock != NULL)
        gFS.thumbThread = SDL_CreateThread(ThumbWorker, "thumbnails", NULL);
#endif
}

static void StopThumbThread(void)
{
#ifdef kThumbThread
    if (gFS.thumbThread != NULL) {
        gFS.thumbStop = 1;
        SDL_WaitThread(gFS.thumbThread, NULL);
        gFS.thumbThread = NULL;
    }
#endif
}

/// Once a frame: finished thumbnails become textures (and on the PS3, one is made).
static void PumpThumbs(void)
{
    int i;

    if (gFS.thumbs == NULL)
        return;
#ifdef kThumbThread
    if (gFS.thumbThread == NULL) {      // (no threads: as the PS3 does)
#endif
        i = NextWanted();
        if (i >= 0) {
            gFS.thumbs[i].pixels = MakeThumb(gFS.photos[i].path);
            gFS.thumbs[i].state = gFS.thumbs[i].pixels != NULL ? 3 : 4;
        }
#ifdef kThumbThread
    }
    if (gFS.thumbLock != NULL)
        SDL_LockMutex(gFS.thumbLock);
#endif
    for (i = 0; i < gFS.numWanted; i++) {
        Thumb *t = &gFS.thumbs[gFS.wanted[i]];
        if (t->state == 3 && t->texture == 0 && t->pixels != NULL) {
            t->texture = PictureMakeTexture(t->pixels, kThumbSize, kThumbSize);
            free(t->pixels);
            t->pixels = NULL;
        }
    }
#ifdef kThumbThread
    if (gFS.thumbLock != NULL)
        SDL_UnlockMutex(gFS.thumbLock);
#endif
}

// ---------------------------------------------------------------------------
// Going from page to page

static void ShowPage(int page)
{
    gFS.page = page;
    gFS.pageShownAt = SDL_GetTicks();
    gUI.focus = 0;
    gFS.dragging = gFS.sliding = false;
}

static void FreeImage(void)
{
    PictureFree(&gFS.image);
    if (gFS.imageTexture != 0)
        glDeleteTextures(1, &gFS.imageTexture);
    gFS.imageTexture = 0;
}

static void UploadImage(void)
{
    if (gFS.imageTexture != 0)
        glDeleteTextures(1, &gFS.imageTexture);
    gFS.imageTexture = PictureMakeTexture(gFS.image.rgba, gFS.image.w, gFS.image.h);
}

/// A photo to crop (from the grid, or dropped on the window).
static void OpenPhoto(const char *path)
{
    char why[200];

    FreeImage();
    if (!PictureLoadFile(path, &gFS.image, why, sizeof(why))) {
        snprintf(gFS.problem, sizeof(gFS.problem), "%s", why);
        Toast(why);
        return;
    }
    gFS.problem[0] = 0;
    UploadImage();
    gFS.cropS = MaxSide() * 0.8f;
    gFS.cropL = (gFS.image.w - gFS.cropS) / 2;
    gFS.cropT = (gFS.image.h - gFS.cropS) / 3;      // (faces are usually above the middle)
    ClampCrop();
    ShowPage(kPageCrop);
}

static void Zoom(float factor)
{
    float cx = gFS.cropL + gFS.cropS / 2, cy = gFS.cropT + gFS.cropS / 2;

    gFS.cropS *= factor;
    gFS.cropS = Clamp(gFS.cropS, MinSide(), MaxSide());
    gFS.cropL = cx - gFS.cropS / 2;
    gFS.cropT = cy - gFS.cropS / 2;
    ClampCrop();
}

static Boolean FriendsEventCallback(SDL_Event *event);

/// Asks for text with the game's own dialog (its keyboard for controllers), with this screen
/// out of the way meanwhile.
static Boolean AskText(const char *prompt, char *text, int maxLen)
{
    Boolean ok;

    SWSetPostDrawCallBack(gSpriteWorldP, gFS.savedPostDraw);
    SetMMEventCallback(gFS.savedCallback);
    ControllerUseRawMenuInput(false);
    ok = DoTextEntryDialog(prompt, text, maxLen);
    ControllerUseRawMenuInput(true);
    SetMMEventCallback(FriendsEventCallback);
    SWSetPostDrawCallBack(gSpriteWorldP, FriendsPostDraw);
    return ok && text[0] != 0;
}

static void Activate(int id)
{
    const char *myID = OnlineMyID();
    char text[96], norm[16];

    if (id == 0)
        return;
    MMPlaySound(0x0b, 8, 1);
    if (gFS.confirmIndex >= 0) {
        if (id == kIDUseOtherMachineID) {
            text[0] = 0;
            gFS.confirmIndex = -1;
            gUI.focus = 0;
            if (AskText("Your old computer's ID (like 7K2Q-X90B-MM4Z):", text, 20)) {
                char was[16];
                snprintf(was, sizeof(was), "%s", OnlineMachineID());
                if (!OnlineUseMachineID(text))
                    Toast("That isn't a computer ID: it's 12 letters and digits");
                else if (strcmp(was, OnlineMachineID()) == 0)
                    Toast("That's already this computer's ID");
                else {
                    Toast("Done! This computer now shares your old computer's account");
                    OnlineDisconnect();
                    OnlineBrowse(true);
                }
            }
            return;
        }
        if (id == kIDConfirmYes && gFS.confirmIndex == kConfirmMachineID) {
            snprintf(text, sizeof(text), "This computer's new ID is %s", OnlineNewMachineID());
            OnlineDisconnect();             // (the lobby hears the new ID)
            OnlineBrowse(true);
            Toast(text);
        } else if (id == kIDConfirmYes) {
            snprintf(text, sizeof(text), "%s is no longer a friend", gFS.people[gFS.confirmIndex].name);
            OnlineRemoveFriend(gFS.people[gFS.confirmIndex].id);
            Toast(text);
        }
        gFS.confirmIndex = -1;
        gUI.focus = 0;
        return;
    }
    switch (KIND(id)) {
        case kIDCardButton: {
            Person *q = &gFS.people[INDEX(id) + 0];
            if (INDEX(id) >= gFS.numPeople)
                return;
            if (gFS.tab == kTabPlayed) {
                OnlineAddFriend(q->id, q->name);
                OnlineBrowse(true);
                snprintf(text, sizeof(text), "%s is now your friend!", q->name);
                Toast(text);
            } else if (q->hosting && gFS.canJoin) {
                snprintf(gFS.joinCode, sizeof(gFS.joinCode), "%s", q->code);
                gFS.wantJoin = true;
                gFS.active = false;
            } else if (OnlineHostedCode() != NULL) {
                OnlineInvitePlayer(q->id, NULL);
                snprintf(text, sizeof(text), "Invitation sent to %s", q->name);
                Toast(text);
            }
            return;
        }
        case kIDCardRemove:
            if (INDEX(id) < gFS.numPeople) {
                gFS.confirmIndex = INDEX(id);
                gFS.confirmAt = SDL_GetTicks();
                gUI.focus = kIDConfirmNo;
            }
            return;
        case kIDPhoto: {
            int index = gFS.photoPage * kPhotoCols * kPhotoRows + INDEX(id);
#ifndef MM_PS3
            index -= 1;         // (the drop zone)
#endif
            if (index >= 0 && index < gFS.numPhotos)
                OpenPhoto(gFS.photos[index].path);
            return;
        }
        default:
            break;
    }
    switch (id) {
        case kIDClose:
            gFS.active = false;
            break;
        case kIDTabFriends:
        case kIDTabPlayed:
            gFS.tab = id == kIDTabFriends ? kTabFriends : kTabPlayed;
            gFS.gridPage = 0;
            gFS.pageShownAt = SDL_GetTicks();
            break;
        case kIDChangePicture:
            gFS.problem[0] = 0;
            if (!gFS.scanned)
                ScanPhotos();
            else
                StartThumbThread();
            gFS.photoPage = 0;
            ShowPage(kPagePicker);
            break;
        case kIDRemovePicture:
            PictureRemoveOwn(myID);
            Toast("Your picture is gone: you're your character again");
            break;
        case kIDUseOldCode: {
            char profile[256];
            text[0] = 0;
            SWCopyPascalStringToCString((ConstStringPtr)gCurrentPlayerName, profile);
            if (AskText("Your friend code from the other computer (like ABCD-EFGH-JKLM):", text, 20)) {
                if (!OnlineNormalizeID(text, norm))
                    Toast("That isn't a friend code: it's 12 letters and digits");
                else if (strcmp(norm, myID) == 0)
                    Toast("That's already your code on this computer");
                else if (OnlineSetProfileID(profile, norm)) {
                    Toast("Done! Online, also use your old computer's ID (This computer's ID)");
                    OnlineDisconnect();         // (the lobby hears the new code)
                    OnlineBrowse(true);
                }
            }
            break;
        }
        case kIDMachineID:
            gFS.confirmIndex = kConfirmMachineID;
            gFS.confirmAt = SDL_GetTicks();
            gUI.focus = kIDConfirmNo;
            break;
        case kIDCopyCode:
            SDL_SetClipboardText(myID);
            Toast("Your code is copied: paste it to a friend");
            break;
        case kIDPagePrev:
        case kIDPageNext:
            if (gFS.page == kPagePicker)
                gFS.photoPage += id == kIDPageNext ? 1 : -1;
            else
                gFS.gridPage += id == kIDPageNext ? 1 : -1;
            gFS.pageShownAt = SDL_GetTicks();
            break;
        case kIDAddByCode:
            text[0] = 0;
            if (AskText("Your friend's code (like ABCD-EFGH-JKLM):", text, 20)) {
                if (!OnlineNormalizeID(text, norm))
                    Toast("That isn't a friend code: it looks like ABCD-EFGH-JKLM");
                else if (strcmp(norm, myID) == 0)
                    Toast("That's your own code!");
                else if (OnlineIsFriend(norm))
                    Toast("You're already friends");
                else {
                    OnlineAddFriend(norm, norm);
                    OnlineBrowse(true);
                    Toast("Friend added! Their name shows once they're online");
                }
            }
            break;
        case kIDBack:
            if (gFS.page == kPageCrop) {
                FreeImage();
                ShowPage(kPagePicker);
            } else {
                StopThumbThread();
                ShowPage(kPageFriends);
            }
            break;
        case kIDLookAgain:
            ScanPhotos();
            gFS.photoPage = 0;
            gFS.pageShownAt = SDL_GetTicks();
            break;
        case kIDDropZone:
            Toast("Drag a photo from a folder and drop it on this window");
            break;
        case kIDRotate:
            if (PictureRotate(&gFS.image)) {
                UploadImage();
                ClampCrop();
            }
            break;
        case kIDZoomIn:
            Zoom(0.85f);
            break;
        case kIDZoomOut:
            Zoom(1.0f / 0.85f);
            break;
        case kIDSave:
            PictureCrop(&gFS.image, gFS.cropL, gFS.cropT, gFS.cropS, gFS.preview, kPictureSize);
            if (PictureSaveOwn(myID, gFS.preview)) {
                FreeImage();
                StopThumbThread();
                ShowPage(kPageFriends);
                Toast(OnlineLobbyHasPictures() ? "Looking good! Your friends will see it soon" :
                      "Looking good! Friends see it next time you're online");
            } else {
                Toast("The picture couldn't be saved");
            }
            break;
        default:
            break;
    }
}

/// The nearest target that way (dx, dy: -1, 0 or 1).
static int Neighbour(int dx, int dy)
{
    const Target *from = FindTarget(gUI.focus);
    float fx, fy, best = 1e9f;
    int i, found = 0;

    if (from == NULL) {
        for (i = 0; i < gUI.numTargets; i++)
            if (gUI.targets[i].enabled && gUI.targets[i].id != kIDCropArea && gUI.targets[i].id != kIDSlider)
                return gUI.targets[i].id;
        return 0;
    }
    fx = (from->r.x0 + from->r.x1) / 2;
    fy = (from->r.y0 + from->r.y1) / 2;
    for (i = 0; i < gUI.numTargets; i++) {
        const Target *t = &gUI.targets[i];
        float tx = (t->r.x0 + t->r.x1) / 2, ty = (t->r.y0 + t->r.y1) / 2, along, across, score;
        if (!t->enabled || t->id == from->id || t->id == kIDCropArea || t->id == kIDSlider)
            continue;
        along = (tx - fx) * dx + (ty - fy) * dy;
        across = dx != 0 ? fabsf(ty - fy) : fabsf(tx - fx);
        if (along <= 4)
            continue;
        score = along + across * 2.5f;
        if (score < best) {
            best = score;
            found = t->id;
        }
    }
    return found;
}

static void HandleInput(void)
{
    SWPoint mouse;
    Boolean down, clicked, released, moved;
    int presses = gFS.keyPresses | TakeControllerMenuPresses(), i, next;
    float wheel = gFS.wheel;

    gFS.keyPresses = 0;
    gFS.wheel = 0;
    down = DesignMouse(gSpriteWorldP, &mouse);
    moved = !gControllerHidesCursor && (mouse.h != gUI.mouse.h || mouse.v != gUI.mouse.v);
    clicked = down && !gUI.mouseWasDown && !gControllerHidesCursor;
    released = !down && gUI.mouseWasDown;
    if (moved || clicked)
        gUI.pointer = true;
    if (presses != 0 || gControllerHidesCursor)
        gUI.pointer = false;

    gUI.hover = 0;
    for (i = gUI.numTargets - 1; i >= 0; i--)
        if (gUI.targets[i].enabled && Inside(gUI.targets[i].r, mouse.h, mouse.v)) {
            gUI.hover = gUI.targets[i].id;
            break;
        }

        // a photo dropped on the window
    if (gFS.dropped[0]) {
        char path[1024];
        snprintf(path, sizeof(path), "%s", gFS.dropped);
        gFS.dropped[0] = 0;
        if (gFS.confirmIndex < 0)
            OpenPhoto(path);
    }

        // cropping: dragging the square or the zoom
    if (gFS.page == kPageCrop && gFS.image.rgba != NULL) {
        float ox, oy, k, ix, iy;
        CropView(&ox, &oy, &k);
        ix = (mouse.h - ox) / k;
        iy = (mouse.v - oy) / k;
        if (clicked && gUI.hover == kIDCropArea) {
            if (ix < gFS.cropL || ix > gFS.cropL + gFS.cropS || iy < gFS.cropT || iy > gFS.cropT + gFS.cropS) {
                gFS.cropL = ix - gFS.cropS / 2;     // (a click outside: the square comes there)
                gFS.cropT = iy - gFS.cropS / 2;
                ClampCrop();
            }
            gFS.dragging = true;
            gFS.dragDX = ix - gFS.cropL;
            gFS.dragDY = iy - gFS.cropT;
        } else if (clicked && gUI.hover == kIDSlider) {
            gFS.sliding = true;
        }
        if (gFS.dragging && down) {
            gFS.cropL = ix - gFS.dragDX;
            gFS.cropT = iy - gFS.dragDY;
            ClampCrop();
        }
        if (gFS.sliding && down) {
            float t = Clamp((mouse.h - 816.0f) / (1100.0f - 816.0f), 0, 1);
            float cx = gFS.cropL + gFS.cropS / 2, cy = gFS.cropT + gFS.cropS / 2;
            gFS.cropS = MaxSide() - t * (MaxSide() - MinSide());
            gFS.cropL = cx - gFS.cropS / 2;
            gFS.cropT = cy - gFS.cropS / 2;
            ClampCrop();
        }
        if (!down)
            gFS.dragging = gFS.sliding = false;
        if (wheel != 0)
            Zoom(wheel > 0 ? 0.9f : 1.0f / 0.9f);
            // keys and controllers move it, zoom it, turn it
        {
            const Uint8 *keys = SDL_GetKeyboardState(NULL);
            float step = gFS.cropS * 0.012f;
            float mx = (keys[SDL_SCANCODE_RIGHT] ? 1.0f : 0) - (keys[SDL_SCANCODE_LEFT] ? 1.0f : 0);
            float my = (keys[SDL_SCANCODE_DOWN] ? 1.0f : 0) - (keys[SDL_SCANCODE_UP] ? 1.0f : 0);
            if (presses & kPadRight) mx += 3;
            if (presses & kPadLeft) mx -= 3;
            if (presses & kPadDown) my += 3;
            if (presses & kPadUp) my -= 3;
            if (mx != 0 || my != 0) {
                gFS.cropL += mx * step;
                gFS.cropT += my * step;
                ClampCrop();
            }
            if (presses & kPadPageUp)
                Zoom(1.0f / 0.88f);
            if (presses & kPadPageDown)
                Zoom(0.88f);
            if (presses & kPadAlt2)
                Activate(kIDRotate);
            if (presses & kPadAccept && !gUI.pointer)
                Activate(kIDSave);
            else if (presses & kPadBack)
                Activate(kIDBack);
        }
    }

    if (clicked && gUI.hover != 0 && gUI.hover != kIDCropArea && gUI.hover != kIDSlider) {
        const Target *t = FindTarget(gUI.hover);
        if (t != NULL && t->enabled)
            gUI.focus = gUI.hover;
    }
    if (released && gUI.hover != 0 && gUI.hover == gUI.focus && gUI.pointer && gUI.hover != kIDCropArea &&
        gUI.hover != kIDSlider) {
        gUI.mouseWasDown = down;
        gUI.mouse = mouse;
        Activate(gUI.hover);
        return;
    }
    gUI.mouseWasDown = down;
    gUI.mouse = mouse;
    if (gFS.page == kPageCrop)
        return;

        // keys and controllers: move by direction, choose, go back
    if (presses & (kPadUp | kPadDown | kPadLeft | kPadRight)) {
        next = Neighbour(presses & kPadLeft ? -1 : presses & kPadRight ? 1 : 0,
                         presses & kPadUp ? -1 : presses & kPadDown ? 1 : 0);
        if (next != 0) {
            gUI.focus = next;
            MMPlaySound(0x0b, 8, 1);
        }
    }
    if (presses & kPadAccept) {
        const Target *t = FindTarget(gUI.focus);
        if (t == NULL)
            gUI.focus = Neighbour(1, 0);
        else if (t->enabled)
            Activate(gUI.focus);
    }
    if (presses & kPadBack) {
        if (gFS.confirmIndex >= 0)
            Activate(kIDConfirmNo);
        else if (gFS.page == kPagePicker)
            Activate(kIDBack);
        else
            Activate(kIDClose);
    }
    if (gFS.confirmIndex >= 0)
        return;
    if ((presses & kPadAlt2) && gFS.page == kPageFriends)
        Activate(gFS.tab == kTabFriends ? kIDTabPlayed : kIDTabFriends);
    if ((presses & kPadAlt) && gFS.page == kPageFriends)
        Activate(kIDChangePicture);
    if (presses & (kPadPageUp | kPadPageDown)) {
        int *page = gFS.page == kPagePicker ? &gFS.photoPage : &gFS.gridPage;
        *page += presses & kPadPageDown ? 1 : -1;
        if (*page < 0)
            *page = 0;
        gFS.pageShownAt = SDL_GetTicks();
    }
    if (wheel != 0 && gFS.page != kPageCrop) {
        int *page = gFS.page == kPagePicker ? &gFS.photoPage : &gFS.gridPage;
        *page += wheel < 0 ? 1 : -1;
        if (*page < 0)
            *page = 0;
        gFS.pageShownAt = SDL_GetTicks();
    }
}

static Boolean FriendsEventCallback(SDL_Event *event)
{
    switch (event->type) {
        case SDL_DROPFILE:
            if (event->drop.file != NULL) {
                snprintf(gFS.dropped, sizeof(gFS.dropped), "%s", event->drop.file);
                SDL_free(event->drop.file);
                event->drop.file = NULL;
                gUI.pointer = true;
            }
            return true;
        case SDL_MOUSEWHEEL:
            gFS.wheel += (float)event->wheel.y;
            return true;
        case SDL_KEYUP:
            return !(event->key.keysym.mod & (KMOD_GUI | KMOD_CTRL | KMOD_ALT));
        case SDL_KEYDOWN:
            if (event->key.keysym.mod & (KMOD_GUI | KMOD_CTRL | KMOD_ALT))
                return false;
            switch (event->key.keysym.sym) {
                case SDLK_UP: case SDLK_KP_8:       gFS.keyPresses |= kPadUp; break;
                case SDLK_DOWN: case SDLK_KP_2:     gFS.keyPresses |= kPadDown; break;
                case SDLK_LEFT: case SDLK_KP_4:     gFS.keyPresses |= kPadLeft; break;
                case SDLK_RIGHT: case SDLK_KP_6:    gFS.keyPresses |= kPadRight; break;
                case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: gFS.keyPresses |= kPadAccept; break;
                case SDLK_ESCAPE: case SDLK_BACKSPACE: gFS.keyPresses |= kPadBack; break;
                case SDLK_TAB:                      gFS.keyPresses |= kPadAlt2; break;
                case SDLK_PAGEUP: case SDLK_MINUS:  gFS.keyPresses |= kPadPageUp; break;
                case SDLK_PAGEDOWN: case SDLK_EQUALS: gFS.keyPresses |= kPadPageDown; break;
                case SDLK_r:                        if (gFS.page == kPageCrop) gFS.keyPresses |= kPadAlt2; break;
                default: break;
            }
            return true;
        default:
            return false;
    }
}

/// Players & Friends. canJoin: a friend's game can be joined from here (the Multiplayer
/// screen); returns true with its code when one was chosen.
Boolean RunFriendsScreen(Boolean canJoin, char *joinCode, size_t size)
{
    Boolean connectedHere = !OnlineIsReady() && !OnlineIsConnecting() && !NetGameActive();
    Uint32 lastGather = 0;

    MakeKit();
    memset(gUI.targets, 0, sizeof(gUI.targets));
    gFS.active = true;
    gFS.canJoin = canJoin;
    gFS.wantJoin = false;
    gFS.confirmIndex = -1;
    gFS.toast[0] = 0;
    gFS.problem[0] = 0;
    gFS.tab = kTabFriends;
    gFS.gridPage = 0;
    gFS.openedAt = SDL_GetTicks();
    gUI.pointer = !gControllerHidesCursor;
    gUI.mouseWasDown = true;        // (the click that opened this isn't one here)
    ShowPage(kPageFriends);
    gFS.savedPostDraw = gSpriteWorldP->postDrawCallBack;
    gFS.savedCallback = GetMMEventCallback();
    SWSetPostDrawCallBack(gSpriteWorldP, FriendsPostDraw);
    SetMMEventCallback(FriendsEventCallback);
    ControllerUseRawMenuInput(true);
    SDL_EventState(SDL_DROPFILE, SDL_ENABLE);
    OnlineBrowse(true);
    GatherPeople();

    while (gFS.active && !gQuitGame) {
        SWProcessSpriteWorld(gSpriteWorldP);
        SWAnimateSpriteWorld(gSpriteWorldP);
        ProcessSDLEvents();
        OnlinePoll();
        if (NetGameActive())
            NetPump();
        PumpThumbs();
        if (SDL_GetTicks() - lastGather > 500 && gFS.confirmIndex < 0) {
            GatherPeople();
            lastGather = SDL_GetTicks();
        }
        if (!gSpriteWorldP->frameHasOccurred) {
            SDL_Delay(1);
            continue;
        }
        HandleInput();
    }

    gFS.active = false;
    FreeImage();
    FreePhotos();
    if (gFS.previewTexture != 0)
        glDeleteTextures(1, &gFS.previewTexture);
    gFS.previewTexture = 0;
    ControllerUseRawMenuInput(false);
    SetMMEventCallback(gFS.savedCallback);
    SWSetPostDrawCallBack(gSpriteWorldP, gFS.savedPostDraw);
    if (connectedHere && !gFS.wantJoin)
        OnlineDisconnect();
    if (gFS.wantJoin && joinCode != NULL)
        snprintf(joinCode, size, "%s", gFS.joinCode);
    return gFS.wantJoin;
}

void DoFriendsScreen(void)
{
    RunFriendsScreen(false, NULL, 0);
}
