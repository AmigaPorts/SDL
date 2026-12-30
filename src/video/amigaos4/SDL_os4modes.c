/*
  Simple DirectMedia Layer
  Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
*/
#include "../../SDL_internal.h"

#ifdef SDL_VIDEO_DRIVER_AMIGAOS4

#include <proto/graphics.h>
#include <proto/intuition.h>

#include "SDL_os4video.h"
#include "SDL_os4modes.h"

#include "../../main/amigaos4/SDL_os4debug.h"

static Uint32
OS4_FormatForDepth(ULONG depth)
{
    if (depth > 0 && depth <= 8) {
        return SDL_PIXELFORMAT_INDEX8;
    }
    switch (depth) {
    case 32:
        return SDL_PIXELFORMAT_ARGB8888;
    case 24:
        return SDL_PIXELFORMAT_RGB888;
    case 16:
        return SDL_PIXELFORMAT_RGB565;
    case 15:
        return SDL_PIXELFORMAT_RGB555;
    default:
        return SDL_PIXELFORMAT_UNKNOWN;
    }
}

static SDL_bool
OS4_GetDisplayMode(_THIS, ULONG id, SDL_DisplayMode *mode)
{
    SDL_DisplayModeData *data;
    APTR handle;
    struct DimensionInfo diminfo;
    struct DisplayInfo dispinfo;

    handle = IGraphics->FindDisplayInfo(id);
    if (!handle) {
        dprintf("Failed to get display info handle\n");
        return SDL_FALSE;
    }

    if (!IGraphics->GetDisplayInfoData(handle, (UBYTE *)&diminfo, sizeof(diminfo), DTAG_DIMS, 0)) {
        dprintf("Failed to get dimension info\n");
        return SDL_FALSE;
    }

    if (!IGraphics->GetDisplayInfoData(handle, (UBYTE *)&dispinfo, sizeof(dispinfo), DTAG_DISP, 0)) {
        dprintf("Failed to get display info\n");
        return SDL_FALSE;
    }

    data = (SDL_DisplayModeData *)SDL_malloc(sizeof(*data));
    if (!data) {
        dprintf("Failed to allocate memory\n");
        return SDL_FALSE;
    }

    SDL_zero(*mode);
    data->modeid = id;
    data->x = diminfo.Nominal.MinX;
    data->y = diminfo.Nominal.MinY;
    mode->w = diminfo.Nominal.MaxX - diminfo.Nominal.MinX + 1;
    mode->h = diminfo.Nominal.MaxY - diminfo.Nominal.MinY + 1;
    mode->refresh_rate = 60; // grab DTAG_MNTR?
    mode->format = SDL_PIXELFORMAT_UNKNOWN;

    // We are only interested in RTG modes
    if (dispinfo.PropertyFlags & DIPF_IS_RTG) {
        dprintf("RTG mode 0x%lX (%lu): w %d, h %d, bits %u, pixel format %lu\n",
                id, id, mode->w, mode->h, diminfo.MaxDepth, dispinfo.PixelFormat);

        // TODO: could map PixelFormat to SDL_PIXELFORMAT directly
        mode->format = OS4_FormatForDepth(diminfo.MaxDepth);
    }

    mode->driverdata = data;

    return SDL_TRUE;
}

static SDL_bool
OS4_LockPubScreen(_THIS)
{
    SDL_VideoData *data = (SDL_VideoData *)_this->driverdata;

    dprintf("Locking public screen\n");

    data->publicScreen = IIntuition->LockPubScreen(NULL);

    if (data->publicScreen) {
        dprintf("Public screen %p locked\n", data->publicScreen);
        return SDL_TRUE;
    } else {
        dprintf("Failed to lock Workbench screen\n");
        return SDL_FALSE;
    }
}

static void
OS4_UnlockPubScreen(_THIS)
{
    SDL_VideoData *data = (SDL_VideoData *)_this->driverdata;

    if (data->publicScreen) {
        dprintf("Unlocking public screen %p\n", data->publicScreen);

        IIntuition->UnlockPubScreen(NULL, data->publicScreen);
        data->publicScreen = NULL;
    }
}

int OS4_InitModes(_THIS)
{
    SDL_VideoData *data = (SDL_VideoData *)_this->driverdata;
    SDL_VideoDisplay display;
    SDL_DisplayMode current_mode;
    SDL_DisplayData *displaydata;
    ULONG modeid;

    dprintf("Called\n");

    displaydata = (SDL_DisplayData *)SDL_malloc(sizeof(*displaydata));
    if (!displaydata) {
        return SDL_OutOfMemory();
    }

    if (!OS4_LockPubScreen(_this)) {
        SDL_free(displaydata);
        return SDL_SetError("No displays available");
    }

    IIntuition->GetScreenAttrs(data->publicScreen, SA_DisplayID, &modeid, TAG_DONE);
    if (!OS4_GetDisplayMode(_this, modeid, &current_mode)) {
        dprintf("Failed to get display mode for 0x%lX (%lu)\n", modeid, modeid);
        SDL_free(displaydata);
        return SDL_SetError("Couldn't get display mode\n");
    }

    /* Older drivers can omit the RTG flag for the active Workbench mode.
       Query its actual bitmap without advertising unsupported screen modes. */
    if (current_mode.format == SDL_PIXELFORMAT_UNKNOWN) {
        ULONG depth = IGraphics->GetBitMapAttr(data->publicScreen->RastPort.BitMap, BMA_DEPTH);
        current_mode.format = OS4_FormatForDepth(depth);
    }

    /* OS4 has no multi-monitor support */
    SDL_zero(display);
    display.desktop_mode = current_mode;
    display.current_mode = current_mode;
    display.driverdata = displaydata;
    displaydata->screen = NULL;

    SDL_AddVideoDisplay(&display, SDL_FALSE);

    return 0;
}

int OS4_GetDisplayBounds(_THIS, SDL_VideoDisplay *display, SDL_Rect *rect)
{
    SDL_DisplayModeData *data = (SDL_DisplayModeData *)display->current_mode.driverdata;

    rect->x = data->x;
    rect->y = data->y;
    rect->w = display->current_mode.w;
    rect->h = display->current_mode.h;

    dprintf("x %d, y %d, w %d, h %d\n", rect->x, rect->y, rect->w, rect->h);

    return 0;
}

void OS4_GetDisplayModes(_THIS, SDL_VideoDisplay *display)
{
    SDL_DisplayMode mode;
    ULONG id = INVALID_ID;

    dprintf("Called\n");

    while ((id = IGraphics->NextDisplayInfo(id)) != INVALID_ID) {

        if (OS4_GetDisplayMode(_this, id, &mode)) {
            if (mode.format != SDL_PIXELFORMAT_UNKNOWN) {
                if (!SDL_AddDisplayMode(display, &mode)) {
                    SDL_free(mode.driverdata);
                }
            } else {
                SDL_free(mode.driverdata);
            }
        } else {
            dprintf("Failed to get display mode for 0x%lX (%lu)\n", id, id);
        }
    }
}

void OS4_CloseScreen(_THIS, struct Screen *screen)
{
    if (screen) {
        SDL_VideoData *data = (SDL_VideoData *)_this->driverdata;

        if (screen != data->publicScreen) {
            dprintf("Closing screen %p\n", screen);

            if (IIntuition->CloseScreen(screen) == FALSE) {
                dprintf("Screen has open window(s), cannot close\n");
            } else {
                dprintf("Screen closed successfully\n");
            }
        } else {
            dprintf("Public screen, not closing\n");
        }

    } else {
        dprintf("NULL pointer\n");
    }
}

int OS4_SetDisplayMode(_THIS, SDL_VideoDisplay *display, SDL_DisplayMode *mode)
{
    SDL_VideoData *driverdata = (SDL_VideoData *)_this->driverdata;
    SDL_DisplayData *displaydata = (SDL_DisplayData *)display->driverdata;
    SDL_DisplayModeData *data = (SDL_DisplayModeData *)mode->driverdata;
    ULONG openError = 0;
    int bpp = SDL_BITSPERPIXEL(mode->format);

    displaydata->screen = IIntuition->OpenScreenTags(NULL,
                                                     SA_Width, mode->w,
                                                     SA_Height, mode->h,
                                                     SA_Depth, bpp,
                                                     SA_DisplayID, data->modeid,
                                                     SA_Quiet, TRUE,
                                                     SA_Title, driverdata->appName,
                                                     SA_ShowTitle, FALSE,
                                                     SA_ErrorCode, &openError,
                                                     SA_LikeWorkbench, TRUE,
                                                     SA_Compositing, FALSE,
                                                     SA_Behind, TRUE,
                                                     TAG_DONE);

    dprintf("Opened screen id 0x%lX (%lu): %d*%d*%d (address %p)\n",
            data->modeid, data->modeid, mode->w, mode->h, bpp, displaydata->screen);

    if (!displaydata->screen) {
        switch (openError) {
        case OSERR_NOMONITOR:
            return SDL_SetError("Monitor for display mode not available");
        case OSERR_NOCHIPS:
            return SDL_SetError("Newer custom chips required");
        case OSERR_NOMEM:
        case OSERR_NOCHIPMEM:
            return SDL_OutOfMemory();
        case OSERR_PUBNOTUNIQUE:
            return SDL_SetError("Public screen name not unique");
        case OSERR_UNKNOWNMODE:
        case OSERR_TOODEEP:
            return SDL_SetError("Unknown display mode");
        case OSERR_ATTACHFAIL:
            return SDL_SetError("Attachment failed");
        default:
            return SDL_SetError("OpenScreen failed");
        }
    }

    // Paint it black (it helps in cases where window doesn't fill the screen)
    // ...do we need a backfill hook?
    if (IGraphics->Data.LibBase->lib_Version >= 54) {
        IGraphics->RectFillColor(&displaydata->screen->RastPort, 0, 0, mode->w - 1, mode->h - 1, 0xFF000000);
    }

    return 0;
}

void OS4_QuitModes(_THIS)
{
    dprintf("Called\n");

    OS4_UnlockPubScreen(_this);
}

#endif /* SDL_VIDEO_DRIVER_AMIGAOS4 */

/* vi: set ts=4 sw=4 expandtab: */
