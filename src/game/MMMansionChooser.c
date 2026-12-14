/*
 * MMMansionChooser.c — choosing what to play together, added by this version: the host of a
 * game on several computers picks one of the game's mansions, a custom mansion, or a game this
 * group of players saved together, from cards with a picture of each one's first room (or of
 * where the save was left off: MMMansionPictures.c).
 *
 * The cards scroll (mouse wheel, arrow keys, a controller's d-pad, page keys or shoulder
 * buttons); clicking one, Return or Cross chooses it. The difficulty (Easy, Normal, Hard) is
 * for the game's own mansions, as on the title screen's mansion map. Drawn with the Players &
 * Friends screen's kit (MMUIKit.inc), in design coordinates (1280x960).
 *
 * The title screen's Custom Mansions uses it too, with the custom mansions alone
 * (kMansionChooserCustomOnly).
 */

#include "MMGame.h"
#include "MMProtos.h"
#include "MMFont.h"
#include "BlitKernel.h"
#include <time.h>

#include "MMUIKit.inc"

#define kMaxCustom      400
#define kMaxSaves       24
#define kMaxItems       (11 + kMaxCustom + kMaxSaves)
#define kColumns        4
#ifdef MM_PS3
    #define kMaxTextures    24      ///< (the PS3's memory: pictures far from view make way)
#else
    #define kMaxTextures    120
#endif

enum { kIDBack = 1, kIDEasy, kIDNormal, kIDHard, kIDItem = 0x10000 };
enum { kSectionSaves, kSectionStandard, kSectionCustom, kNumSections };

/// The cards' place: the viewport the list scrolls in (design units).
static const Rect kView = { 124, 256, 1156, 840 };

typedef struct Item {
    int     section;
    int     index;              ///< the standard mansion's number, or the save's (gCH.saves)
    char    title[256], line2[200], line3[200];
    char    name[256];          ///< a custom mansion's own name (the title is tidied up)
    char    picture[1600];      ///< its picture file ("" none)
    Boolean locked, beaten;
    Boolean tried;              ///< its picture was looked for
    GLuint  texture;
    Uint32  usedAt;             ///< (when it was last shown: the oldest pictures make way)
    Rect    r;                  ///< where it is in the list (y from the list's top)
} Item;

static struct {
    Boolean     active, chosen;
    int         saveMode;
    Item        *items;
    int         numItems, numTextures;
    float       headingY[kNumSections];
    Boolean     hasSection[kNumSections];
    float       height;         ///< the whole list's
    float       scroll, scrollTarget;
    int         difficulty;
    MultiSaveInfo saves[kMaxSaves];
    int         numSaves;
    Uint32      openedAt;
    char        toast[160];
    Uint32      toastAt;
    int         keyPresses;
    float       wheel;
    CallBackPtr savedPostDraw;
    MMEventCallbackPtr savedCallback;
    MansionChoice *choice;
} gCH;

// ---------------------------------------------------------------------------
// The list

static void WhenText(Uint32 savedAt, char *out, size_t size)
{
    long ago = (long)(time(NULL) - (time_t)savedAt);

    if (ago < 120)
        snprintf(out, size, "just now");
    else if (ago < 7200)
        snprintf(out, size, "%ld minutes ago", ago / 60);
    else if (ago < 2 * 86400)
        snprintf(out, size, "%ld hours ago", ago / 3600);
    else
        snprintf(out, size, "%ld days ago", ago / 86400);
}

static Item *AddItem(int section, int index, const char *title)
{
    Item *it;

    if (gCH.numItems >= kMaxItems)
        return NULL;
    it = &gCH.items[gCH.numItems++];
    memset(it, 0, sizeof(*it));
    it->section = section;
    it->index = index;
    snprintf(it->title, sizeof(it->title), "%s", title);
    gCH.hasSection[section] = true;
    return it;
}

/// The title screen's Custom Mansions: the custom mansions alone, no difficulty.
static Boolean CustomOnly(void)
{
    return gCH.saveMode == kMansionChooserCustomOnly;
}

static void Gather(void)
{
    static char customs[kMaxCustom][256];
    int i, n, p;
    char text[256], when[64];

    gCH.numItems = 0;
    memset(gCH.hasSection, 0, sizeof(gCH.hasSection));
        // a game this group saved together (only these players' saves)
    gCH.numSaves = gCH.saveMode >= 0 ? MultiSaveListForCurrentGroup(gCH.saveMode, gCH.saves, kMaxSaves) : 0;
    for (i = 0; i < gCH.numSaves; i++) {
        MultiSaveInfo *s = &gCH.saves[i];
        Item *it = AddItem(kSectionSaves, i, s->name);
        const char *pic;
        if (it == NULL)
            break;
        snprintf(it->line2, sizeof(it->line2), "%s", s->mansion);
        text[0] = 0;
        for (p = 0; p < s->numPlayers && p < kMaxPlayers; p++) {
            size_t len = strlen(text);
            snprintf(text + len, sizeof(text) - len, "%s%s", p == 0 ? "" : p == s->numPlayers - 1 ? " & " : ", ",
                     s->names[p]);
        }
        WhenText(s->savedAt, when, sizeof(when));
        snprintf(it->line3, sizeof(it->line3), "%s, %s", text, when);
        pic = SavePicturePath(s->path);
        if (pic == NULL)
            pic = MansionPicturePath(s->mansion);
        snprintf(it->picture, sizeof(it->picture), "%s", pic != NULL ? pic : "");
    }
        // the game's own
    for (i = 0; i <= 10 && !CustomOnly(); i++) {
        const char *pic;
        Item *it;
        SWCopyPascalStringToCString(GetMansionNameFromIndex((short)i), text);
        it = AddItem(kSectionStandard, i, text);
        if (it == NULL)
            break;
        snprintf(it->line2, sizeof(it->line2), "%s", i < 5 ? "Episode 1" : "Episode 2");
        it->locked = IsMansionLocked((short)i);
        pic = MansionPicturePath(text);
        snprintf(it->picture, sizeof(it->picture), "%s", pic != NULL ? pic : "");
    }
        // custom mansions
    n = MMListCustomMansions(customs, kMaxCustom);
    for (i = 0; i < n; i++) {
        Item *it = AddItem(kSectionCustom, i, customs[i]);
        const char *pic;
        char *c;
        if (it == NULL)
            break;
        snprintf(it->name, sizeof(it->name), "%s", customs[i]);
        for (c = it->title; *c; c++)        // ("Echo_Keep_HD": Echo Keep HD)
            if (*c == '_')
                *c = ' ';
        it->beaten = HasPlayerBeatenCustomMansion(customs[i]);
        snprintf(it->line2, sizeof(it->line2), "%s", CustomOnly() ? (it->beaten ? "Beaten!" : "Not beaten yet")
                                                                  : "Custom mansion");
        pic = MansionPicturePath(customs[i]);
        snprintf(it->picture, sizeof(it->picture), "%s", pic != NULL ? pic : "");
    }
}

/// Where each card goes (the list's own coordinates, from 0 at its top).
static float CardWidth(void)
{
    return (kView.x1 - kView.x0 - 40 - (kColumns - 1) * 18) / kColumns;
}

static float PictureHeight(void)
{
    return (CardWidth() - 16) * 216.0f / 320.0f;
}

static void Layout(void)
{
    float cw = CardWidth(), ch = PictureHeight() + 84, y = 14;
    int s, i, col;

    for (s = 0; s < kNumSections; s++) {
        if (!gCH.hasSection[s])
            continue;
        gCH.headingY[s] = y + 30;
        y += 50;
        for (i = 0, col = 0; i < gCH.numItems; i++) {
            Item *it = &gCH.items[i];
            if (it->section != s)
                continue;
            if (col == kColumns) {
                col = 0;
                y += ch + 20;
            }
            it->r = R(kView.x0 + 20 + col * (cw + 18), y, kView.x0 + 20 + col * (cw + 18) + cw, y + ch);
            col++;
        }
        y += ch + 26;
    }
    gCH.height = y;
}

static float MaxScroll(void)
{
    float m = gCH.height - (kView.y1 - kView.y0);
    return m > 0 ? m : 0;
}

/// A card's place on the screen now.
static Rect OnScreen(const Item *it)
{
    return Offset(it->r, 0, kView.y0 - gCH.scroll);
}

static void FreeTexture(Item *it)
{
    if (it->texture != 0) {
        glDeleteTextures(1, &it->texture);
        it->texture = 0;
        gCH.numTextures--;
    }
    it->tried = false;
}

/// The pictures of the cards in view (or about to be), two a frame; far ones make way.
static void LoadPictures(void)
{
    int i, loaded = 0;

    for (i = 0; i < gCH.numItems && loaded < 2; i++) {
        Item *it = &gCH.items[i];
        Rect r = OnScreen(it);
        PictureImage img;
        char why[200];
        if (it->tried || r.y1 < kView.y0 - 300 || r.y0 > kView.y1 + 300)
            continue;
        it->tried = true;
        if (!it->picture[0])
            continue;
        if (gCH.numTextures >= kMaxTextures) {          // the one shown longest ago makes way
            int j, oldest = -1;
            for (j = 0; j < gCH.numItems; j++)
                if (gCH.items[j].texture != 0 && (oldest < 0 || gCH.items[j].usedAt < gCH.items[oldest].usedAt))
                    oldest = j;
            if (oldest >= 0)
                FreeTexture(&gCH.items[oldest]);
        }
        memset(&img, 0, sizeof(img));
        if (PictureLoadFile(it->picture, &img, why, sizeof(why))) {
            it->texture = PictureMakeTexture(img.rgba, img.w, img.h);
            if (it->texture != 0)
                gCH.numTextures++;
        }
        PictureFree(&img);
        loaded++;
    }
}

static void Toast(const char *text)
{
    snprintf(gCH.toast, sizeof(gCH.toast), "%s", text);
    gCH.toastAt = SDL_GetTicks();
}

// ---------------------------------------------------------------------------
// Drawing

/// A night sky with the moon, for a mansion without a picture yet.
static void NoPicture(Rect p, float alpha)
{
    RoundRect(p, 6, Alpha(Hex(0x2e1c45), alpha), Alpha(Hex(0x120a1e), alpha));
    Disc(p.x1 - 34, p.y0 + 30, 14, Alpha(Hex(0xfff3cf), alpha * 0.85f));
    Disc(p.x1 - 28, p.y0 + 25, 12, Alpha(Hex(0x2a1940), alpha));
        // the mansion's outline: a house with two towers
    Fill(R(p.x0 + 30, p.y1 - 44, p.x0 + 110, p.y1), Alpha(Hex(0x0a0612), alpha));
    Fill(R(p.x0 + 22, p.y1 - 70, p.x0 + 44, p.y1), Alpha(Hex(0x0a0612), alpha));
    Fill(R(p.x0 + 96, p.y1 - 62, p.x0 + 118, p.y1), Alpha(Hex(0x0a0612), alpha));
    Fill(R(p.x0 + 58, p.y1 - 30, p.x0 + 66, p.y1 - 20), Alpha(Hex(0xf2cd6a), alpha * 0.8f));
    TextAt(gUI.font, 12, "No picture yet", (p.x0 + p.x1) / 2 + 30, p.y1 - 12, 1, Alpha(kLilac, alpha * 0.8f), 0, 0);
}

static void DrawCard(int i, float alpha)
{
    Item *it = &gCH.items[i];
    int id = kIDItem + i;
    Boolean lit = Lit(id);
    Rect b = OnScreen(it), pic;
    float lift = lit ? 3 : 0;

    if (b.y1 < kView.y0 - 20 || b.y0 > kView.y1 + 20)
        return;
    it->usedAt = SDL_GetTicks();
    {       // (the mouse: only the part in view)
        Rect hit = R(b.x0, SDL_max(b.y0, kView.y0), b.x1, SDL_min(b.y1, kView.y1));
        if (hit.y1 > hit.y0)
            AddTarget(id, hit, true);
    }
    b = Offset(b, 0, -lift);
    if (Focused(id))
        FocusRing(b, 12, alpha);
    Shadow(b, lit ? 12 : 8, alpha * (lit ? 0.45f : 0.3f));
    Card(b, 12, 1.5f, Alpha(lit ? Hex(0xe0b85a) : Hex(0xdccba2), alpha), Alpha(kWhite, alpha),
         Alpha(Hex(0xfbf3e3), alpha));
    pic = R(b.x0 + 8, b.y0 + 8, b.x1 - 8, b.y0 + 8 + PictureHeight());
    Fill(Inset(pic, -1), Alpha(Hex(0x3a2714), alpha * 0.5f));
    if (it->texture != 0)
        Image(it->texture, pic, alpha);
    else
        NoPicture(pic, alpha);
    if (it->section == kSectionSaves) {         // a ribbon across the corner
        Rect ribbon = R(pic.x0 + 6, pic.y0 + 6, pic.x0 + 98, pic.y0 + 26);
        RoundRect(ribbon, 6, Alpha(Hex(0x7d5bc2), alpha), Alpha(Hex(0x553a92), alpha));
        TextAt(gUI.font, 12, "CONTINUE", (ribbon.x0 + ribbon.x1) / 2, ribbon.y1 - 6, 1, Alpha(kWhite, alpha), 0, 84);
    }
    if (it->beaten) {                           // a gold star: beaten
        glBindTexture(GL_TEXTURE_2D, gUI.star);
        glColor4f(1.0f, 0.86f, 0.35f, alpha);
        glBegin(GL_QUADS);
        glTexCoord2f(0, 0); glVertex2f(pic.x1 - 34, pic.y0 + 4);
        glTexCoord2f(1, 0); glVertex2f(pic.x1 - 4, pic.y0 + 4);
        glTexCoord2f(1, 1); glVertex2f(pic.x1 - 4, pic.y0 + 34);
        glTexCoord2f(0, 1); glVertex2f(pic.x1 - 34, pic.y0 + 34);
        glEnd();
    }
    if (it->locked) {                           // dimmed, with a padlock
        float cx = (pic.x0 + pic.x1) / 2, cy = (pic.y0 + pic.y1) / 2;
        Fill(pic, Alpha(Hex(0x0a0612), alpha * 0.6f));
        Disc(cx, cy - 10, 13, Alpha(kGold, alpha));
        Disc(cx, cy - 10, 8, Alpha(Hex(0x2a1940), alpha));
        RoundRect(R(cx - 18, cy - 8, cx + 18, cy + 18), 4, Alpha(kGold, alpha), Alpha(Hex(0xc99a3e), alpha));
        Disc(cx, cy + 4, 3, Alpha(Hex(0x2a1940), alpha));
    }
    TextAt(gUI.font, 18, it->title, (b.x0 + b.x1) / 2, pic.y1 + 28, 1, Alpha(kInk, alpha), 0, b.x1 - b.x0 - 16);
    TextAt(gUI.font, 13, it->line2, (b.x0 + b.x1) / 2, pic.y1 + 48, 1, Alpha(kInkSoft, alpha), 0, b.x1 - b.x0 - 16);
    if (it->line3[0])
        TextAt(gUI.font, 12, it->line3, (b.x0 + b.x1) / 2, pic.y1 + 66, 1, Alpha(kInkSoft, alpha * 0.85f), 0,
               b.x1 - b.x0 - 16);
    else if (it->section == kSectionStandard)
        TextAt(gUI.font, 12, it->index == 0 ? "Normal only" : it->locked ? "Locked" : gCH.difficulty == 0 ? "Easy"
               : gCH.difficulty == 2 ? "Hard" : "Normal", (b.x0 + b.x1) / 2, pic.y1 + 66, 1,
               Alpha(it->locked ? Hex(0xb03a2e) : kInkSoft, alpha * 0.85f), 0, b.x1 - b.x0 - 16);
}

static void DrawDifficulty(float alpha)
{
    static const char *names[] = { "Easy", "Normal", "Hard" };
    int i;

    Text(15, "DIFFICULTY", 806, 228, 2, Alpha(kLilac, alpha));
    for (i = 0; i < 3; i++) {
        Rect b = R(820 + i * 112, 198, 924 + i * 112, 238);
        Button(kIDEasy + i, b, names[i], gCH.difficulty == i ? kStyleGold : kStyleGray, true, alpha, 17);
    }
}

static void DrawList(SpriteWorldPtr w, float alpha)
{
    static const char *headings[] = { "Carry on together", "The game's mansions", "Custom mansions" };
    Rect panel = Inset(kView, -8);
    int s, i;

    Shadow(panel, 12, alpha * 0.4f);
    RoundRect(panel, 14, Alpha(kParchTop, alpha), Alpha(kParchBottom, alpha));
    UIClip(w, kView);
    for (s = 0; s < kNumSections; s++) {
        float y = gCH.headingY[s] + kView.y0 - gCH.scroll;
        if (!gCH.hasSection[s] || y < kView.y0 - 40 || y > kView.y1 + 40)
            continue;
        TextAt(gUI.titleFont, 30, headings[s], kView.x0 + 22, y, 0, Alpha(kInk, alpha), 0, 0);
        Fill(R(kView.x0 + 22, y + 8, kView.x1 - 22, y + 9), Alpha(Hex(0xc8a868), alpha));
    }
    for (i = 0; i < gCH.numItems; i++)
        DrawCard(i, alpha);
    UIUnclip();
        // the list fades under its edges
    RoundRect(R(kView.x0, kView.y0 - 1, kView.x1, kView.y0 + 14), 0, Alpha(kParchTop, alpha), Alpha(kParchTop, 0));
    RoundRect(R(kView.x0, kView.y1 - 14, kView.x1, kView.y1 + 1), 0, Alpha(kParchBottom, 0), Alpha(kParchBottom, alpha));
        // the scroll bar
    if (MaxScroll() > 0) {
        Rect track = R(kView.x1 - 2, kView.y0 + 10, kView.x1 + 4, kView.y1 - 10);
        float h = track.y1 - track.y0, thumbH = SDL_max(40.0f, h * (kView.y1 - kView.y0) / gCH.height);
        float top = track.y0 + (h - thumbH) * (gCH.scroll / MaxScroll());
        RoundRect(track, 3, Alpha(Hex(0xd8c49a), alpha), Alpha(Hex(0xd8c49a), alpha));
        RoundRect(R(track.x0, top, track.x1, top + thumbH), 3, Alpha(Hex(0xb08a46), alpha), Alpha(Hex(0x8c6a2e), alpha));
    }
}

static void ChooserPostDraw(SpriteWorldPtr w)
{
    float alpha = EaseOut(Since(gCH.openedAt) / 0.25f), toastT;
    char text[120];
    int customs = 0, i;

    if (gCH.savedPostDraw != NULL)
        gCH.savedPostDraw(w);
    if (w != gSpriteWorldP || !gCH.active)
        return;
    BeginDesign(w);
    gUI.numTargets = 0;
    Fill(R(-200, -200, 1480, 1160), Alpha(Hex(0x05020a), 0.72f * alpha));
    glPushMatrix();         // the window grows into place
    glTranslatef(640, 480, 0);
    glScalef(0.96f + 0.04f * alpha, 0.96f + 0.04f * alpha, 1);
    glTranslatef(-640, -480, 0);
    DrawFrame(CustomOnly() ? "Custom Mansions" : "Choose a Mansion", alpha);
    Button(kIDBack, R(116, 96, 206, 134), "Back", kStyleGray, true, alpha, 16);
    for (i = 0; i < gCH.numItems; i++)
        customs += gCH.items[i].section == kSectionCustom;
    if (CustomOnly()) {
        int beaten = 0;
        for (i = 0; i < gCH.numItems; i++)
            beaten += gCH.items[i].beaten;
        snprintf(text, sizeof(text), "%d custom mansions  -  %d beaten", customs, beaten);
    } else if (gCH.numSaves > 0)
        snprintf(text, sizeof(text), "%d saved together  -  11 mansions  -  %d custom", gCH.numSaves, customs);
    else
        snprintf(text, sizeof(text), "11 mansions  -  %d custom", customs);
    Text(15, text, kView.x0, 228, 0, Alpha(kLilac, alpha));
    if (!CustomOnly())
        DrawDifficulty(alpha);
    DrawList(w, alpha);
    if (gCH.numItems == 0) {
        TextAt(gUI.titleFont, 32, "No custom mansions yet", 640, 500, 1, Alpha(kInk, alpha), 0, 0);
#ifdef MM_PS3
        Paragraph(18, "Put them in a folder named \"Midnight Mansion HD Custom Mansions\" at the top of a USB "
                  "flash drive.", 640, 546, 760, 26, Alpha(kInkSoft, alpha));
#else
        Paragraph(18, "Put them in the Custom Mansions folder.", 640, 546, 760, 26, Alpha(kInkSoft, alpha));
#endif
    }
    if (CustomOnly())
        DrawFooter("Click a mansion to play it  -  scroll to see more  -  R: its online records  -  Esc goes back",
#ifdef MM_PS3
                   "Cross: play    Circle: back    Square: online records    L1/R1: page",
#else
                   "A: play    B: back    X: online records    LB/RB: page",
#endif
                   alpha);
    else
        DrawFooter("Click a mansion  -  scroll to see more  -  R: its online records  -  Esc goes back",
#ifdef MM_PS3
                   "Cross: choose    Circle: back    Triangle: difficulty    Square: online records    L1/R1: page",
#else
                   "A: choose    B: back    Y: difficulty    X: online records    LB/RB: page",
#endif
                   alpha);
    glPopMatrix();
    toastT = Since(gCH.toastAt);
    if (gCH.toast[0] && toastT < 3.2f) {
        float drop = EaseOut(toastT / 0.3f) * (toastT > 2.8f ? 1 - (toastT - 2.8f) / 0.4f : 1);
        float tw = TextWidth(gUI.font, 19, gCH.toast) + 70;
        Rect pill = R(640 - tw / 2, -50 + drop * 76, 640 + tw / 2, -50 + drop * 76 + 46);
        Shadow(pill, 10, 0.5f * drop);
        Card(pill, 23, 2, Alpha(kGold, drop), Alpha(Hex(0x3a2557), drop), Alpha(Hex(0x1e1230), drop));
        Disc(pill.x0 + 24, (pill.y0 + pill.y1) / 2, 7, Alpha(Hex(0xff9a1f), drop));
        TextAt(gUI.font, 19, gCH.toast, pill.x0 + 40, pill.y1 - 16, 0, Alpha(kWhite, drop), 0.5f, 0);
    }
    EndDesign();
    DrawCursorOnTop();
}

// ---------------------------------------------------------------------------
// Input

/// Scrolls so the card is in view.
static void ShowItem(int i)
{
    const Item *it = &gCH.items[i];
    float top = it->r.y0 - 14, bottom = it->r.y1 + 14 - (kView.y1 - kView.y0);

    if (it->section != kSectionCustom || i == 0 || gCH.items[i - 1].section != it->section)
        top -= 50;          // (the first row: its heading too)
    if (gCH.scrollTarget > top)
        gCH.scrollTarget = top;
    if (gCH.scrollTarget < bottom)
        gCH.scrollTarget = bottom;
    gCH.scrollTarget = Clamp(gCH.scrollTarget, 0, MaxScroll());
}

/// The nearest card or button that way (dx, dy: -1, 0 or 1), from all of them, not only those
/// in view.
static int Neighbour(int dx, int dy)
{
    Rect from;
    float fx, fy, best = 1e9f;
    int i, found = 0, n;
    Rect rects[kMaxItems + 4];
    int ids[kMaxItems + 4];

    n = 0;
    for (i = 0; i < 4; i++) {
        const Target *t = FindTarget(kIDBack + i);
        if (t != NULL) {
            rects[n] = t->r;
            ids[n++] = t->id;
        }
    }
    for (i = 0; i < gCH.numItems; i++) {
        rects[n] = OnScreen(&gCH.items[i]);
        ids[n++] = kIDItem + i;
    }
    for (i = 0; i < n && ids[i] != gUI.focus; i++)
        ;
    if (i == n)
        return gCH.numItems > 0 ? kIDItem : kIDBack;
    from = rects[i];
    fx = (from.x0 + from.x1) / 2;
    fy = (from.y0 + from.y1) / 2;
    for (i = 0; i < n; i++) {
        float tx = (rects[i].x0 + rects[i].x1) / 2, ty = (rects[i].y0 + rects[i].y1) / 2, along, across, score;
        if (ids[i] == gUI.focus)
            continue;
        along = (tx - fx) * dx + (ty - fy) * dy;
        across = dx != 0 ? fabsf(ty - fy) : fabsf(tx - fx);
        if (along <= 4 || (dx != 0 && across > 40))    // (left and right: along the row only)
            continue;
        score = along + across * 2.5f;
        if (score < best) {
            best = score;
            found = ids[i];
        }
    }
    return found;
}

static void Choose(int id)
{
    MansionChoice *c = gCH.choice;

    if (id == kIDBack) {
        gCH.active = false;
        return;
    }
    if (id >= kIDEasy && id <= kIDHard) {
        gCH.difficulty = id - kIDEasy;
        MMPlaySound(0x0b, 8, 1);
        return;
    }
    if (id >= kIDItem && id - kIDItem < gCH.numItems) {
        Item *it = &gCH.items[id - kIDItem];
        memset(c, 0, sizeof(*c));
        if (it->locked) {
            Toast(it->index == 10 ? "Spider Palace opens once every other mansion is beaten"
                                  : "This mansion is locked");
            return;
        }
        if (it->section == kSectionSaves) {
            c->kind = kChoseSave;
            c->save = gCH.saves[it->index];
        } else if (it->section == kSectionStandard) {
            c->kind = kChoseStandard;
            c->standard = (short)it->index;
            c->difficulty = it->index == 0 ? 1 : gCH.difficulty;
        } else {
            c->kind = kChoseCustom;
            snprintf(c->custom, sizeof(c->custom), "%s", it->name);
        }
        gCH.chosen = true;
        gCH.active = false;
    }
}

static void HandleInput(void)
{
    SWPoint mouse;
    Boolean down, clicked, released, moved;
    int presses = gCH.keyPresses | TakeControllerMenuPresses(), i, next;
    float wheel = gCH.wheel;

    gCH.keyPresses = 0;
    gCH.wheel = 0;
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
    if (wheel != 0)
        gCH.scrollTarget = Clamp(gCH.scrollTarget - wheel * 110, 0, MaxScroll());

        // keys and controllers: move by direction, choose, go back
    if (presses & (kPadUp | kPadDown | kPadLeft | kPadRight)) {
        gUI.pointer = false;
        next = Neighbour(presses & kPadLeft ? -1 : presses & kPadRight ? 1 : 0,
                         presses & kPadUp ? -1 : presses & kPadDown ? 1 : 0);
        if (next != 0) {
            gUI.focus = next;
            if (next >= kIDItem)
                ShowItem(next - kIDItem);
            else if (presses & kPadUp)
                gCH.scrollTarget = 0;
            MMPlaySound(0x0b, 8, 1);
        }
    }
    if (presses & (kPadPageUp | kPadPageDown)) {
        float page = (kView.y1 - kView.y0) * 0.85f;
        gCH.scrollTarget = Clamp(gCH.scrollTarget + (presses & kPadPageDown ? page : -page), 0, MaxScroll());
    }
    if ((presses & kPadAlt2) && !CustomOnly()) {
        gCH.difficulty = (gCH.difficulty + 1) % 3;
        MMPlaySound(0x0b, 8, 1);
    }
    if (presses & kPadAlt) {        // a mansion's online records (MMRecordsScreen.c)
        int id = gUI.pointer ? gUI.hover : gUI.focus;
        if (id >= kIDItem && id - kIDItem < gCH.numItems && gCH.items[id - kIDItem].section != kSectionSaves) {
            const Item *it = &gCH.items[id - kIDItem];
            char name[256];
            if (it->section == kSectionStandard)
                SWCopyPascalStringToCString(GetMansionNameFromIndex((short)it->index), name);
            else
                snprintf(name, sizeof(name), "%s", it->name);
            LeaderboardShowRecords(name, it->section == kSectionStandard && it->index == 0 ? 1 : gCH.difficulty);
            gUI.mouseWasDown = true;
            return;
        }
    }
    if (presses & kPadAccept) {
        gUI.pointer = false;
        if (gUI.focus == 0)
            gUI.focus = Neighbour(1, 0);
        else
            Choose(gUI.focus);
    }
    if (presses & kPadBack)
        gCH.active = false;
}

static Boolean ChooserEventCallback(SDL_Event *event)
{
    switch (event->type) {
        case SDL_MOUSEWHEEL:
            gCH.wheel += (float)event->wheel.y;
            return true;
        case SDL_KEYUP:
            return !(event->key.keysym.mod & (KMOD_GUI | KMOD_CTRL | KMOD_ALT));
        case SDL_KEYDOWN:
            if (event->key.keysym.mod & (KMOD_GUI | KMOD_CTRL | KMOD_ALT))
                return false;
            switch (event->key.keysym.sym) {
                case SDLK_UP: case SDLK_KP_8:       gCH.keyPresses |= kPadUp; break;
                case SDLK_DOWN: case SDLK_KP_2:     gCH.keyPresses |= kPadDown; break;
                case SDLK_LEFT: case SDLK_KP_4:     gCH.keyPresses |= kPadLeft; break;
                case SDLK_RIGHT: case SDLK_KP_6:    gCH.keyPresses |= kPadRight; break;
                case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: gCH.keyPresses |= kPadAccept; break;
                case SDLK_ESCAPE: case SDLK_BACKSPACE: gCH.keyPresses |= kPadBack; break;
                case SDLK_TAB:                      gCH.keyPresses |= kPadAlt2; break;
                case SDLK_r:                        gCH.keyPresses |= kPadAlt; break;
                case SDLK_PAGEUP:                   gCH.keyPresses |= kPadPageUp; break;
                case SDLK_PAGEDOWN:                 gCH.keyPresses |= kPadPageDown; break;
                case SDLK_HOME:                     gCH.scrollTarget = 0; break;
                case SDLK_END:                      gCH.scrollTarget = MaxScroll(); break;
                default: break;
            }
            return true;
        default:
            return false;
    }
}

/// The host chooses what the players play: saveMode is the kind of saves this group may carry on
/// (kMultiSaveCoop or kMultiSaveArcade), or -1 for none. Returns false if they went back.
Boolean RunMansionChooser(int saveMode, MansionChoice *choice)
{
    int i;

    memset(choice, 0, sizeof(*choice));
    gCH.items = (Item *)calloc(kMaxItems, sizeof(Item));
    if (gCH.items == NULL)
        return false;
    MakeKit();
    memset(gUI.targets, 0, sizeof(gUI.targets));
    gUI.numTargets = 0;
    gUI.focus = gUI.hover = 0;
    gUI.pointer = !gControllerHidesCursor;
    gUI.mouseWasDown = true;        // (the click that opened this isn't one here)
    gCH.active = true;
    gCH.chosen = false;
    gCH.choice = choice;
    gCH.saveMode = saveMode;
    gCH.difficulty = gDifficultySetting >= 0 && gDifficultySetting <= 2 ? gDifficultySetting : 1;
    gCH.scroll = gCH.scrollTarget = 0;
    gCH.numTextures = 0;
    gCH.toast[0] = 0;
    gCH.openedAt = SDL_GetTicks();
    Gather();
    Layout();
    gCH.savedPostDraw = gSpriteWorldP->postDrawCallBack;
    gCH.savedCallback = GetMMEventCallback();
    SWSetPostDrawCallBack(gSpriteWorldP, ChooserPostDraw);
    SetMMEventCallback(ChooserEventCallback);
    ControllerUseRawMenuInput(true);
    MMSetCursorForGame();

    while (gCH.active && !gQuitGame) {
        SWProcessSpriteWorld(gSpriteWorldP);
        SWAnimateSpriteWorld(gSpriteWorldP);
        ProcessSDLEvents();
        if (NetGameActive())
            NetPump();
        if (!gSpriteWorldP->frameHasOccurred) {
            SDL_Delay(1);
            continue;
        }
        gCH.scroll += (gCH.scrollTarget - gCH.scroll) * 0.3f;
        if (fabsf(gCH.scrollTarget - gCH.scroll) < 0.5f)
            gCH.scroll = gCH.scrollTarget;
        LoadPictures();
        HandleInput();
    }

    gCH.active = false;
    ControllerUseRawMenuInput(false);
    SetMMEventCallback(gCH.savedCallback);
    SWSetPostDrawCallBack(gSpriteWorldP, gCH.savedPostDraw);
    for (i = 0; i < gCH.numItems; i++)
        FreeTexture(&gCH.items[i]);
    free(gCH.items);
    gCH.items = NULL;
    gCH.numItems = 0;
    return gCH.chosen && !gQuitGame;
}
