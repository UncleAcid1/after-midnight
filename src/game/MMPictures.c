/*
 * MMPictures.c — players' pictures, added by this version.
 *
 * Each player (each profile's online ID) can have a 100x100 picture: any photo, cropped on the
 * Players & Friends screen (MMFriendsScreen.c). It is kept as a small JPEG in the Pictures
 * folder next to the profiles, "<ID>.jpg", and goes to the lobby server, which hands it to
 * friends and to the players met in games ("pv" names its version). Without one a player
 * shows as their character, drawn from the game's own sprites.
 *
 *   Pictures/<ID>.jpg      the picture (this computer's players', and others' as last fetched)
 *   Pictures/<ID>.pv       its version on the lobby: "pending" while ours hasn't gone up yet,
 *                          "remove" while ours is to be taken down
 */

#include "MMGame.h"
#include "MMProtos.h"
#include "BlitKernel.h"
#include "stb_image.h"

#define STB_IMAGE_WRITE_STATIC
#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#ifdef __APPLE__
#include <unistd.h>
#endif

#define kMaxLoadedPixels    (24 * 1000 * 1000)  ///< bigger photos are refused (memory)
#define kMaxWorkingSide     1600                ///< a photo is shrunk to this for cropping
#define kMaxPictureBytes    7000                ///< what the lobby takes (it allows a little more)
#define kMaxCached          96
#define kFetchEveryMs       400

// ---------------------------------------------------------------------------
// Files

static const char *PictureFolder(void)
{
    static char folder[1024];

    if (folder[0] == 0) {
        char base[1024];
        snprintf(base, sizeof(base), "%s", GetAppSupportPath(""));
        MMCreateDirectory(base, "Pictures");
        snprintf(folder, sizeof(folder), "%s/Pictures", base);
    }
    return folder;
}

static const char *PicturePath(const char *id, const char *extension)
{
    static char path[1100];
    snprintf(path, sizeof(path), "%s/%s.%s", PictureFolder(), id, extension);
    return path;
}

static Uint8 *ReadWholeFile(const char *path, int *length, int most)
{
    FILE *f = fopen(path, "rb");
    Uint8 *data;
    long size;

    *length = 0;
    if (f == NULL)
        return NULL;
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size <= 0 || size > most || (data = (Uint8 *)malloc((size_t)size)) == NULL) {
        fclose(f);
        return NULL;
    }
    if (fread(data, 1, (size_t)size, f) != (size_t)size) {
        free(data);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *length = (int)size;
    return data;
}

static Boolean WriteWholeFile(const char *path, const void *data, int length)
{
    FILE *f = fopen(path, "wb");
    Boolean ok;

    if (f == NULL)
        return false;
    ok = fwrite(data, 1, (size_t)length, f) == (size_t)length;
    return fclose(f) == 0 && ok;
}

static void ReadVersion(const char *id, char *pv, size_t size)
{
    int length;
    Uint8 *data = ReadWholeFile(PicturePath(id, "pv"), &length, 64);

    pv[0] = 0;
    if (data != NULL) {
        snprintf(pv, size, "%.*s", length, (const char *)data);
        free(data);
    }
}

static void WriteVersion(const char *id, const char *pv)
{
    WriteWholeFile(PicturePath(id, "pv"), pv, (int)strlen(pv));
}

// ---------------------------------------------------------------------------
// Photos: loading (the right way up), turning, cropping

/// A JPEG's EXIF orientation (1 upright ... 8), 1 when it has none: phones keep photos sideways
/// and say how to turn them.
static int ExifOrientation(const Uint8 *d, int n)
{
    int i = 2;

    if (n < 4 || d[0] != 0xff || d[1] != 0xd8)
        return 1;
    while (i + 4 <= n && d[i] == 0xff) {
        int marker = d[i + 1], length = d[i + 2] << 8 | d[i + 3];
        if (marker == 0xda || length < 2)
            break;
        if (marker == 0xe1 && i + 4 + length - 2 <= n && length >= 16 && memcmp(d + i + 4, "Exif\0\0", 6) == 0) {
            const Uint8 *t = d + i + 10;
            int size = length - 8, big = t[0] == 'M', ifd, count, e;
#define U16(p) (big ? ((p)[0] << 8 | (p)[1]) : ((p)[1] << 8 | (p)[0]))
#define U32(p) (big ? ((Uint32)(p)[0] << 24 | (p)[1] << 16 | (p)[2] << 8 | (p)[3]) : \
                      ((Uint32)(p)[3] << 24 | (p)[2] << 16 | (p)[1] << 8 | (p)[0]))
            if (size < 8)
                return 1;
            ifd = (int)U32(t + 4);
            if (ifd < 8 || ifd + 2 > size)
                return 1;
            count = U16(t + ifd);
            for (e = 0; e < count && ifd + 2 + e * 12 + 12 <= size; e++) {
                const Uint8 *entry = t + ifd + 2 + e * 12;
                if (U16(entry) == 0x0112) {
                    int value = U16(entry + 8);
                    return value >= 1 && value <= 8 ? value : 1;
                }
            }
#undef U16
#undef U32
            return 1;
        }
        i += 2 + length;
    }
    return 1;
}

void PictureFree(PictureImage *img)
{
    free(img->rgba);
    img->rgba = NULL;
    img->w = img->h = 0;
}

/// A quarter turn clockwise.
Boolean PictureRotate(PictureImage *img)
{
    Uint8 *out;
    int x, y;

    if (img->rgba == NULL || (out = (Uint8 *)malloc((size_t)img->w * img->h * 4)) == NULL)
        return false;
    for (y = 0; y < img->h; y++)
        for (x = 0; x < img->w; x++)
            memcpy(out + ((size_t)x * img->h + (img->h - 1 - y)) * 4, img->rgba + ((size_t)y * img->w + x) * 4, 4);
    free(img->rgba);
    img->rgba = out;
    x = img->w;
    img->w = img->h;
    img->h = x;
    return true;
}

static void Mirror(PictureImage *img)
{
    int x, y;
    Uint8 t[4];

    for (y = 0; y < img->h; y++)
        for (x = 0; x < img->w / 2; x++) {
            Uint8 *a = img->rgba + ((size_t)y * img->w + x) * 4, *b = img->rgba + ((size_t)y * img->w + img->w - 1 - x) * 4;
            memcpy(t, a, 4);
            memcpy(a, b, 4);
            memcpy(b, t, 4);
        }
}

/// Shrinks so neither side is over most (averaging the pixels each new one covers).
static void ShrinkToFit(PictureImage *img, int most)
{
    int w, h, x, y;
    Uint8 *out;
    float step;

    if (img->w <= most && img->h <= most)
        return;
    step = (float)(img->w > img->h ? img->w : img->h) / (float)most;
    w = (int)(img->w / step);
    h = (int)(img->h / step);
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if ((out = (Uint8 *)malloc((size_t)w * h * 4)) == NULL)
        return;
    for (y = 0; y < h; y++) {
        int y0 = (int)(y * step), y1 = (int)((y + 1) * step);
        if (y1 > img->h) y1 = img->h;
        if (y1 <= y0) y1 = y0 + 1;
        for (x = 0; x < w; x++) {
            int x0 = (int)(x * step), x1 = (int)((x + 1) * step), sx, sy, c;
            Uint32 sum[4] = { 0, 0, 0, 0 }, n = 0;
            if (x1 > img->w) x1 = img->w;
            if (x1 <= x0) x1 = x0 + 1;
            for (sy = y0; sy < y1; sy++)
                for (sx = x0; sx < x1; sx++) {
                    const Uint8 *p = img->rgba + ((size_t)sy * img->w + sx) * 4;
                    for (c = 0; c < 4; c++)
                        sum[c] += p[c];
                    n++;
                }
            for (c = 0; c < 4; c++)
                out[((size_t)y * w + x) * 4 + c] = (Uint8)(sum[c] / n);
        }
    }
    free(img->rgba);
    img->rgba = out;
    img->w = w;
    img->h = h;
}

static Boolean HasExtension(const char *path, const char *extension)
{
    size_t n = strlen(path), e = strlen(extension);
    return n > e && SDL_strcasecmp(path + n - e, extension) == 0;
}

Boolean PictureIsImageFile(const char *name)
{
    if (name[0] == '.')
        return false;       // (the Mac's "._" files beside the real ones on a flash drive)
    return HasExtension(name, ".jpg") || HasExtension(name, ".jpeg") || HasExtension(name, ".png") ||
           HasExtension(name, ".bmp") || HasExtension(name, ".gif") || HasExtension(name, ".tga")
#ifdef __APPLE__
           || HasExtension(name, ".heic") || HasExtension(name, ".heif")
#endif
        ;
}

#ifdef __APPLE__
/// iPhone photos (HEIC): the Mac's own sips makes a JPEG of them.
static Boolean ConvertWithSips(const char *path, char *out, size_t size)
{
    char command[3000], quoted[2200];
    size_t i, n = 0;

    snprintf(out, size, "%s/converting.jpg", PictureFolder());
    for (i = 0; path[i] && n + 5 < sizeof(quoted); i++) {
        if (path[i] == '\'') {
            memcpy(quoted + n, "'\\''", 4);
            n += 4;
        } else
            quoted[n++] = path[i];
    }
    quoted[n] = 0;
    remove(out);
    snprintf(command, sizeof(command), "/usr/bin/sips -s format jpeg -Z 2000 '%s' --out '%s' >/dev/null 2>&1", quoted, out);
    return system(command) == 0;
}
#endif

/// A photo from a file, the right way up and no bigger than the crop screen needs.
Boolean PictureLoadFile(const char *path, PictureImage *img, char *why, size_t whySize)
{
    Uint8 *data, *pixels;
    int length, w, h, channels, orientation;
    char converted[1100];

    memset(img, 0, sizeof(*img));
#ifdef __APPLE__
    if (HasExtension(path, ".heic") || HasExtension(path, ".heif")) {
        if (!ConvertWithSips(path, converted, sizeof(converted))) {
            snprintf(why, whySize, "The Mac couldn't open that photo.");
            return false;
        }
        path = converted;
    }
#else
    (void)converted;
#endif
    data = ReadWholeFile(path, &length, 64 * 1024 * 1024);
    if (data == NULL) {
        snprintf(why, whySize, "That file can't be read (or it's over 64 MB).");
        return false;
    }
    if (!stbi_info_from_memory(data, length, &w, &h, &channels)) {
        free(data);
        snprintf(why, whySize, "That isn't a picture the game can open (JPEG, PNG, GIF or BMP).");
        return false;
    }
    if ((double)w * h > kMaxLoadedPixels) {
        free(data);
        snprintf(why, whySize, "That photo is too big (%d x %d); try a smaller copy.", w, h);
        return false;
    }
    orientation = ExifOrientation(data, length);
    pixels = stbi_load_from_memory(data, length, &w, &h, &channels, 4);
    free(data);
    if (pixels == NULL) {
        snprintf(why, whySize, "That picture couldn't be opened (%s).", stbi_failure_reason());
        return false;
    }
        // (stb_image's memory and ours are both malloc's)
    img->rgba = pixels;
    img->w = w;
    img->h = h;
    ShrinkToFit(img, kMaxWorkingSide);
    switch (orientation) {
        case 2: Mirror(img); break;
        case 3: PictureRotate(img); PictureRotate(img); break;
        case 4: PictureRotate(img); PictureRotate(img); Mirror(img); break;
        case 5: PictureRotate(img); Mirror(img); break;
        case 6: PictureRotate(img); break;
        case 7: PictureRotate(img); PictureRotate(img); PictureRotate(img); Mirror(img); break;
        case 8: PictureRotate(img); PictureRotate(img); PictureRotate(img); break;
        default: break;
    }
    return true;
}

/// The square (left, top, side, in the photo's pixels) at size x size: each new pixel the
/// average of a 4x4 grid of samples over the ones it covers. Transparent parts go on white.
void PictureCrop(const PictureImage *img, float left, float top, float side, Uint8 *out, int size)
{
    float step = side / (float)size;
    int x, y, sx, sy, c;

    for (y = 0; y < size; y++)
        for (x = 0; x < size; x++) {
            float sum[3] = { 0, 0, 0 };
            for (sy = 0; sy < 4; sy++)
                for (sx = 0; sx < 4; sx++) {
                    int px = (int)(left + (x + (sx + 0.5f) / 4.0f) * step);
                    int py = (int)(top + (y + (sy + 0.5f) / 4.0f) * step);
                    const Uint8 *p;
                    float a;
                    if (px < 0) px = 0;
                    if (py < 0) py = 0;
                    if (px >= img->w) px = img->w - 1;
                    if (py >= img->h) py = img->h - 1;
                    p = img->rgba + ((size_t)py * img->w + px) * 4;
                    a = p[3] / 255.0f;
                    for (c = 0; c < 3; c++)
                        sum[c] += p[c] * a + 255.0f * (1 - a);
                }
            for (c = 0; c < 3; c++)
                out[(y * size + x) * 4 + c] = (Uint8)(sum[c] / 16.0f + 0.5f);
            out[(y * size + x) * 4 + 3] = 255;
        }
}

typedef struct ByteBuffer {
    Uint8   data[16384];
    int     length;
    Boolean overflow;
} ByteBuffer;

static void AppendBytes(void *context, void *data, int size)
{
    ByteBuffer *b = (ByteBuffer *)context;

    if (b->length + size > (int)sizeof(b->data)) {
        b->overflow = true;
        return;
    }
    memcpy(b->data + b->length, data, (size_t)size);
    b->length += size;
}

static void Dirty(const char *id);

/// Saves a 100x100 picture (RGBA) as this player's: it goes up to the lobby when it can.
Boolean PictureSaveOwn(const char *id, const Uint8 *rgba)
{
    static const int qualities[] = { 92, 86, 78, 70, 60, 50 };
    static ByteBuffer buffer;
    size_t q;

    for (q = 0; q < SDL_arraysize(qualities); q++) {
        buffer.length = 0;
        buffer.overflow = false;
        if (stbi_write_jpg_to_func(AppendBytes, &buffer, kPictureSize, kPictureSize, 4, rgba, qualities[q]) &&
            !buffer.overflow && buffer.length <= kMaxPictureBytes)
            break;
    }
    if (q == SDL_arraysize(qualities) || !WriteWholeFile(PicturePath(id, "jpg"), buffer.data, buffer.length))
        return false;
    WriteVersion(id, "pending");
    Dirty(id);
    printf("Pictures: a new picture for %s (%d bytes)\n", id, buffer.length);
    return true;
}

static void AppendToFile(void *context, void *data, int size)
{
    fwrite(data, 1, (size_t)size, (FILE *)context);
}

/// Any picture (RGBA, w x h) as a JPEG file. Returns true if it was written.
Boolean PictureWriteJPEG(const char *path, const Uint8 *rgba, int w, int h, int quality)
{
    FILE *file = fopen(path, "wb");
    Boolean ok;

    if (file == NULL)
        return false;
    ok = stbi_write_jpg_to_func(AppendToFile, file, w, h, 4, rgba, quality) != 0;
    if (fclose(file) != 0)
        ok = false;
    if (!ok)
        remove(path);
    return ok;
}

void PictureRemoveOwn(const char *id)
{
    remove(PicturePath(id, "jpg"));
    WriteVersion(id, "remove");
    Dirty(id);
}

Boolean PictureHasFile(const char *id)
{
    FILE *f = fopen(PicturePath(id, "jpg"), "rb");
    if (f != NULL)
        fclose(f);
    return f != NULL;
}

// ---------------------------------------------------------------------------
// Textures: each player's picture (or their character), as asked for

typedef struct CachedPicture {
    char    id[16];
    GLuint  texture;            ///< their picture, 0 none (yet)
    char    pv[16];             ///< the version in the texture ("" none)
    char    wanted[16];         ///< the version the lobby says they have, when that's newer
    Boolean loaded, askLobby, asked;
    Uint32  usedAt;
} CachedPicture;

static CachedPicture gCache[kMaxCached];

/// Rounded corners (alpha, with soft edges) on a square of pixels.
void PictureRoundCorners(Uint8 *rgba, int size, float radius)
{
    int x, y;

    for (y = 0; y < size; y++)
        for (x = 0; x < size; x++) {
            float px = x + 0.5f, py = y + 0.5f;
            float cx = px < radius ? radius : px > size - radius ? size - radius : px;
            float cy = py < radius ? radius : py > size - radius ? size - radius : py;
            float dx = px - cx, dy = py - cy, a = radius - sqrtf(dx * dx + dy * dy) + 0.5f;
            Uint8 *p = rgba + (y * size + x) * 4 + 3;
            *p = (Uint8)(*p * (a < 0 ? 0 : a > 1 ? 1 : a));
        }
}
static GLuint gDefaults[kNumCharacters];
static Boolean gDefaultsMade;

static GLuint MakeTexture(const Uint8 *rgba, int w, int h)
{
    GLuint texture = 0;

    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    return texture;
}

GLuint PictureMakeTexture(const Uint8 *rgba, int w, int h)
{
    return MakeTexture(rgba, w, h);
}

/// The characters, front on, head and shoulders on a glow of their colour.
static void MakeDefaults(void)
{
    static Uint8 out[kPictureSize * kPictureSize * 4];
    int c, x, y;

    gDefaultsMade = true;
    for (c = 0; c < kNumCharacters; c++) {
        char rel[64], path[1100];
        const char *found = NULL;
        SDL_Surface *sheet = NULL, *rgba = NULL;
        const float *color = GetCharacterColor(c);

        if (GetCharacterSpriteFolder(c) != NULL) {
            snprintf(rel, sizeof(rel), "Sprites/%s/00128.png", GetCharacterSpriteFolder(c));
            found = GetExtrasFilePath(rel);
        }
        if (found != NULL)
            snprintf(path, sizeof(path), "%s", found);
        else
            snprintf(path, sizeof(path), "%s00128.png", GetSpriteImagePath(NULL));
        sheet = BKLoadSurface(path);
        if (sheet != NULL)
            rgba = SDL_ConvertSurfaceFormat(sheet, SDL_PIXELFORMAT_RGBA32, 0);
        if (sheet != NULL)
            SDL_FreeSurface(sheet);
        for (y = 0; y < kPictureSize; y++)
            for (x = 0; x < kPictureSize; x++) {
                float dx = (x - 50) / 70.0f, dy = (y - 38) / 70.0f, glow = 1.0f - (dx * dx + dy * dy);
                Uint8 *p = out + (y * kPictureSize + x) * 4;
                float r, g, b;
                if (glow < 0) glow = 0;
                r = 0.10f + (color[0] * 0.55f) * glow;
                g = 0.07f + (color[1] * 0.45f) * glow;
                b = 0.12f + (color[2] * 0.55f) * glow;
                    // the hero: frame 68 of the sheet (128x128 frames, 8 to a row), front on;
                    // head and shoulders are its middle 80x80 from the top
                if (rgba != NULL && rgba->w >= 1024 && rgba->h >= 1152) {
                    int fx = 4 * 128 + 24 + x * 80 / kPictureSize, fy = 8 * 128 + 6 + y * 80 / kPictureSize;
                    const Uint8 *s = (const Uint8 *)rgba->pixels + fy * rgba->pitch + fx * 4;
                    float a = s[3] / 255.0f;
                    r = r * (1 - a) + s[0] / 255.0f * a;
                    g = g * (1 - a) + s[1] / 255.0f * a;
                    b = b * (1 - a) + s[2] / 255.0f * a;
                }
                p[0] = (Uint8)(SDL_min(r, 1.0f) * 255);
                p[1] = (Uint8)(SDL_min(g, 1.0f) * 255);
                p[2] = (Uint8)(SDL_min(b, 1.0f) * 255);
                p[3] = 255;
            }
        if (rgba != NULL)
            SDL_FreeSurface(rgba);
        PictureRoundCorners(out, kPictureSize, 12);
        gDefaults[c] = MakeTexture(out, kPictureSize, kPictureSize);
    }
}

/// The character a player without a picture shows as (the same on every computer).
int PictureDefaultCharacter(const char *id)
{
    Uint32 h = 2166136261u;

    for (; id != NULL && *id; id++)
        h = (h ^ (Uint8)*id) * 16777619u;
    return (int)(h % kNumPlaceCharacters);         // (Jack, Clover, Ember or Frost)
}

static CachedPicture *Find(const char *id, Boolean add)
{
    int i, oldest = 0;

    for (i = 0; i < kMaxCached; i++)
        if (gCache[i].id[0] && strcmp(gCache[i].id, id) == 0)
            return &gCache[i];
    if (!add)
        return NULL;
    for (i = 0; i < kMaxCached; i++) {
        if (!gCache[i].id[0]) {
            oldest = i;
            break;
        }
        if (gCache[i].usedAt < gCache[oldest].usedAt)
            oldest = i;
    }
    if (gCache[oldest].texture != 0)
        glDeleteTextures(1, &gCache[oldest].texture);
    memset(&gCache[oldest], 0, sizeof(gCache[oldest]));
    snprintf(gCache[oldest].id, sizeof(gCache[oldest].id), "%s", id);
    gCache[oldest].askLobby = true;     // (once, to see if they have one)
    return &gCache[oldest];
}

static void Dirty(const char *id)
{
    CachedPicture *c = Find(id, false);

    if (c != NULL)
        c->loaded = false;
}

static void LoadFromFile(CachedPicture *c)
{
    int length, w, h, n;
    Uint8 *data, *pixels;

    c->loaded = true;
    if (c->texture != 0)
        glDeleteTextures(1, &c->texture);
    c->texture = 0;
    ReadVersion(c->id, c->pv, sizeof(c->pv));
    data = ReadWholeFile(PicturePath(c->id, "jpg"), &length, 64 * 1024);
    if (data == NULL)
        return;
    pixels = stbi_load_from_memory(data, length, &w, &h, &n, 4);
    free(data);
    if (pixels == NULL)
        return;
    if (w == h)
        PictureRoundCorners(pixels, w, w * 0.12f);
    c->texture = MakeTexture(pixels, w, h);
    stbi_image_free(pixels);
}

/// A player's picture to draw (their character when they have none). Never 0 once the
/// game's sprites are there.
GLuint PictureTexture(const char *id)
{
    CachedPicture *c;

    if (!gDefaultsMade)
        MakeDefaults();
    if (id == NULL || !id[0] || strcmp(id, "-") == 0)
        return gDefaults[0];
    c = Find(id, true);
    c->usedAt = SDL_GetTicks();
    if (!c->loaded)
        LoadFromFile(c);
    return c->texture != 0 ? c->texture : gDefaults[PictureDefaultCharacter(id)];
}

Boolean PictureIsOwnPicture(const char *id)
{
    CachedPicture *c;

    PictureTexture(id);
    c = Find(id, false);
    return c != NULL && c->texture != 0;
}

/// The lobby says which version of a player's picture it has: fetch it when it's another.
void PictureNoteVersion(const char *id, const char *pv)
{
    CachedPicture *c;
    char mine[16];

    if (id == NULL || !id[0])
        return;
    ReadVersion(id, mine, sizeof(mine));
    if (strcmp(mine, "pending") == 0 || strcmp(mine, "remove") == 0)
        return;             // this computer's own, on its way up
    if (strcmp(mine, pv) == 0)
        return;
    c = Find(id, true);
    if (pv[0] == 0) {       // they took theirs down
        remove(PicturePath(id, "jpg"));
        WriteVersion(id, "");
        c->loaded = false;
        return;
    }
    if (strcmp(c->wanted, pv) != 0) {
        snprintf(c->wanted, sizeof(c->wanted), "%s", pv);
        c->asked = false;
    }
}

// ---------------------------------------------------------------------------
// The lobby (MMOnline.c sends and receives)

static const char kBase64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static int Base64Encode(const Uint8 *in, int n, char *out, int size)
{
    int i, o = 0;

    for (i = 0; i < n && o + 5 < size; i += 3) {
        Uint32 v = (Uint32)in[i] << 16 | (i + 1 < n ? in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        out[o++] = kBase64[v >> 18 & 63];
        out[o++] = kBase64[v >> 12 & 63];
        out[o++] = i + 1 < n ? kBase64[v >> 6 & 63] : '=';
        out[o++] = i + 2 < n ? kBase64[v & 63] : '=';
    }
    out[o] = 0;
    return o;
}

static int Base64Decode(const char *in, Uint8 *out, int size)
{
    Uint32 v = 0;
    int bits = 0, o = 0;

    for (; *in && *in != '='; in++) {
        const char *at = strchr(kBase64, *in);
        if (at == NULL || *in == 0)
            return -1;
        v = v << 6 | (Uint32)(at - kBase64);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (o >= size)
                return -1;
            out[o++] = (Uint8)(v >> bits & 0xff);
        }
    }
    return o;
}

static Boolean gLobbyHasPictures;
static Uint32 gLastFetch, gUploadAt;
static char gUploadError[160];

void PicturesLobbyWelcome(Boolean hasPictures)
{
    int i;

    gLobbyHasPictures = hasPictures;
    gUploadAt = 0;
    for (i = 0; i < kMaxCached; i++)
        gCache[i].asked = false;
}

const char *PicturesUploadError(void)
{
    return gUploadError;
}

/// Now and then while the lobby is there: ours up (or down), others' pictures fetched.
void PicturesPoll(const char *myID, void (*send)(const char *line))
{
    static char line[12000];
    char pv[16], ids[400];
    int i, n, length;

    if (!gLobbyHasPictures || myID == NULL || !myID[0])
        return;
    ReadVersion(myID, pv, sizeof(pv));
    if ((strcmp(pv, "pending") == 0 || strcmp(pv, "remove") == 0) && SDL_GetTicks() - gUploadAt > 20000) {
        gUploadAt = SDL_GetTicks() | 1;
        if (strcmp(pv, "remove") == 0) {
            send("{\"op\":\"picture_remove\"}\n");
        } else {
            Uint8 *data = ReadWholeFile(PicturePath(myID, "jpg"), &length, kMaxPictureBytes + 1000);
            if (data == NULL) {
                WriteVersion(myID, "remove");
                return;
            }
            n = snprintf(line, sizeof(line), "{\"op\":\"picture_set\",\"jpeg\":\"");
            n += Base64Encode(data, length, line + n, (int)sizeof(line) - n - 8);
            snprintf(line + n, sizeof(line) - (size_t)n, "\"}\n");
            free(data);
            send(line);
        }
    }
    if (SDL_GetTicks() - gLastFetch < kFetchEveryMs)
        return;
    gLastFetch = SDL_GetTicks();
    n = 0;
    ids[0] = 0;
    for (i = 0; i < kMaxCached && n < 6; i++) {
        CachedPicture *c = &gCache[i];
        if (!c->id[0] || c->asked || strcmp(c->id, myID) == 0 || (!c->askLobby && !c->wanted[0]))
            continue;
        c->asked = true;
        c->askLobby = false;
        snprintf(ids + strlen(ids), sizeof(ids) - strlen(ids), "%s\"%s\"", n ? "," : "", c->id);
        n++;
    }
    if (n > 0) {
        snprintf(line, sizeof(line), "{\"op\":\"pictures_get\",\"ids\":[%s]}\n", ids);
        send(line);
    }
}

/// A player's picture from the lobby.
void PicturesReceived(const char *id, const char *pv, const char *base64)
{
    static Uint8 data[12000];
    CachedPicture *c = Find(id, true);
    char mine[16];
    int n;

    ReadVersion(id, mine, sizeof(mine));
    if (strcmp(mine, "pending") == 0 || strcmp(mine, "remove") == 0)
        return;
    c->wanted[0] = 0;
    if (pv[0] == 0) {
        if (mine[0] || PictureHasFile(id)) {
            remove(PicturePath(id, "jpg"));
            WriteVersion(id, "");
            c->loaded = false;
        }
        return;
    }
    n = Base64Decode(base64, data, (int)sizeof(data));
    if (n < 100 || data[0] != 0xff || data[1] != 0xd8)
        return;
    if (WriteWholeFile(PicturePath(id, "jpg"), data, n))
        WriteVersion(id, pv);
    c->loaded = false;
}

void PicturesUploadAnswer(const char *myID, const char *pv, const char *why)
{
    if (why != NULL) {
        snprintf(gUploadError, sizeof(gUploadError), "%s", why);
        WriteVersion(myID, "");     // not again (they can choose another)
        printf("Pictures: the lobby didn't take it: %s\n", why);
        return;
    }
    gUploadError[0] = 0;
    WriteVersion(myID, pv);
    printf("Pictures: on the lobby (%s)\n", pv[0] ? pv : "taken down");
}

/// Whether our picture is still to go up.
Boolean PictureUploadPending(const char *id)
{
    char pv[16];

    ReadVersion(id, pv, sizeof(pv));
    return strcmp(pv, "pending") == 0 || strcmp(pv, "remove") == 0;
}

/// Forget the textures (the window's GL context went away).
void PicturesForgetTextures(void)
{
    int i;

    for (i = 0; i < kMaxCached; i++) {
        gCache[i].texture = 0;
        gCache[i].loaded = false;
    }
    gDefaultsMade = false;
}
