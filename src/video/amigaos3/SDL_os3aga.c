/*
  SDL2 Video Driver -- AmigaOS 3.x AGA (non-RTG) helpers.
  Palette management via LoadRGB32.
  Chunky-to-planar via Kalms c2p assembly (public domain, 68020+).
*/

#include "../../SDL_internal.h"

#if SDL_VIDEO_DRIVER_AMIGAOS3

#include "SDL_os3aga.h"
#include "SDL_os3video.h"

#ifdef WARPUP
#pragma pack(push,2)
#endif
#include <proto/graphics.h>
#ifdef WARPUP
#pragma pack(pop)
#endif

#if defined(SDL_AMIGAOS3_AGA) && !defined(WARPUP)
/* Kalms c2p assembly functions (c2p1x1_8_c5_gen.s, assembled by vasm).
 * Register constraints match the asm: d0, d1, d3 for init; a0, a1 for convert.
 * bebbo-gcc supports __asm register constraints for 68k. */
extern void c2p1x1_8_c5_gen_init(
    int chunkyx __asm("d0"),
    int chunkyy __asm("d1"),
    int scroffsy __asm("d3"));
extern void c2p1x1_8_c5_gen(
    void *c2pscreen __asm("a0"),
    void *bitplanes __asm("a1"));
#endif

void OS3_AGA_SetPalette(struct Screen *screen, SDL_Palette *pal)
{
    /* LoadRGB32 table: header + 256 RGB triplets + terminator = 771 ULONGs.
     * 3076 bytes exceeds the 512-byte stack budget, so use static. */
    static ULONG table[256 * 3 + 2];
    int i, ncolors;

    if (!screen || !pal) {
        return;
    }

    ncolors = pal->ncolors;
    if (ncolors > 256) {
        ncolors = 256;
    }

    /* Header: count in upper 16 bits, start index in lower 16 bits */
    table[0] = ((ULONG)ncolors << 16) | 0;

    for (i = 0; i < ncolors; i++) {
        /* LoadRGB32 wants 32-bit left-justified: 0xRR000000 */
        table[1 + i * 3 + 0] = (ULONG)pal->colors[i].r << 24;
        table[1 + i * 3 + 1] = (ULONG)pal->colors[i].g << 24;
        table[1 + i * 3 + 2] = (ULONG)pal->colors[i].b << 24;
    }

    /* Terminator */
    table[1 + ncolors * 3] = 0;

    LoadRGB32(&screen->ViewPort, table);
}

#if defined(SDL_AMIGAOS3_AGA) && !defined(WARPUP)
static SDL_bool OS3_CanUseKalms(const struct BitMap *bm, int w, int h)
{
    int i;

    /* The assembly uses a fixed displacement for every plane and does
       not skip padding at the end of a row. */
    if (!bm || bm->Depth != 8 || !bm->Planes[0] || (w & 31) ||
        bm->BytesPerRow != w / 8 || h > bm->Rows ||
        h > SDL_AMIGAOS3_C2P_BPLSIZE / bm->BytesPerRow) {
        return SDL_FALSE;
    }
    for (i = 1; i < 8; ++i) {
        if ((ULONG)bm->Planes[i] != (ULONG)bm->Planes[0] + i * SDL_AMIGAOS3_C2P_BPLSIZE) {
            return SDL_FALSE;
        }
    }
    return SDL_TRUE;
}
#endif

int OS3_AGA_C2P(SDL_Surface *surface, struct Screen *screen)
{
    int w, h;

    if (!screen || !screen->RastPort.BitMap) {
        return SDL_SetError("OS3: no AGA screen bitmap");
    }
    w = SDL_min(surface->w, screen->Width);
    h = SDL_min(surface->h, screen->Height);
    if (w <= 0 || h <= 0) {
        return 0;
    }

#if defined(SDL_AMIGAOS3_AGA) && !defined(WARPUP)
    if (surface->pitch == w && OS3_CanUseKalms(screen->RastPort.BitMap, w, h)) {
        c2p1x1_8_c5_gen_init(w, h, 0);
        c2p1x1_8_c5_gen(surface->pixels, screen->RastPort.BitMap->Planes[0]);
        return 0;
    }
#endif
    WriteChunkyPixels(&screen->RastPort, 0, 0, w - 1, h - 1,
                      surface->pixels, surface->pitch);
    return 0;
}

#endif /* SDL_VIDEO_DRIVER_AMIGAOS3 */
