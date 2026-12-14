/*
 * SpriteWorld X fork — rectangle, string and math utilities.
 * See SWCommonHeaders.h for license and provenance.
 */

#include <math.h>
#include <string.h>
#include <time.h>
#include "SpriteWorld.h"

void SWCenterRect(SWRect *rectA, SWRect *rectB)
{
    short width = rectA->right - rectA->left;
    short height = rectA->bottom - rectA->top;

    rectA->left = rectB->left + ((short)((rectB->right - rectB->left) / 2) - width / 2);
    rectA->top = rectB->top + ((short)((rectB->bottom - rectB->top) / 2) - height / 2);
    rectA->right = rectA->left + width;
    rectA->bottom = rectA->top + height;
}

void SWSetRect(SWRect *rectP, short left, short top, short right, short bottom)
{
    rectP->left = left;
    rectP->top = top;
    rectP->right = right;
    rectP->bottom = bottom;
}

void SWOffsetRect(SWRect *rectP, short horizOffset, short vertOffset)
{
    rectP->left += horizOffset;
    rectP->right += horizOffset;
    rectP->top += vertOffset;
    rectP->bottom += vertOffset;
}

void SWInsetRect(SWRect *rectP, short horizInset, short vertInset)
{
    rectP->left += horizInset;
    rectP->right -= horizInset;
    rectP->top += vertInset;
    rectP->bottom -= vertInset;
}

SWBoolean SWEqualRect(SWRect *rectA, SWRect *rectB)
{
    return rectA->top == rectB->top && rectA->left == rectB->left &&
           rectA->right == rectB->right && rectA->bottom == rectB->bottom;
}

/*  The game's random numbers. The original used the C library's rand(), which is different on
    every system and can't be shared; this generator is the same everywhere, so computers playing
    one game together (seeded alike with SWSeedRandom) get the same numbers. Like rand(), it
    gives 31 bits. Things only one computer shows (menus, smoke) use GetCosmeticRandom. */
static Uint64 gRandomState = 0x853c49e6748fea9bULL;

static Uint32 NextRandom31(void)
{
        // PCG-XSH-RR, 64-bit state, 32-bit output (O'Neill 2014)
    Uint64 old = gRandomState;
    Uint32 xorshifted, rot;

    gRandomState = old * 6364136223846793005ULL + 1442695040888963407ULL;
    xorshifted = (Uint32)(((old >> 18) ^ old) >> 27);
    rot = (Uint32)(old >> 59);
    return ((xorshifted >> rot) | (xorshifted << ((32 - rot) & 31))) >> 1;
}

void SWSeedRandom(Uint32 seed)
{
    gRandomState = 0;
    NextRandom31();
    gRandomState += 0x9e3779b97f4a7c15ULL ^ seed;
    NextRandom31();
}

Uint64 SWGetRandomState(void)
{
    return gRandomState;
}

void SWSetRandomState(Uint64 state)
{
    gRandomState = state;
}

void Randomize(void)
{
    srand((unsigned)time(NULL));
    SWSeedRandom((Uint32)time(NULL) ^ (Uint32)SDL_GetPerformanceCounter());
}

/// Testing aid: called with each GetRandom's caller (MM_DEBUG_CHECKSUM=all), else NULL.
void (*gSWRandomTrace)(void *caller) = NULL;

/// Returns a random integer in [min, max].
int GetRandom(int min, int max)
{
    if (gSWRandomTrace != NULL)
        gSWRandomTrace(__builtin_return_address(0));
    return (int)((float)(max - min + 1) * ((float)NextRandom31() / 2147483648.0f)) + min;
}

float GetRandomFloat(float min, float max)
{
    float unit, scaled;

    if (gSWRandomTrace != NULL)
        gSWRandomTrace(__builtin_return_address(0));
    unit = (float)NextRandom31() / 2147483648.0f;
    scaled = (max - min) * unit;
    return scaled + min;
}

/// Random numbers for what doesn't change play (menus, smoke, confetti): they don't use up
/// the game's, which every computer in a shared game must draw alike.
int GetCosmeticRandom(int min, int max)
{
    return (int)((float)(max - min + 1) * ((float)rand() / ((float)RAND_MAX + 1.0f))) + min;
}

float GetCosmeticRandomFloat(float min, float max)
{
    return (max - min) * ((float)rand() / ((float)RAND_MAX + 1.0f)) + min;
}

void SWCopyPascalString(const unsigned char *sourceString, unsigned char *targetString)
{
    short i;
    for (i = 0; i <= sourceString[0]; i++)
        targetString[i] = sourceString[i];
}

void SWCopyCString(const char *sourceCString, char *targetCString)
{
    short i;
    for (i = 0; sourceCString[i] != '\0'; i++)
        targetCString[i] = sourceCString[i];
    targetCString[i] = '\0';
}

SWBoolean SWEqualString(const unsigned char *stringA, const unsigned char *stringB)
{
    short len = SW_MIN(stringA[0], stringB[0]);
    short i;

    if (len > 255)
        len = 255;
    for (i = 1; i <= len; i++) {
        if (stringA[i] != stringB[i])
            return false;
    }
    return true;
}

void SWCopyCStringToPascalString(const char *sourceCString, unsigned char *targetPString)
{
    short i;
    for (i = 0; i < 255 && sourceCString[i] != '\0'; i++)
        targetPString[i + 1] = (unsigned char)sourceCString[i];
    targetPString[0] = (unsigned char)i;
}

void SWCopyPascalStringToCString(const unsigned char *sourcePString, char *targetCString)
{
    short len = (sourcePString[0] == 0xFF) ? 255 : sourcePString[0];
    short i;

    for (i = 0; i < len; i++)
        targetCString[i] = (char)sourcePString[i + 1];
    targetCString[i] = '\0';
}

void SWConcatPascalStrings(unsigned char *targetString, const unsigned char *appendString)
{
    short count = SW_MIN(appendString[0], 255 - targetString[0]);
    short start = targetString[0] + 1;
    short i;

    if (count > 0) {
        for (i = 0; i < count; i++)
            targetString[start + i] = appendString[i + 1];
        targetString[0] += (unsigned char)count;
    }
}

void SWStringToNum(const unsigned char *pString, long *theNum)
{
    char cString[265];
    SWCopyPascalStringToCString(pString, cString);
    *theNum = atol(cString);
}

void SWNumToString(long theNum, unsigned char *pString)
{
    char cString[259];
    snprintf(cString, sizeof(cString), "%ld", theNum);
    SWCopyCStringToPascalString(cString, pString);
}

/*  Sine, cosine and arctangent worked out here, with plain arithmetic, rather than by the C
    library: every computer's library rounds a little differently, and a game shared by several
    computers (relay co-op) must come out exactly the same on each of them. The polynomials are
    fdlibm's (k_sin.c, k_cos.c, s_atan.c; Sun Microsystems, freely distributable). */

static Uint32 SWHighWord(double x)
{
    Uint64 bits;
    memcpy(&bits, &x, sizeof(bits));
    return (Uint32)(bits >> 32);
}

/// sin(x) for |x| <= pi/4
static double SWKernelSin(double x)
{
    const double S1 = -1.66666666666666324348e-01, S2 = 8.33333333332248946124e-03,
                 S3 = -1.98412698298579493134e-04, S4 = 2.75573137070700676789e-06,
                 S5 = -2.50507602534068634195e-08, S6 = 1.58969099521155010221e-10;
    double z = x * x, v = z * x, r;

    r = S2 + z * (S3 + z * (S4 + z * (S5 + z * S6)));
    return x + v * (S1 + z * r);
}

/// cos(x) for |x| <= pi/4
static double SWKernelCos(double x)
{
    const double C1 = 4.16666666666666019037e-02, C2 = -1.38888888888741095749e-03,
                 C3 = 2.48015872894767294178e-05, C4 = -2.75573143513906633035e-07,
                 C5 = 2.08757232129817482790e-09, C6 = -1.13596475577881948265e-11;
    Uint32 ix = SWHighWord(x) & 0x7fffffffu;
    double z = x * x, r, qx, hz;
    Uint64 bits;

    r = z * (C1 + z * (C2 + z * (C3 + z * (C4 + z * (C5 + z * C6)))));
    if (ix < 0x3fd33333u)                       // |x| < 0.3
        return 1.0 - (0.5 * z - z * r);
    if (ix > 0x3fe90000u) {                     // |x| > 0.78125
        qx = 0.28125;
    } else {                                    // x/4, low word cleared
        bits = (Uint64)(ix - 0x00200000u) << 32;
        memcpy(&qx, &bits, sizeof(qx));
    }
    hz = 0.5 * z - qx;
    return (1.0 - qx) - (hz - z * r);
}

/// The sine (or cosine) of an angle in degrees, the same on every computer.
static double SWPortableSinDegrees(double degrees, SWBoolean cosine)
{
    double r, x, sign = 1.0;
    int quadrant;

    if (degrees != degrees || degrees - degrees != 0.0)    // NaN, infinity
        return degrees - degrees;
    if (degrees < 0.0) {                        // sin(-x) = -sin(x), cos(-x) = cos(x)
        degrees = -degrees;
        if (!cosine)
            sign = -1.0;
    }
    degrees = fmod(degrees, 360.0);
    quadrant = (int)((degrees + 45.0) / 90.0);
    r = degrees - 90.0 * (double)quadrant;
    x = r * 0.017453292522222223;               // (SpriteWorld's own degrees to radians)
    quadrant = (quadrant + (cosine ? 1 : 0)) & 3;
    switch (quadrant) {
        case 0:  return sign * SWKernelSin(x);
        case 1:  return sign * SWKernelCos(x);
        case 2:  return -sign * SWKernelSin(x);
        default: return -sign * SWKernelCos(x);
    }
}

double SWPortableSin(double degrees)
{
    return SWPortableSinDegrees(degrees, false);
}

double SWPortableCos(double degrees)
{
    return SWPortableSinDegrees(degrees, true);
}

/// atan(x) in radians, the same on every computer.
double SWPortableATan(double x)
{
    static const double atanhi[] = { 4.63647609000806093515e-01, 7.85398163397448278999e-01,
                                     9.82793723247329054082e-01, 1.57079632679489655800e+00 };
    static const double atanlo[] = { 2.26987774529616870924e-17, 3.06161699786838301793e-17,
                                     1.39033110312309984516e-17, 6.12323399573676603587e-17 };
    static const double aT[] = {
        3.33333333333329318027e-01, -1.99999999998764832476e-01, 1.42857142725034663711e-01,
        -1.11111104054623557880e-01, 9.09088713343650656196e-02, -7.69187620504482999495e-02,
        6.66107313738753120669e-02, -5.83357013379057348645e-02, 4.97687799461593236017e-02,
        -3.65315727442169155270e-02, 1.62858201153657823623e-02
    };
    Uint32 hx = SWHighWord(x), ix = hx & 0x7fffffffu;
    SWBoolean negative = (hx & 0x80000000u) != 0;
    double z, w, s1, s2;
    int id;

    if (ix >= 0x44100000u) {                    // |x| >= 2^66
        if (x != x)
            return x + x;
        return negative ? -atanhi[3] - atanlo[3] : atanhi[3] + atanlo[3];
    }
    if (ix < 0x3fdc0000u) {                     // |x| < 0.4375
        if (ix < 0x3e200000u)                   // |x| < 2^-29
            return x;
        id = -1;
    } else {
        x = fabs(x);
        if (ix < 0x3ff30000u) {                 // |x| < 1.1875
            if (ix < 0x3fe60000u) {             // 7/16 <= |x| < 11/16
                id = 0;
                x = (2.0 * x - 1.0) / (2.0 + x);
            } else {                            // 11/16 <= |x| < 19/16
                id = 1;
                x = (x - 1.0) / (x + 1.0);
            }
        } else if (ix < 0x40038000u) {          // |x| < 2.4375
            id = 2;
            x = (x - 1.5) / (1.0 + 1.5 * x);
        } else {                                // 2.4375 <= |x| < 2^66
            id = 3;
            x = -1.0 / x;
        }
    }
    z = x * x;
    w = z * z;
    s1 = z * (aT[0] + w * (aT[2] + w * (aT[4] + w * (aT[6] + w * (aT[8] + w * aT[10])))));
    s2 = w * (aT[1] + w * (aT[3] + w * (aT[5] + w * (aT[7] + w * aT[9]))));
    if (id < 0)
        return x - x * (s1 + s2);
    z = atanhi[id] - ((x * (s1 + s2) - atanlo[id]) - x);
    return negative ? -z : z;
}

/// Angles run clockwise from 0 at the top in SpriteWorld, hence the 360 - x.
double SWCos(double degrees)
{
    return SWPortableCos(360.0 - degrees);
}

double SWSin(double degrees)
{
    return SWPortableSin(360.0 - degrees);
}

double SWATan(double value)
{
    return SWPortableATan(value) * -57.29577950560105 + 360.0;
}

void ReportError(int errNum, const char *file, const char *function, int line)
{
    fprintf(stderr, "\n\nFatal error (#%d).\n  File:%s\n  Function:%s\n  Line:%d\n", errNum, file, function, line);
    exit(1);
}
