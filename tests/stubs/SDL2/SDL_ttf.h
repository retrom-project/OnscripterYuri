#ifndef __ONS_TEST_STUB_SDL_TTF_H__
#define __ONS_TEST_STUB_SDL_TTF_H__

#include <SDL2/SDL.h>

typedef struct _TTF_Font TTF_Font;

inline TTF_Font *TTF_OpenFontRW(SDL_RWops *, int, int) { return NULL; }
inline void TTF_SetFontOutline(TTF_Font *, int) {}
inline void TTF_CloseFont(TTF_Font *) {}
inline int TTF_GlyphIsProvided(TTF_Font *, Uint16) { return 0; }
inline const char *TTF_GetError(void) { return "stub"; }

#endif // __ONS_TEST_STUB_SDL_TTF_H__
