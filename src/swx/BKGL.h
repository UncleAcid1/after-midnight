/* OpenGL include shim. The engine uses the OpenGL 2.1 compatibility profile
 * (fixed-function pipeline), which macOS still provides on Apple Silicon.
 * The PS3 has no OpenGL: there the same calls go to src/ps3/PS3GL.c, which draws them
 * with the RSX, and PS3Platform.h stands in for SDL's window and OpenGL context. */
#ifndef __BKGL__
#define __BKGL__

#if defined(MM_PS3)
#include "PS3Platform.h"
#elif defined(__APPLE__)
#define GL_SILENCE_DEPRECATION 1
#include <OpenGL/gl.h>
#elif defined(_WIN32)
    /* Windows' own header stops at OpenGL 1.1: the rest of what the engine uses is named
       here, and anything newer than 1.1 is looked up at run time (SDL_GL_GetProcAddress)
       (without <windows.h>, whose names - GetObject, DrawText, FillRect... - the game's own
       functions share) */
#ifndef APIENTRY
#define APIENTRY __stdcall
#endif
#ifndef WINGDIAPI
#define WINGDIAPI __declspec(dllimport)
#endif
#include <GL/gl.h>
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif
#ifndef GL_BGRA
#define GL_BGRA 0x80E1
#endif
#ifndef GL_UNSIGNED_INT_8_8_8_8_REV
#define GL_UNSIGNED_INT_8_8_8_8_REV 0x8367
#endif
#else
#define GL_GLEXT_PROTOTYPES 1
#include <GL/gl.h>
#endif

#endif
