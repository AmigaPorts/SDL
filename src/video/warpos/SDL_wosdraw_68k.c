#if defined(WARPUP)

#pragma pack(push,2)
#include <exec/types.h>
#include <exec/libraries.h>
#include <graphics/gfx.h>
#include <graphics/gfxbase.h>
#include <graphics/rastport.h>
#include <cybergraphx/cybergraphics.h>
#include <proto/graphics.h>
#include <proto/cybergraphics.h>
#pragma pack(pop)

#include "SDL_wosdraw.h"

__attribute__((section("startup")))
ULONG WOS_LockDraw68k(WOS_DrawJob *job __asm__("a0"))
{
    struct Library *CyberGfxBase = job->CyberGfxBase;
    struct GfxBase *GfxBase = job->GfxBase;
    struct TagItem tags[4];

    job->PixFmt = ~0UL;
    if (!GetCyberMapAttr(job->BitMap, CYBRMATTR_ISCYBERGFX)) {
        return 0;
    }

    tags[0].ti_Tag  = LBMI_BASEADDRESS;
    tags[0].ti_Data = (ULONG)&job->Base;
    tags[1].ti_Tag  = LBMI_BYTESPERROW;
    tags[1].ti_Data = (ULONG)&job->Pitch;
    tags[2].ti_Tag  = LBMI_PIXFMT;
    tags[2].ti_Data = (ULONG)&job->PixFmt;
    tags[3].ti_Tag  = TAG_DONE;
    tags[3].ti_Data = 0;

    job->PixFmt = 0;
    WaitBlit();
    job->Lock = LockBitMapTagList(job->BitMap, tags);
    return job->Lock ? 1 : 0;
}

__attribute__((section("startup")))
ULONG WOS_UnlockDraw68k(WOS_DrawJob *job __asm__("a0"))
{
    struct Library *CyberGfxBase = job->CyberGfxBase;
    struct GfxBase *GfxBase = job->GfxBase;
    const WOS_DrawRect *r = job->Rects;
    LONG n;

    UnLockBitMap(job->Lock);
    if (job->RastPort) {
        for (n = job->NumRects; n > 0; n--, r++) {
            BltBitMapRastPort(job->BitMap, r->X, r->Y, job->RastPort, r->X, r->Y, r->W, r->H, 0xC0);
        }
    }
    return 1;
}

#endif /* WARPUP */
