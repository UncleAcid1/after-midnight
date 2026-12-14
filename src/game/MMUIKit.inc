/*
 * MMUIKit.inc — the drawing kit of the screens added by this version (Players & Friends, the
 * mansion chooser): parchment cards, glossy buttons, soft shadows, text in the game's fonts,
 * and the targets the mouse, keys and controllers choose between. Drawn with OpenGL in design
 * coordinates (1280x960), over whatever screen is showing.
 *
 * Included by each screen's .c file: everything here is static (each screen has its own copy
 * and its own state, gUI), so nothing clashes with the game's other names.
 */

#define kUIMaxTargets   96

typedef struct Color { float r, g, b, a; } Color;
#define RGB(hex)    { ((hex) >> 16 & 0xff) / 255.0f, ((hex) >> 8 & 0xff) / 255.0f, ((hex) & 0xff) / 255.0f, 1.0f }

typedef struct Rect { float x0, y0, x1, y1; } Rect;

typedef struct Target {
    int     id;
    Rect    r;
    Boolean enabled;
} Target;

enum { kStyleGreen, kStyleBlue, kStyleOrange, kStyleGray, kStyleRed, kStyleGold };

static struct {
        // fonts and generated textures
    MMFont      *titleFont, *font;
    GLuint      wood, disc, shadow, star;
    int         woodW, woodH;

        // input: what can be chosen (made while drawing, used by the input next frame)
    Target      targets[kUIMaxTargets];
    int         numTargets;
    int         focus, hover;           ///< target ids (0 none)
    Boolean     pointer, mouseWasDown;  ///< pointer: the mouse leads (else the keys or a controller)
    SWPoint     mouse;
} gUI;

static float gScale = 1.0f;
static const float kPi = 3.14159265f;

// ---------------------------------------------------------------------------
// Little things

static inline float Clamp(float v, float lo, float hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static inline float EaseOut(float t)
{
    t = Clamp(t, 0, 1);
    return 1 - (1 - t) * (1 - t) * (1 - t);
}

static inline float Since(Uint32 at)
{
    return (float)(SDL_GetTicks() - at) / 1000.0f;
}

static inline float Pulse(float speed)
{
    return 0.5f + 0.5f * sinf((float)SDL_GetTicks() / 1000.0f * speed);
}

static inline Rect R(float x0, float y0, float x1, float y1)
{
    Rect r;
    r.x0 = x0; r.y0 = y0; r.x1 = x1; r.y1 = y1;
    return r;
}

static inline Rect Inset(Rect r, float d)
{
    return R(r.x0 + d, r.y0 + d, r.x1 - d, r.y1 - d);
}

static inline Rect Offset(Rect r, float dx, float dy)
{
    return R(r.x0 + dx, r.y0 + dy, r.x1 + dx, r.y1 + dy);
}

static inline Boolean Inside(Rect r, float x, float y)
{
    return x >= r.x0 && x < r.x1 && y >= r.y0 && y < r.y1;
}

static inline Color Mix(Color a, Color b, float t)
{
    Color c;
    c.r = a.r + (b.r - a.r) * t;
    c.g = a.g + (b.g - a.g) * t;
    c.b = a.b + (b.b - a.b) * t;
    c.a = a.a + (b.a - a.a) * t;
    return c;
}

static inline Color Bright(Color c, float f)
{
    c.r = Clamp(c.r * f, 0, 1);
    c.g = Clamp(c.g * f, 0, 1);
    c.b = Clamp(c.b * f, 0, 1);
    return c;
}

static inline Color Alpha(Color c, float a)
{
    c.a *= a;
    return c;
}

static inline Color Hex(Uint32 hex)
{
    Color c = RGB(hex);
    return c;
}
// ---------------------------------------------------------------------------
// Drawing kit

/// Where the screen (1280x960 design units) goes, in the world's drawing units: scale and offset.
/// On the menus the world is the whole window and its design scale is the screen's. During a game
/// (from split screen's pause menu, say) the world is the game's 640x480 below the score bar: the
/// screen is fitted into what shows of it, centred.
static inline void DesignTransform(SpriteWorldPtr w, float *sx, float *sy, float *ox, float *oy)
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
static inline Boolean DesignMouse(SpriteWorldPtr w, SWPoint *mouse)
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

static inline void BeginDesign(SpriteWorldPtr w)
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

/// Only what falls inside r (design units) is drawn until UIUnclip.
static inline void UIClip(SpriteWorldPtr w, Rect r)
{
    float sx, sy, ox, oy, kx, ky;
    int drawW, drawH, x0, y0, x1, y1;

    DesignTransform(w, &sx, &sy, &ox, &oy);
    SWGetWorldDrawableSize(w, &drawW, &drawH);
    kx = (float)w->viewportWidth / (float)(drawW > 0 ? drawW : 1);
    ky = (float)w->viewportHeight / (float)(drawH > 0 ? drawH : 1);
    x0 = w->viewportX + (int)lroundf((ox + r.x0 * sx) * kx);
    x1 = w->viewportX + (int)lroundf((ox + r.x1 * sx) * kx);
    y0 = w->viewportY + w->viewportHeight - (int)lroundf((oy + r.y1 * sy) * ky);
    y1 = w->viewportY + w->viewportHeight - (int)lroundf((oy + r.y0 * sy) * ky);
    glScissor(x0, y0, x1 - x0, y1 - y0);
    glEnable(GL_SCISSOR_TEST);
}

static inline void UIUnclip(void)
{
    glDisable(GL_SCISSOR_TEST);
}

static inline void EndDesign(void)
{
    glPopMatrix();
}

static inline GLuint LoadTextureFile(const char *path, int *w, int *h)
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
static inline void MakeKit(void)
{
    static Uint8 pixels[128 * 128 * 4];
    char path[1100];
    int x, y, sx, sy, k;

    if (gUI.titleFont == NULL)
        gUI.titleFont = MMFontLoad(GetFontsFolderPath("BlackChancery.TTF"));
    if (gUI.font == NULL)
        gUI.font = MMFontLoad(GetFontsFolderPath("Action Man.ttf"));
    if (gUI.wood == 0) {
        snprintf(path, sizeof(path), "%scustom dialog.png", GetScreensFolderPath());
        gUI.wood = LoadTextureFile(path, &gUI.woodW, &gUI.woodH);
    }
    if (gUI.disc != 0)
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
            gUI.disc = PictureMakeTexture(pixels, 128, 128);
        else if (k == 1)
            gUI.shadow = PictureMakeTexture(pixels, 128, 128);
        else
            gUI.star = PictureMakeTexture(pixels, 128, 128);
    }
}

/// Colour for a point at y between the top and bottom colours.
static inline void VertexColor(Color top, Color bottom, float y0, float y1, float y)
{
    Color c = Mix(top, bottom, y1 > y0 ? Clamp((y - y0) / (y1 - y0), 0, 1) : 0);
    glColor4f(c.r, c.g, c.b, c.a);
}

/// A rounded rectangle from a round texture, nine pieces (corners of radius r), shaded from
/// top to bottom.
static inline void NineSlice(GLuint texture, Rect b, float r, Color top, Color bottom)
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

static inline void RoundRect(Rect b, float r, Color top, Color bottom)
{
    NineSlice(gUI.disc, b, r, top, bottom);
}

/// A soft shadow under a rounded rectangle (spread: how far it blurs out).
static inline void Shadow(Rect b, float spread, float alpha)
{
    Color c = { 0, 0, 0, alpha };
    NineSlice(gUI.shadow, R(b.x0 - spread, b.y0 - spread * 0.6f, b.x1 + spread, b.y1 + spread * 1.4f), spread * 2, c, c);
}

/// A glow around something (gold, for what has the focus).
static inline void Glow(Rect b, float spread, Color c)
{
    NineSlice(gUI.shadow, R(b.x0 - spread, b.y0 - spread, b.x1 + spread, b.y1 + spread), spread * 2, c, c);
}

/// A rounded rectangle with a border (outer colour, then the fill inside it).
static inline void Card(Rect b, float r, float border, Color edge, Color top, Color bottom)
{
    RoundRect(b, r, edge, Bright(edge, 0.85f));
    RoundRect(Inset(b, border), r - border, top, bottom);
}


static inline void Fill(Rect b, Color c)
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

static inline void Disc(float x, float y, float radius, Color c)
{
    RoundRect(R(x - radius, y - radius, x + radius, y + radius), radius, c, c);
}

static inline void Image(GLuint texture, Rect b, float alpha)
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
static inline void Wood(Rect b, float alpha)
{
    float bx = 14, by = 14, u, v;
    float xs[4], ys[4], us[4], vs[4];
    int i, j;

    if (gUI.wood == 0) {
        Color c = { 0.25f, 0.13f, 0.07f, alpha };
        RoundRect(b, 10, c, c);
        return;
    }
    u = bx / gUI.woodW;
    v = by / gUI.woodH;
    xs[0] = b.x0; xs[1] = b.x0 + bx; xs[2] = b.x1 - bx; xs[3] = b.x1;
    ys[0] = b.y0; ys[1] = b.y0 + by; ys[2] = b.y1 - by; ys[3] = b.y1;
    us[0] = 0; us[1] = u; us[2] = 1 - u; us[3] = 1;
    vs[0] = 0; vs[1] = v; vs[2] = 1 - v; vs[3] = 1;
    glBindTexture(GL_TEXTURE_2D, gUI.wood);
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

static inline float Big(float size)
{
    if (!gExtras.largeText || size >= 20)
        return size;
    return size * 1.3f > 20 ? 20 : size * 1.3f;
}

static inline float TextWidth(MMFont *font, float size, const char *text)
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
static inline float TextAt(MMFont *font, float size, const char *text, float x, float y, int justify, Color c,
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

static inline float Text(float size, const char *text, float x, float y, int justify, Color c)
{
    return TextAt(gUI.font, size, text, x, y, justify, c, 0, 0);
}

/// Wrapped into lines no wider than width, centered on x; returns the y after the last line.
static inline float Paragraph(float size, const char *text, float x, float y, float width, float lineHeight, Color c)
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
        if (line[0] && TextWidth(gUI.font, size, trial) > width) {
            TextAt(gUI.font, size, line, x, y, 1, c, 0, 0);
            y += lineHeight;
            snprintf(line, sizeof(line), "%s", word);
        } else {
            snprintf(line, sizeof(line), "%s", trial);
        }
    }
    if (line[0]) {
        TextAt(gUI.font, size, line, x, y, 1, c, 0, 0);
        y += lineHeight;
    }
    return y;
}

// ---------------------------------------------------------------------------
// Targets: what can be clicked or chosen (made while drawing, used by the input next frame)

static inline void AddTarget(int id, Rect r, Boolean enabled)
{
    if (gUI.numTargets < kUIMaxTargets) {
        gUI.targets[gUI.numTargets].id = id;
        gUI.targets[gUI.numTargets].r = r;
        gUI.targets[gUI.numTargets].enabled = enabled;
        gUI.numTargets++;
    }
}

static const Target *FindTarget(int id)
{
    int i;
    for (i = 0; i < gUI.numTargets; i++)
        if (gUI.targets[i].id == id)
            return &gUI.targets[i];
    return NULL;
}

/// Lit: under the mouse, or chosen with the keys or a controller.
static inline Boolean Lit(int id)
{
    return (gUI.pointer && gUI.hover == id) || (!gUI.pointer && gUI.focus == id);
}

static inline Boolean Focused(int id)
{
    return !gUI.pointer && gUI.focus == id;
}

static const Color kGold = RGB(0xf2cd6a), kGoldDark = RGB(0xa8782a), kInk = RGB(0x3a2714),
                   kInkSoft = RGB(0x7a6046), kWhite = RGB(0xffffff), kParchTop = RGB(0xfbf2da),
                   kParchBottom = RGB(0xead7a8), kNightTop = RGB(0x2e1c45), kNightBottom = RGB(0x150b22),
                   kOnline = RGB(0x46c84a), kHosting = RGB(0xff9a1f), kOffline = RGB(0xa9a199),
                   kLilac = RGB(0xc9b8e8);

/// What the keys or a controller have chosen: a pulsing gold ring and glow behind it (drawn
/// first; a glow alone is lost on the parchment).
static inline void FocusRing(Rect b, float r, float alpha)
{
    float pulse = Pulse(5);
    Rect ring = Inset(b, -5 - pulse * 1.5f);

    Glow(ring, 12, Alpha(kGoldDark, alpha * (0.45f + 0.35f * pulse)));
    RoundRect(ring, r + 5, Alpha(Bright(kGold, 1.08f), alpha), Alpha(kGoldDark, alpha));
}

/// The glossy buttons of the era: a gradient, a darker lip under it, a shine on top.
static inline void Button(int id, Rect b, const char *label, int style, Boolean enabled, float alpha, float textSize)
{
    static const Uint32 tops[] = { 0x7fd84a, 0x55a8ef, 0xffb43c, 0xd7d0c4, 0xf06a5a, 0xf6d675 };
    static const Uint32 bottoms[] = { 0x3f9b1f, 0x2668c4, 0xe07410, 0xa49b8e, 0xc0352a, 0xc99a2e };
    Color top = Hex(tops[style]), bottom = Hex(bottoms[style]), lip, shine = { 1, 1, 1, 0.35f };
    Boolean lit = enabled && Lit(id), down = lit && gUI.pointer && gUI.mouseWasDown;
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
    TextAt(gUI.font, textSize, label, (b.x0 + b.x1) / 2, (body.y0 + body.y1) / 2 + textSize * 0.36f, 1,
           Alpha(enabled ? kWhite : Hex(0xf2efe9), alpha), enabled ? 0.55f : 0.2f, b.x1 - b.x0 - 16);
}

/// A round "x" (close, remove).
static inline void CloseButton(int id, float x, float y, float radius, float alpha, Boolean subtle)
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

// The window: wood around a night sky, the title in gold

static const Rect kPanel = { 80, 58, 1200, 902 };
static const Rect kBody = { 102, 80, 1178, 880 };

static inline void DrawFrame(const char *title, float alpha)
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
    tw = TextWidth(gUI.titleFont, 50, title);
    titleBar = R(640 - tw / 2 - 60, y - 8, 640 + tw / 2 + 60, y - 6);
    Fill(R(titleBar.x0 - 110, y - 18, titleBar.x0, y - 16), Alpha(kGoldDark, alpha * 0.9f));
    Fill(R(titleBar.x1, y - 18, titleBar.x1 + 110, y - 16), Alpha(kGoldDark, alpha * 0.9f));
    Disc(titleBar.x0 - 116, y - 17, 4, Alpha(kGold, alpha));
    Disc(titleBar.x1 + 116, y - 17, 4, Alpha(kGold, alpha));
    TextAt(gUI.titleFont, 50, title, 640, y, 1, Alpha(kGold, alpha), 0.85f, 0);
}

static inline void DrawFooter(const char *pc, const char *pad, float alpha)
{
#ifdef MM_PS3
    (void)pc;
    TextAt(gUI.font, 15, pad, 640, 868, 1, Alpha(kLilac, alpha * 0.85f), 0, 1000);
#else
    TextAt(gUI.font, 15, gControllerHidesCursor ? pad : pc, 640, 868, 1, Alpha(kLilac, alpha * 0.85f), 0, 1000);
#endif
}

/// The pointer goes over everything (its layer was drawn before this).
static inline void DrawCursorOnTop(void)
{
    SpritePtr spriteP;

    if (!gCustomCursorSpriteLayerP->layerIsVisible)
        return;
    for (spriteP = SWGetNextSprite(gCustomCursorSpriteLayerP, NULL); spriteP != NULL;
         spriteP = SWGetNextSprite(gCustomCursorSpriteLayerP, spriteP))
        if (spriteP->isVisible)
            spriteP->frameDrawProc(spriteP, spriteP->curFrameP, spriteP->drawData->horizLoc, spriteP->drawData->vertLoc);
}
