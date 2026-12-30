#ifndef SDL_wosdraw_h_
#define SDL_wosdraw_h_

#define WOS_DRAW_RECTS 16

struct BitMap;
struct GfxBase;
struct Library;
struct RastPort;

typedef struct WOS_DrawRect {
    LONG X;
    LONG Y;
    LONG W;
    LONG H;
} WOS_DrawRect;

typedef struct WOS_DrawJob {
    struct Library *CyberGfxBase;
    struct GfxBase *GfxBase;
    struct BitMap *BitMap;
    struct RastPort *RastPort;
    APTR Lock;
    ULONG Base;
    ULONG Pitch;
    ULONG PixFmt;
    LONG NumRects;
    WOS_DrawRect Rects[WOS_DRAW_RECTS];
} WOS_DrawJob;

_Static_assert(sizeof(WOS_DrawJob) == 36 + WOS_DRAW_RECTS * 16, "WOS_DrawJob is shared between the 68k and the PPC");

#endif /* SDL_wosdraw_h_ */
