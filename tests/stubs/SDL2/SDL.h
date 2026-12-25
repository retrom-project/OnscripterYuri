#ifndef __ONS_TEST_STUB_SDL_H__
#define __ONS_TEST_STUB_SDL_H__

#include <stdio.h>

typedef unsigned short Uint16;
typedef unsigned int Uint32;
typedef enum { SDL_FALSE = 0, SDL_TRUE = 1 } SDL_bool;

typedef struct SDL_Rect {
    int x;
    int y;
    int w;
    int h;
} SDL_Rect;

typedef struct SDL_RWops {
    int dummy;
} SDL_RWops;

inline SDL_RWops *SDL_RWFromFile(const char *, const char *) { return NULL; }
inline SDL_RWops *SDL_RWFromFP(FILE *, SDL_bool) { return NULL; }
inline SDL_RWops *SDL_RWFromConstMem(const void *, int) { return NULL; }
inline int SDL_RWclose(SDL_RWops *) { return 0; }

#endif // __ONS_TEST_STUB_SDL_H__
