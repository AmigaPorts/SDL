#pragma pack(push,2)
#include <exec/types.h>
#include <graphics/layers.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <proto/intuition.h>
#pragma pack(pop)

#include "SDL_os3window_68k.h"

#if defined(WARPUP)
#define OS3_HUNK0 __attribute__((section("startup")))
#else
#define OS3_HUNK0
#endif

OS3_HUNK0
ULONG OS3_SizeWindow68k(struct Window *window __asm__("a0"),
                        APTR intuition __asm__("a1"),
                        ULONG size __asm__("d0"))
{
    struct IntuitionBase *IntuitionBase = (struct IntuitionBase *)intuition;
    const LONG border_w = window->BorderLeft + window->BorderRight;
    const LONG border_h = window->BorderTop + window->BorderBottom;
    LONG w = window->Width;
    LONG h = window->Height;

    if (size) {
        const LONG screen_w = window->WScreen->Width;
        const LONG screen_h = window->WScreen->Height;
        LONG left = window->LeftEdge;
        LONG top = window->TopEdge;

        w = (LONG)(size >> 16) + border_w;
        h = (LONG)(size & 0xFFFF) + border_h;
        if (w > screen_w) {
            w = screen_w;
        }
        if (h > screen_h) {
            h = screen_h;
        }
        if (left > screen_w - w) {
            left = screen_w - w;
        }
        if (top > screen_h - h) {
            top = screen_h - h;
        }
        ChangeWindowBox(window, left, top, w, h);
    } else if (window->RPort->Layer->Flags & LAYERREFRESH) {
        BeginRefresh(window);
        EndRefresh(window, TRUE);
    }
    return ((ULONG)(w - border_w) << 16) | (UWORD)(h - border_h);
}
