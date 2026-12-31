/*
  SDL2 Video Driver -- AmigaOS 3.x AGA (non-RTG) helpers.
  Palette management and Kalms c2p (chunky-to-planar) conversion.
*/

#ifndef SDL_os3aga_h_
#define SDL_os3aga_h_

#include "../../SDL_internal.h"
#include "SDL_surface.h"
#ifdef WARPUP
#pragma pack(push,2)
#endif
#include <intuition/screens.h>
#include <graphics/gfx.h>      /* struct BitMap */
#ifdef WARPUP
#pragma pack(pop)
#endif

/* Convert SDL_Palette to LoadRGB32 format and apply to AGA screen. */
void OS3_AGA_SetPalette(struct Screen *screen, SDL_Palette *pal);

/* Present an indexed surface on a private AGA screen. */
int OS3_AGA_C2P(SDL_Surface *surface, struct Screen *screen);

#endif /* SDL_os3aga_h_ */
