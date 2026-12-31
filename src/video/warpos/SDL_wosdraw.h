#ifndef SDL_wosdraw_h_
#define SDL_wosdraw_h_

struct BitMap;
struct GfxBase;
struct Library;
struct RastPort;

typedef struct WOS_DrawJob {
    struct Library *CyberGfxBase;
    struct GfxBase *GfxBase;
    struct BitMap *BitMap;
    struct RastPort *RastPort;
    APTR Lock;
    ULONG Base;
    ULONG Pitch;
    ULONG PixFmt;
    LONG X;
    LONG Y;
    LONG W;
    LONG H;
} WOS_DrawJob;

_Static_assert(sizeof(WOS_DrawJob) == 48, "WOS_DrawJob is shared between the 68k and the PPC");

#endif /* SDL_wosdraw_h_ */
