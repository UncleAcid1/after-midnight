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

#if !defined(MM_PS3)
#define kThumbThread 1      ///< photos are decoded on a thread (the PS3 does one a frame)
#endif

#define kMaxPhotos      600
#define kThumbSize      160
#define kGridCols       4
#define kGridRows       2
#define kPhotoCols      5
#define kPhotoRows      3
#define kMaxTargets     64

enum { kPageFriends, kPagePicker, kPageCrop };
enum { kTabFriends, kTabPlayed };
enum { kStyleGreen, kStyleBlue, kStyleOrange, kStyleGray, kStyleRed, kStyleGold };

    // what a button does (the target's id: kind << 16 | index)
enum {
    kIDClose = 1, kIDTabFriends, kIDTabPlayed, kIDChangePicture, kIDRemovePicture, kIDCopyCode, kIDPagePrev,
    kIDPageNext, kIDAddByCode, kIDConfirmYes, kIDConfirmNo, kIDBack, kIDLookAgain, kIDRotate, kIDSave,
    kIDZoomIn, kIDZoomOut, kIDCropArea, kIDSlider, kIDUseOldCode,
    kIDCardButton = 0x100, kIDCardRemove = 0x200, kIDPhoto = 0x300, kIDDropZone = 0x400
};
#define KIND(id)    ((id) & 0xff00)
#define INDEX(id)   ((id) & 0xff)

typedef struct Color { float r, g, b, a; } Color;
#define RGB(hex)    { ((hex) >> 16 & 0xff) / 255.0f, ((hex) >> 8 & 0xff) / 255.0f, ((hex) & 0xff) / 255.0f, 1.0f }

typedef struct Rect { float x0, y0, x1, y1; } Rect;

typedef struct Target {
    int     id;
    Rect    r;
    Boolean enabled;
} Target;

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

        // fonts and generated textures
    MMFont      *titleFont, *font;
    GLuint      wood, disc, shadow, star;
    int         woodW, woodH;

        // input
    Target      targets[kMaxTargets];
    int         numTargets;
    int         focus, hover;           ///< target ids (0 none)
    Boolean     pointer, mouseWasDown;
    SWPoint     mouse;

        // the friends page
    Person      people[80];
    int         numPeople, numFriends;
    Boolean     canJoin, wantJoin;
    char        joinCode[32];
    int         confirmIndex;           ///< asking whether to remove people[confirmIndex] (-1 no)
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

static float gScale = 1.0f;
static const float kPi = 3.14159265f;

// ---------------------------------------------------------------------------
// Little things

static float Clamp(float v, float lo, float hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static float EaseOut(float t)
{
    t = Clamp(t, 0, 1);
    return 1 - (1 - t) * (1 - t) * (1 - t);
}

static float Since(Uint32 at)
{
    return (float)(SDL_GetTicks() - at) / 1000.0f;
}

static float Pulse(float speed)
{
    return 0.5f + 0.5f * sinf((float)SDL_GetTicks() / 1000.0f * speed);
}

static Rect R(float x0, float y0, float x1, float y1)
{
    Rect r;
    r.x0 = x0; r.y0 = y0; r.x1 = x1; r.y1 = y1;
    return r;
}

static Rect Inset(Rect r, float d)
{
    return R(r.x0 + d, r.y0 + d, r.x1 - d, r.y1 - d);
}

static Rect Offset(Rect r, float dx, float dy)
{
    return R(r.x0 + dx, r.y0 + dy, r.x1 + dx, r.y1 + dy);
}

static Boolean Inside(Rect r, float x, float y)
{
    return x >= r.x0 && x < r.x1 && y >= r.y0 && y < r.y1;
}

static Color Mix(Color a, Color b, float t)
{
    Color c;
    c.r = a.r + (b.r - a.r) * t;
    c.g = a.g + (b.g - a.g) * t;
    c.b = a.b + (b.b - a.b) * t;
    c.a = a.a + (b.a - a.a) * t;
    return c;
}

static Color Bright(Color c, float f)
{
    c.r = Clamp(c.r * f, 0, 1);
    c.g = Clamp(c.g * f, 0, 1);
    c.b = Clamp(c.b * f, 0, 1);
    return c;
}

static Color Alpha(Color c, float a)
{
    c.a *= a;
    return c;
}

static Color Hex(Uint32 hex)
{
    Color c = RGB(hex);
    return c;
}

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

// ---------------------------------------------------------------------------
// Drawing kit

/// Where the screen (1280x960 design units) goes, in the world's drawing units: scale and offset.
/// On the menus the world is the whole window and its design scale is the screen's. During a game
/// (from split screen's pause menu, say) the world is the game's 640x480 below the score bar: the
/// screen is fitted into what shows of it, centred.
static void DesignTransform(SpriteWorldPtr w, float *sx, float *sy, float *ox, float *oy)
{
    if (w->worldRect.left == 0 && w->worldRect.top == 0 && w->designWidth == 1280) {
        *sx = w->designScaleH;
        *sy = w->designScaleV;
        *ox = *oy = 0;
    } else {
        float availW = (float)(w->worldRect.right - w->worldRect.left) * w->windowScaleH;
        float availH = (float)(w->worldRect.bottom - w->worldRect.top) * w->windowScaleV;
        float scale = SDL_min(availW / 1280.0f, availH / 960.0f);
        *sx = *sy = scale > 0 ? scale : 1.0f;
        *ox = (availW - 1280.0f * *sx) / 2;
        *oy = (availH - 960.0f * *sy) / 2;
    }
}

/// The mouse (or the controller's pointer) in the screen's design units.
static Boolean DesignMouse(SpriteWorldPtr w, SWPoint *mouse)
{
    Boolean down = MMGetMouse(mouse);
    float sx, sy, ox, oy, x, y;

    if (w->worldRect.left == 0 && w->worldRect.top == 0 && w->designWidth == 1280) {
        SWConvertCoordinates(w, mouse);
        return down;
    }
    DesignTransform(w, &sx, &sy, &ox, &oy);
        // MMGetMouse gives the world's units from the window's corner; the drawing starts at the
        // world's corner
    x = ((float)mouse->h - (float)w->worldRect.left) * w->windowScaleH;
    y = ((float)mouse->v - (float)w->worldRect.top) * w->windowScaleV;
    mouse->h = (short)((x - ox) / sx);
    mouse->v = (short)((y - oy) / sy);
    return down;
}

static void BeginDesign(SpriteWorldPtr w)
{
    float sx, sy, ox, oy;

    DesignTransform(w, &sx, &sy, &ox, &oy);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    glTranslatef(ox, oy, 0.0f);
    glScalef(sx, sy, 1.0f);
    gScale = sy > 0 ? sy : 1.0f;
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_TEXTURE_2D);
}

static void EndDesign(void)
{
    glPopMatrix();
}

static GLuint LoadTextureFile(const char *path, int *w, int *h)
{
    SDL_Surface *surface = BKLoadSurface(path), *rgba;
    GLuint texture;

    if (surface == NULL)
        return 0;
    rgba = SDL_ConvertSurfaceFormat(surface, SDL_PIXELFORMAT_RGBA32, 0);
    SDL_FreeSurface(surface);
    if (rgba == NULL)
        return 0;
    if (rgba->pitch != rgba->w * 4) {
        SDL_FreeSurface(rgba);
        return 0;
    }
    texture = PictureMakeTexture((const Uint8 *)rgba->pixels, rgba->w, rgba->h);
    *w = rgba->w;
    *h = rgba->h;
    SDL_FreeSurface(rgba);
    return texture;
}

/// White shapes with soft edges, tinted when drawn: a disc (rounded corners, dots), a blurred
/// disc (shadows and glows) and a star (levels).
static void MakeKit(void)
{
    static Uint8 pixels[128 * 128 * 4];
    char path[1100];
    int x, y, sx, sy, k;

    if (gFS.titleFont == NULL)
        gFS.titleFont = MMFontLoad(GetFontsFolderPath("BlackChancery.TTF"));
    if (gFS.font == NULL)
        gFS.font = MMFontLoad(GetFontsFolderPath("Action Man.ttf"));
    if (gFS.wood == 0) {
        snprintf(path, sizeof(path), "%scustom dialog.png", GetScreensFolderPath());
        gFS.wood = LoadTextureFile(path, &gFS.woodW, &gFS.woodH);
    }
    if (gFS.disc != 0)
        return;
    for (k = 0; k < 3; k++) {
        for (y = 0; y < 128; y++)
            for (x = 0; x < 128; x++) {
                float a = 0;
                Uint8 *p = pixels + (y * 128 + x) * 4;
                if (k == 0) {           // the disc, 4x4 samples a pixel
                    for (sy = 0; sy < 4; sy++)
                        for (sx = 0; sx < 4; sx++) {
                            float dx = x + (sx + 0.5f) / 4 - 64, dy = y + (sy + 0.5f) / 4 - 64;
                            a += dx * dx + dy * dy <= 63.0f * 63.0f ? 1.0f / 16 : 0;
                        }
                } else if (k == 1) {    // the shadow: fades from the middle out
                    float dx = x + 0.5f - 64, dy = y + 0.5f - 64, d = sqrtf(dx * dx + dy * dy) / 64.0f;
                    a = Clamp(1 - d, 0, 1);
                    a = a * a * (3 - 2 * a);
                } else {                // the star: five points
                    for (sy = 0; sy < 4; sy++)
                        for (sx = 0; sx < 4; sx++) {
                            float px = x + (sx + 0.5f) / 4 - 64, py = y + (sy + 0.5f) / 4 - 66;
                            float angle = atan2f(py, px) + kPi / 2, r = sqrtf(px * px + py * py);
                            float seg = fmodf(angle + 20 * kPi, 2 * kPi / 5) / (2 * kPi / 5);
                            float t = fabsf(seg - 0.5f) * 2;     // 1 at a point, 0 between
                            float edge = 26 + (62 - 26) * powf(t, 1.6f);
                            a += r <= edge ? 1.0f / 16 : 0;
                        }
                }
                p[0] = p[1] = p[2] = 255;
                p[3] = (Uint8)(Clamp(a, 0, 1) * 255);
            }
        if (k == 0)
            gFS.disc = PictureMakeTexture(pixels, 128, 128);
        else if (k == 1)
            gFS.shadow = PictureMakeTexture(pixels, 128, 128);
        else
            gFS.star = PictureMakeTexture(pixels, 128, 128);
    }
}

/// Colour for a point at y between the top and bottom colours.
static void VertexColor(Color top, Color bottom, float y0, float y1, float y)
{
    Color c = Mix(top, bottom, y1 > y0 ? Clamp((y - y0) / (y1 - y0), 0, 1) : 0);
    glColor4f(c.r, c.g, c.b, c.a);
}

/// A rounded rectangle from a round texture, nine pieces (corners of radius r), shaded from
/// top to bottom.
static void NineSlice(GLuint texture, Rect b, float r, Color top, Color bottom)
{
    float xs[4], ys[4], us[4] = { 0, 0.5f, 0.5f, 1 };
    int i, j;

    r = SDL_min(r, SDL_min((b.x1 - b.x0) / 2, (b.y1 - b.y0) / 2));
    if (r < 0)
        return;
    xs[0] = b.x0; xs[1] = b.x0 + r; xs[2] = b.x1 - r; xs[3] = b.x1;
    ys[0] = b.y0; ys[1] = b.y0 + r; ys[2] = b.y1 - r; ys[3] = b.y1;
    glBindTexture(GL_TEXTURE_2D, texture);
    glBegin(GL_QUADS);
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++) {
            VertexColor(top, bottom, b.y0, b.y1, ys[i]);
            glTexCoord2f(us[j], us[i]);         glVertex2f(xs[j], ys[i]);
            glTexCoord2f(us[j + 1], us[i]);     glVertex2f(xs[j + 1], ys[i]);
            VertexColor(top, bottom, b.y0, b.y1, ys[i + 1]);
            glTexCoord2f(us[j + 1], us[i + 1]); glVertex2f(xs[j + 1], ys[i + 1]);
            glTexCoord2f(us[j], us[i + 1]);     glVertex2f(xs[j], ys[i + 1]);
        }
    glEnd();
}

static void RoundRect(Rect b, float r, Color top, Color bottom)
{
    NineSlice(gFS.disc, b, r, top, bottom);
}

/// A soft shadow under a rounded rectangle (spread: how far it blurs out).
static void Shadow(Rect b, float spread, float alpha)
{
    Color c = { 0, 0, 0, alpha };
    NineSlice(gFS.shadow, R(b.x0 - spread, b.y0 - spread * 0.6f, b.x1 + spread, b.y1 + spread * 1.4f), spread * 2, c, c);
}

/// A glow around something (gold, for what has the focus).
static void Glow(Rect b, float spread, Color c)
{
    NineSlice(gFS.shadow, R(b.x0 - spread, b.y0 - spread, b.x1 + spread, b.y1 + spread), spread * 2, c, c);
}

/// A rounded rectangle with a border (outer colour, then the fill inside it).
static void Card(Rect b, float r, float border, Color edge, Color top, Color bottom)
{
    RoundRect(b, r, edge, Bright(edge, 0.85f));
    RoundRect(Inset(b, border), r - border, top, bottom);
}


static void Fill(Rect b, Color c)
{
    glDisable(GL_TEXTURE_2D);
    glColor4f(c.r, c.g, c.b, c.a);
    glBegin(GL_QUADS);
    glVertex2f(b.x0, b.y0);
    glVertex2f(b.x1, b.y0);
    glVertex2f(b.x1, b.y1);
    glVertex2f(b.x0, b.y1);
    glEnd();
    glEnable(GL_TEXTURE_2D);
}

static void Disc(float x, float y, float radius, Color c)
{
    RoundRect(R(x - radius, y - radius, x + radius, y + radius), radius, c, c);
}

static void Image(GLuint texture, Rect b, float alpha)
{
    glBindTexture(GL_TEXTURE_2D, texture);
    glColor4f(1, 1, 1, alpha);
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0); glVertex2f(b.x0, b.y0);
    glTexCoord2f(1, 0); glVertex2f(b.x1, b.y0);
    glTexCoord2f(1, 1); glVertex2f(b.x1, b.y1);
    glTexCoord2f(0, 1); glVertex2f(b.x0, b.y1);
    glEnd();
}

/// The dialogs' wood at any size: the border keeps its width, the middle stretches.
static void Wood(Rect b, float alpha)
{
    float bx = 14, by = 14, u, v;
    float xs[4], ys[4], us[4], vs[4];
    int i, j;

    if (gFS.wood == 0) {
        Color c = { 0.25f, 0.13f, 0.07f, alpha };
        RoundRect(b, 10, c, c);
        return;
    }
    u = bx / gFS.woodW;
    v = by / gFS.woodH;
    xs[0] = b.x0; xs[1] = b.x0 + bx; xs[2] = b.x1 - bx; xs[3] = b.x1;
    ys[0] = b.y0; ys[1] = b.y0 + by; ys[2] = b.y1 - by; ys[3] = b.y1;
    us[0] = 0; us[1] = u; us[2] = 1 - u; us[3] = 1;
    vs[0] = 0; vs[1] = v; vs[2] = 1 - v; vs[3] = 1;
    glBindTexture(GL_TEXTURE_2D, gFS.wood);
    glColor4f(1, 1, 1, alpha);
    glBegin(GL_QUADS);
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++) {
            glTexCoord2f(us[j], vs[i]);         glVertex2f(xs[j], ys[i]);
            glTexCoord2f(us[j + 1], vs[i]);     glVertex2f(xs[j + 1], ys[i]);
            glTexCoord2f(us[j + 1], vs[i + 1]); glVertex2f(xs[j + 1], ys[i + 1]);
            glTexCoord2f(us[j], vs[i + 1]);     glVertex2f(xs[j], ys[i + 1]);
        }
    glEnd();
}

static float Big(float size)
{
    if (!gExtras.largeText || size >= 20)
        return size;
    return size * 1.3f > 20 ? 20 : size * 1.3f;
}

static float TextWidth(MMFont *font, float size, const char *text)
{
    int face = (int)(Big(size) * gScale + 0.5f);

    if (font == NULL || text == NULL || !text[0])
        return 0;
    if (face < 6)
        face = 6;
    MMFontFaceSize(font, face);
    return MMFontRenderWidth(font, text) * Big(size) / (float)face;
}

/// Text with its baseline at y: justify 0 left, 1 centered, 2 right; a soft shadow under it
/// when shadow > 0. Shrinks to fit maxWidth (0: no limit). Returns its width.
static float TextAt(MMFont *font, float size, const char *text, float x, float y, int justify, Color c,
                    float shadow, float maxWidth)
{
    int face;
    float unit, width;

    if (font == NULL || text == NULL || !text[0] || c.a <= 0)
        return 0;
    size = Big(size);
    width = TextWidth(font, size, text);
    if (maxWidth > 0 && width > maxWidth) {
        size *= maxWidth / width;
        width = maxWidth;
    }
    face = (int)(size * gScale + 0.5f);
    if (face < 6)
        face = 6;
    unit = size / (float)face;
    MMFontFaceSize(font, face);
    if (justify == 1)
        x -= width / 2;
    else if (justify == 2)
        x -= width;
    if (shadow > 0) {
        glColor4f(0, 0, 0, c.a * shadow);
        MMFontRender(font, text, x + size * 0.05f, y + size * 0.07f, unit);
    }
    glColor4f(c.r, c.g, c.b, c.a);
    MMFontRender(font, text, x, y, unit);
    return width;
}

static float Text(float size, const char *text, float x, float y, int justify, Color c)
{
    return TextAt(gFS.font, size, text, x, y, justify, c, 0, 0);
}

/// Wrapped into lines no wider than width, centered on x; returns the y after the last line.
static float Paragraph(float size, const char *text, float x, float y, float width, float lineHeight, Color c)
{
    char line[300], trial[300], word[120];
    const char *p = text;

    line[0] = 0;
    while (*p) {
        int n = 0;
        while (*p == ' ')
            p++;
        while (*p && *p != ' ' && n < (int)sizeof(word) - 1)
            word[n++] = *p++;
        word[n] = 0;
        if (n == 0)
            break;
        snprintf(trial, sizeof(trial), "%s%s%s", line, line[0] ? " " : "", word);
        if (line[0] && TextWidth(gFS.font, size, trial) > width) {
            TextAt(gFS.font, size, line, x, y, 1, c, 0, 0);
            y += lineHeight;
            snprintf(line, sizeof(line), "%s", word);
        } else {
            snprintf(line, sizeof(line), "%s", trial);
        }
    }
    if (line[0]) {
        TextAt(gFS.font, size, line, x, y, 1, c, 0, 0);
        y += lineHeight;
    }
    return y;
}

// ---------------------------------------------------------------------------
// Targets: what can be clicked or chosen (made while drawing, used by the input next frame)

static void AddTarget(int id, Rect r, Boolean enabled)
{
    if (gFS.numTargets < kMaxTargets) {
        gFS.targets[gFS.numTargets].id = id;
        gFS.targets[gFS.numTargets].r = r;
        gFS.targets[gFS.numTargets].enabled = enabled;
        gFS.numTargets++;
    }
}

static const Target *FindTarget(int id)
{
    int i;
    for (i = 0; i < gFS.numTargets; i++)
        if (gFS.targets[i].id == id)
            return &gFS.targets[i];
    return NULL;
}

/// Lit: under the mouse, or chosen with the keys or a controller.
static Boolean Lit(int id)
{
    return (gFS.pointer && gFS.hover == id) || (!gFS.pointer && gFS.focus == id);
}

static Boolean Focused(int id)
{
    return !gFS.pointer && gFS.focus == id;
}

static const Color kGold = RGB(0xf2cd6a), kGoldDark = RGB(0xa8782a), kInk = RGB(0x3a2714),
                   kInkSoft = RGB(0x7a6046), kWhite = RGB(0xffffff), kParchTop = RGB(0xfbf2da),
                   kParchBottom = RGB(0xead7a8), kNightTop = RGB(0x2e1c45), kNightBottom = RGB(0x150b22),
                   kOnline = RGB(0x46c84a), kHosting = RGB(0xff9a1f), kOffline = RGB(0xa9a199),
                   kLilac = RGB(0xc9b8e8);

/// What the keys or a controller have chosen: a pulsing gold ring and glow behind it (drawn
/// first; a glow alone is lost on the parchment).
static void FocusRing(Rect b, float r, float alpha)
{
    float pulse = Pulse(5);
    Rect ring = Inset(b, -5 - pulse * 1.5f);

    Glow(ring, 12, Alpha(kGoldDark, alpha * (0.45f + 0.35f * pulse)));
    RoundRect(ring, r + 5, Alpha(Bright(kGold, 1.08f), alpha), Alpha(kGoldDark, alpha));
}

/// The glossy buttons of the era: a gradient, a darker lip under it, a shine on top.
static void Button(int id, Rect b, const char *label, int style, Boolean enabled, float alpha, float textSize)
{
    static const Uint32 tops[] = { 0x7fd84a, 0x55a8ef, 0xffb43c, 0xd7d0c4, 0xf06a5a, 0xf6d675 };
    static const Uint32 bottoms[] = { 0x3f9b1f, 0x2668c4, 0xe07410, 0xa49b8e, 0xc0352a, 0xc99a2e };
    Color top = Hex(tops[style]), bottom = Hex(bottoms[style]), lip, shine = { 1, 1, 1, 0.35f };
    Boolean lit = enabled && Lit(id), down = lit && gFS.pointer && gFS.mouseWasDown;
    float r = SDL_min(12.0f, (b.y1 - b.y0) / 2), press = down ? 2 : 0;
    Rect body = Offset(R(b.x0, b.y0, b.x1, b.y1 - 4), 0, press);

    AddTarget(id, b, enabled);
    if (!enabled) {
        top = Mix(top, Hex(0xb9b2a6), 0.7f);
        bottom = Mix(bottom, Hex(0x8d867b), 0.7f);
    } else if (lit) {
        top = Bright(top, 1.12f);
        bottom = Bright(bottom, 1.12f);
    }
    lip = Bright(bottom, 0.62f);
    if (Focused(id))
        FocusRing(R(b.x0, b.y0 + press, b.x1, b.y1), r, alpha);
    Shadow(b, 5, alpha * 0.35f);
    RoundRect(R(b.x0, b.y0 + 4, b.x1, b.y1), r, Alpha(lip, alpha), Alpha(lip, alpha));
    RoundRect(body, r, Alpha(Bright(top, 1.05f), alpha), Alpha(bottom, alpha));
    RoundRect(R(body.x0 + 3, body.y0 + 2, body.x1 - 3, body.y0 + (body.y1 - body.y0) * 0.5f), r - 2,
              Alpha(shine, alpha * (enabled ? 1 : 0.5f)), Alpha(shine, alpha * 0.12f));
    TextAt(gFS.font, textSize, label, (b.x0 + b.x1) / 2, (body.y0 + body.y1) / 2 + textSize * 0.36f, 1,
           Alpha(enabled ? kWhite : Hex(0xf2efe9), alpha), enabled ? 0.55f : 0.2f, b.x1 - b.x0 - 16);
}

/// A round "x" (close, remove).
static void CloseButton(int id, float x, float y, float radius, float alpha, Boolean subtle)
{
    Boolean lit = Lit(id);
    Color edge = lit ? kGold : Hex(0xd8b45a), fill = lit ? Hex(0xc0392b) : Hex(0x5a2d2d);
    float a = alpha * (subtle && !lit && !Focused(id) ? 0.45f : 1.0f);
    Rect b = R(x - radius, y - radius, x + radius, y + radius);

    AddTarget(id, Inset(b, -4), true);
    if (Focused(id))
        FocusRing(b, radius, alpha);
    Shadow(b, 4, a * 0.4f);
    Disc(x, y, radius, Alpha(edge, a));
    Disc(x, y, radius - 2.5f, Alpha(fill, a));
    glPushMatrix();
    glTranslatef(x, y, 0);
    glRotatef(45, 0, 0, 1);
    Fill(R(-radius * 0.5f, -1.6f, radius * 0.5f, 1.6f), Alpha(kWhite, a));
    Fill(R(-1.6f, -radius * 0.5f, 1.6f, radius * 0.5f), Alpha(kWhite, a));
    glPopMatrix();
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
    glBindTexture(GL_TEXTURE_2D, gFS.star);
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
    TextAt(gFS.font, size * (level >= 100 ? 0.27f : 0.34f), text, 0, size * 0.14f, 1, Alpha(kWhite, alpha), 0.7f, 0);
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

static const Rect kPanel = { 80, 58, 1200, 902 };
static const Rect kBody = { 102, 80, 1178, 880 };

static void DrawFrame(const char *title, float alpha)
{
    Rect titleBar;
    float tw, y = 148;

    Shadow(kPanel, 26, alpha * 0.6f);
    Wood(kPanel, alpha);
    Card(kBody, 16, 2.5f, Alpha(Hex(0xc99a3e), alpha), Alpha(kNightTop, alpha), Alpha(kNightBottom, alpha));
        // stars in the sky (fixed places, twinkling)
    {
        static const float stars[][2] = { { 160, 120 }, { 240, 98 }, { 330, 140 }, { 950, 104 }, { 1040, 136 },
                                           { 1110, 100 }, { 420, 104 }, { 860, 142 }, { 190, 160 }, { 1000, 160 } };
        size_t i;
        for (i = 0; i < SDL_arraysize(stars); i++) {
            float tw2 = 0.35f + 0.65f * Pulse(1.3f + i * 0.37f);
            Disc(stars[i][0], stars[i][1], 1.6f + (i % 3) * 0.5f, Alpha(Hex(0xfff3c4), alpha * tw2 * 0.8f));
        }
    }
        // the moon
    Glow(R(1046, 86, 1086, 126), 26, Alpha(Hex(0xfff0b0), alpha * 0.18f));
    Disc(1066, 106, 18, Alpha(Hex(0xfff3cf), alpha * 0.95f));
    Disc(1074, 100, 16, Alpha(kNightTop, alpha));
        // the title, lettered in gold between two flourishes
    tw = TextWidth(gFS.titleFont, 50, title);
    titleBar = R(640 - tw / 2 - 60, y - 8, 640 + tw / 2 + 60, y - 6);
    Fill(R(titleBar.x0 - 110, y - 18, titleBar.x0, y - 16), Alpha(kGoldDark, alpha * 0.9f));
    Fill(R(titleBar.x1, y - 18, titleBar.x1 + 110, y - 16), Alpha(kGoldDark, alpha * 0.9f));
    Disc(titleBar.x0 - 116, y - 17, 4, Alpha(kGold, alpha));
    Disc(titleBar.x1 + 116, y - 17, 4, Alpha(kGold, alpha));
    TextAt(gFS.titleFont, 50, title, 640, y, 1, Alpha(kGold, alpha), 0.85f, 0);
}

static void DrawFooter(const char *pc, const char *pad, float alpha)
{
#ifdef MM_PS3
    (void)pc;
    TextAt(gFS.font, 15, pad, 640, 868, 1, Alpha(kLilac, alpha * 0.85f), 0, 1000);
#else
    TextAt(gFS.font, 15, gControllerHidesCursor ? pad : pc, 640, 868, 1, Alpha(kLilac, alpha * 0.85f), 0, 1000);
#endif
}

/// A small text link (centred on x), underlined when lit.
static void Link(int id, float x, float y, const char *label, Color litColor, float alpha)
{
    float w = TextWidth(gFS.font, 14, label);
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
    TextAt(gFS.titleFont, 26, "My Profile", 285, 232, 1, Alpha(kInk, alpha), 0, 0);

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
    TextAt(gFS.font, 11, "LEVEL", 370, 310, 1, Alpha(Hex(0xf3d27a), alpha), 0, 0);
    LevelStar(370, 262, 66, PlayerLevel(s), alpha);

    SWCopyPascalStringToCString((ConstStringPtr)gCurrentPlayerName, name);
    TextAt(gFS.font, 28, name[0] ? name : "Player", 285, 488, 1, Alpha(kInk, alpha), 0, 290);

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
        TextAt(gFS.font, 22, myID, 166, 686, 0, Alpha(kInk, alpha), 0, 186);
#ifndef MM_PS3
        Button(kIDCopyCode, R(354, 650, 414, 690), "Copy", kStyleBlue, true, alpha, 14);
#endif
    }
    Button(kIDChangePicture, R(160, 720, 410, 776), PictureIsOwnPicture(myID) ? "Change Picture" : "Add a Picture",
           kStyleGreen, true, alpha, 20);
    if (PictureIsOwnPicture(myID)) {
        Link(kIDRemovePicture, 215, 809, "Remove picture", Hex(0xb03a2e), alpha);
        Link(kIDUseOldCode, 355, 809, "Moved computers?", Hex(0x5a3a8e), alpha);
    } else {
        Link(kIDUseOldCode, 285, 809, "Moved from another computer?", Hex(0x5a3a8e), alpha);
        if (PicturesUploadError()[0])
            TextAt(gFS.font, 12, PicturesUploadError(), 285, 834, 1, Alpha(Hex(0xb03a2e), alpha), 0, 280);
    }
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
    TextAt(gFS.font, 18, label, (b.x0 + b.x1) / 2, b.y1 - 14, 1, Alpha(active ? kInk : (lit ? kWhite : kLilac), alpha),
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
        TextAt(gFS.font, 11, "PLAYING NOW", (ribbon.x0 + ribbon.x1) / 2, ribbon.y1 - 5, 1, Alpha(kWhite, alpha), 0, 70);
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
    TextAt(gFS.font, 18, q->name[0] ? q->name : q->id, (b.x0 + b.x1) / 2, b.y0 + 152, 1, Alpha(kInk, alpha), 0,
           b.x1 - b.x0 - 18);
    TextAt(gFS.font, 13, status, (b.x0 + b.x1) / 2, b.y0 + 172, 1, Alpha(Bright(statusColor, 0.85f), alpha), 0,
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
                TextAt(gFS.font, 12, q->id, (b.x0 + b.x1) / 2, button.y1 - 12, 1, Alpha(kInkSoft, alpha * 0.8f), 0,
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
    TextAt(gFS.font, 18, "Add a Friend", cx, b.y0 + 146, 1, Alpha(kInk, alpha), 0, b.x1 - b.x0 - 16);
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
    if (OnlineFailed())
        TextAt(gFS.font, 13, OnlineError()[0] ? OnlineError() : "Can't reach the lobby.", 1136, 820, 2,
               Alpha(Hex(0xb03a2e), alpha), 0, pages > 1 ? 220 : 640);
    DrawFooter("Click a button  -  Esc closes",
#ifdef MM_PS3
               "Cross: choose    Circle: back    Triangle: tab    Square: picture    L1/R1: pages",
#else
               "A: choose    B: back    Y: tab    X: picture    LB/RB: pages",
#endif
               alpha);
}

static void DrawConfirm(float alpha)
{
    const Person *q = &gFS.people[gFS.confirmIndex];
    Rect card = R(400, 360, 880, 590);
    char text[160];
    float t = EaseOut(Since(gFS.confirmAt) / 0.2f);

    Fill(R(0, 0, 1280, 960), Alpha(Hex(0x000000), alpha * 0.45f * t));
    card = Offset(card, 0, (1 - t) * 20);
    Shadow(card, 22, alpha * t * 0.7f);
    Card(card, 18, 3, Alpha(Hex(0xc99a3e), alpha * t), Alpha(kParchTop, alpha * t), Alpha(kParchBottom, alpha * t));
    Portrait(q->id, R(430, 400, 510, 480), alpha * t, 0, 0);
    snprintf(text, sizeof(text), "Remove %s?", q->name[0] ? q->name : q->id);
    TextAt(gFS.font, 26, text, 535, 430, 0, Alpha(kInk, alpha * t), 0, 320);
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
        TextAt(gFS.font, 15, gFS.problem, 124, 812, 0, Alpha(Hex(0xff8a7a), alpha), 0, 400);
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
    TextAt(gFS.font, 18, name[0] ? name : "Player", 958, 384, 1, Alpha(kInk, alpha), 0, 150);
    TextAt(gFS.font, 13, "Online now", 958, 404, 1, Alpha(Bright(kOnline, 0.85f), alpha), 0, 0);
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

/// The pointer goes over everything (its layer was drawn before this).
static void DrawCursorOnTop(void)
{
    SpritePtr spriteP;

    if (!gCustomCursorSpriteLayerP->layerIsVisible)
        return;
    for (spriteP = SWGetNextSprite(gCustomCursorSpriteLayerP, NULL); spriteP != NULL;
         spriteP = SWGetNextSprite(gCustomCursorSpriteLayerP, spriteP))
        if (spriteP->isVisible)
            spriteP->frameDrawProc(spriteP, spriteP->curFrameP, spriteP->drawData->horizLoc, spriteP->drawData->vertLoc);
}

static void FriendsPostDraw(SpriteWorldPtr w)
{
    float alpha = EaseOut(Since(gFS.openedAt) / 0.25f), toastT;

    if (gFS.savedPostDraw != NULL)
        gFS.savedPostDraw(w);
    if (w != gSpriteWorldP || !gFS.active)
        return;
    BeginDesign(w);
    gFS.numTargets = 0;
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
            if (gFS.confirmIndex >= 0 && gFS.confirmIndex < gFS.numPeople) {
                gFS.numTargets = 0;     // (only the question's buttons)
                DrawConfirm(alpha);
            }
            break;
    }
    glPopMatrix();
        // the latest news, dropping in from the top
    toastT = Since(gFS.toastAt);
    if (gFS.toast[0] && toastT < 3.2f) {
        float drop = EaseOut(toastT / 0.3f) * (toastT > 2.8f ? 1 - (toastT - 2.8f) / 0.4f : 1);
        float tw = TextWidth(gFS.font, 19, gFS.toast) + 70;
        Rect pill = R(640 - tw / 2, -50 + drop * 76, 640 + tw / 2, -50 + drop * 76 + 46);
        Shadow(pill, 10, 0.5f * drop);
        Card(pill, 23, 2, Alpha(kGold, drop), Alpha(Hex(0x3a2557), drop), Alpha(Hex(0x1e1230), drop));
        Disc(pill.x0 + 24, (pill.y0 + pill.y1) / 2, 7, Alpha(kOnline, drop));
        TextAt(gFS.font, 19, gFS.toast, pill.x0 + 40, pill.y1 - 16, 0, Alpha(kWhite, drop), 0.5f, 0);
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
    gFS.focus = 0;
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
        if (id == kIDConfirmYes) {
            snprintf(text, sizeof(text), "%s is no longer a friend", gFS.people[gFS.confirmIndex].name);
            OnlineRemoveFriend(gFS.people[gFS.confirmIndex].id);
            Toast(text);
        }
        gFS.confirmIndex = -1;
        gFS.focus = 0;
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
                gFS.focus = kIDConfirmNo;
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
                    Toast("Done! For your team saves, copy the Multiplayer Saves folder too");
                    OnlineDisconnect();         // (the lobby hears the new code)
                    OnlineBrowse(true);
                }
            }
            break;
        }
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
    const Target *from = FindTarget(gFS.focus);
    float fx, fy, best = 1e9f;
    int i, found = 0;

    if (from == NULL) {
        for (i = 0; i < gFS.numTargets; i++)
            if (gFS.targets[i].enabled && gFS.targets[i].id != kIDCropArea && gFS.targets[i].id != kIDSlider)
                return gFS.targets[i].id;
        return 0;
    }
    fx = (from->r.x0 + from->r.x1) / 2;
    fy = (from->r.y0 + from->r.y1) / 2;
    for (i = 0; i < gFS.numTargets; i++) {
        const Target *t = &gFS.targets[i];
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
    moved = !gControllerHidesCursor && (mouse.h != gFS.mouse.h || mouse.v != gFS.mouse.v);
    clicked = down && !gFS.mouseWasDown && !gControllerHidesCursor;
    released = !down && gFS.mouseWasDown;
    if (moved || clicked)
        gFS.pointer = true;
    if (presses != 0 || gControllerHidesCursor)
        gFS.pointer = false;

    gFS.hover = 0;
    for (i = gFS.numTargets - 1; i >= 0; i--)
        if (gFS.targets[i].enabled && Inside(gFS.targets[i].r, mouse.h, mouse.v)) {
            gFS.hover = gFS.targets[i].id;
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
        if (clicked && gFS.hover == kIDCropArea) {
            if (ix < gFS.cropL || ix > gFS.cropL + gFS.cropS || iy < gFS.cropT || iy > gFS.cropT + gFS.cropS) {
                gFS.cropL = ix - gFS.cropS / 2;     // (a click outside: the square comes there)
                gFS.cropT = iy - gFS.cropS / 2;
                ClampCrop();
            }
            gFS.dragging = true;
            gFS.dragDX = ix - gFS.cropL;
            gFS.dragDY = iy - gFS.cropT;
        } else if (clicked && gFS.hover == kIDSlider) {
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
            if (presses & kPadAccept && !gFS.pointer)
                Activate(kIDSave);
            else if (presses & kPadBack)
                Activate(kIDBack);
        }
    }

    if (clicked && gFS.hover != 0 && gFS.hover != kIDCropArea && gFS.hover != kIDSlider) {
        const Target *t = FindTarget(gFS.hover);
        if (t != NULL && t->enabled)
            gFS.focus = gFS.hover;
    }
    if (released && gFS.hover != 0 && gFS.hover == gFS.focus && gFS.pointer && gFS.hover != kIDCropArea &&
        gFS.hover != kIDSlider) {
        gFS.mouseWasDown = down;
        gFS.mouse = mouse;
        Activate(gFS.hover);
        return;
    }
    gFS.mouseWasDown = down;
    gFS.mouse = mouse;
    if (gFS.page == kPageCrop)
        return;

        // keys and controllers: move by direction, choose, go back
    if (presses & (kPadUp | kPadDown | kPadLeft | kPadRight)) {
        next = Neighbour(presses & kPadLeft ? -1 : presses & kPadRight ? 1 : 0,
                         presses & kPadUp ? -1 : presses & kPadDown ? 1 : 0);
        if (next != 0) {
            gFS.focus = next;
            MMPlaySound(0x0b, 8, 1);
        }
    }
    if (presses & kPadAccept) {
        const Target *t = FindTarget(gFS.focus);
        if (t == NULL)
            gFS.focus = Neighbour(1, 0);
        else if (t->enabled)
            Activate(gFS.focus);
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
                gFS.pointer = true;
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
    memset(gFS.targets, 0, sizeof(gFS.targets));
    gFS.active = true;
    gFS.canJoin = canJoin;
    gFS.wantJoin = false;
    gFS.confirmIndex = -1;
    gFS.toast[0] = 0;
    gFS.problem[0] = 0;
    gFS.tab = kTabFriends;
    gFS.gridPage = 0;
    gFS.openedAt = SDL_GetTicks();
    gFS.pointer = !gControllerHidesCursor;
    gFS.mouseWasDown = true;        // (the click that opened this isn't one here)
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
