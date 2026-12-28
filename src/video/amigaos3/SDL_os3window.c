/*
 * ALTERED SOURCE -- SDL2.Library-Amiga-m68K.
 *
 * This file differs from the original libSDL2-amigaos3 release at
 * https://github.com/bdgscotland/libSDL2-amigaos3
 *
 * Change: OS3_OpenWindowed honours SDL_HINT_VIDEO_AMIGAOS3_SCREEN,
 *         so the application chooses between a Workbench window
 *         and a private screen instead of the driver deciding.
 *
 * See patches/ for the change in isolation, and docs/ALTERATIONS.md
 * for the full list of files this repository modifies.
 */
/*
  SDL2 Video Driver -- AmigaOS 3.x (CyberGraphX)
  Window management: open/close Intuition windows and screens.

  Default strategy: windowed on Workbench screen.
  SDL_WINDOW_FULLSCREEN: open a custom CGX screen + borderless window.

  Reference: cybergraphx-reference.md -- Window Management section
             crash-patterns.md -- #7 (stack), #10 (large buffers)
*/

#include "../../SDL_internal.h"

#if SDL_VIDEO_DRIVER_AMIGAOS3

#ifdef WARPUP
#pragma pack(push,2)
#endif
#include <proto/dos.h>
#include <graphics/modeid.h>   /* BIDTAG_* for BestModeID (AGA mode selection) */
#include <graphics/displayinfo.h>  /* DisplayInfo, DimensionInfo for P96 fallback */
#ifdef WARPUP
#pragma pack(pop)
#endif
#include "SDL_os3video.h"
#include "SDL_os3window.h"
#include "SDL_os3window_68k.h"
#include "SDL_os3framebuffer.h"
#include "SDL_os3mouse.h"
#include "SDL_os3clipboard.h"
#include "SDL_os3services_68k.h"
#if defined(WARPUP)
#include "../warpos/SDL_wosevents.h"
#endif
#if defined(SDL_AMIGAOS3_MINIGL)
#include "SDL_os3opengl.h"
#endif
#include "../../events/SDL_dropevents_c.h"
#include "../../events/SDL_keyboard_c.h"
#include "../../events/SDL_mouse_c.h"
#include "../../events/SDL_windowevents_c.h"
#include "SDL_hints.h"
#include "SDL_keyboard.h"
#include "SDL_syswm.h"
#include "SDL_timer.h"
#if defined(WARPUP)

#define OS3_SIZE_WAIT_MS 500
#else
#define OS3_SIZE_FRAMES 25
#endif

#define OS3_MIN_SIZE 100
#define OS3_ICON_MS  100

#define OS3_FLASH_STEPS      6
#define OS3_FLASH_MS         200
#define OS3_FLASH_FOCUSED_MS 500

/*
 * Find an RTG mode >= requested size and depth by manually walking
 * the display database. Fallback for when BestCModeIDTags() fails
 * (e.g. Picasso96 without cybergraphics.library on Vampire SAGA).
 */
ULONG OS3_FindRTGMode(int want_w, int want_h, int want_depth)
{
    ULONG nextid;
    ULONG best_id = INVALID_ID;
    ULONG best_w = 0xFFFFFFFF, best_h = 0xFFFFFFFF;

    nextid = NextDisplayInfo(INVALID_ID);
    while (nextid != INVALID_ID) {
        int is_rtg = 0;
        ULONG w, h, bpp;

        if (CyberGfxBase && IsCyberModeID(nextid)) {
            w   = GetCyberIDAttr(CYBRIDATTR_WIDTH,  nextid);
            h   = GetCyberIDAttr(CYBRIDATTR_HEIGHT, nextid);
            bpp = GetCyberIDAttr(CYBRIDATTR_DEPTH,  nextid);
            is_rtg = 1;
        } else {
            struct DisplayInfo di;
            if (GetDisplayInfoData(NULL, (UBYTE *)&di, sizeof(di),
                                   DTAG_DISP, nextid)) {
                if (di.PropertyFlags & (1UL << 12)) {
                    struct DimensionInfo dim;
                    if (GetDisplayInfoData(NULL, (UBYTE *)&dim,
                            sizeof(dim), DTAG_DIMS, nextid)) {
                        w   = dim.Nominal.MaxX - dim.Nominal.MinX + 1;
                        h   = dim.Nominal.MaxY - dim.Nominal.MinY + 1;
                        bpp = dim.MaxDepth;
                        is_rtg = 1;
                    }
                }
            }
        }

        if (is_rtg && (int)w >= want_w && (int)h >= want_h &&
            (int)bpp >= want_depth) {
            /* Prefer smallest mode that fits */
            if (w < best_w || (w == best_w && h < best_h)) {
                best_w = w;
                best_h = h;
                best_id = nextid;
            }
        }
        nextid = NextDisplayInfo(nextid);
    }
    return best_id;
}

/* IDCMP flags for windowed mode */
#define OS3_IDCMP_WINDOWED \
    (IDCMP_CLOSEWINDOW   | \
     IDCMP_RAWKEY        | \
     IDCMP_MOUSEBUTTONS  | \
     IDCMP_MOUSEMOVE     | \
     IDCMP_NEWSIZE       | \
     IDCMP_CHANGEWINDOW  | \
     IDCMP_ACTIVEWINDOW  | \
     IDCMP_INACTIVEWINDOW)

/* IDCMP flags for fullscreen mode (no close gadget) */
#define OS3_IDCMP_FULLSCREEN \
    (IDCMP_RAWKEY        | \
     IDCMP_MOUSEBUTTONS  | \
     IDCMP_MOUSEMOVE     | \
     IDCMP_ACTIVEWINDOW  | \
     IDCMP_INACTIVEWINDOW)

/* Window flags for windowed mode */
#define OS3_WFLG_WINDOWED \
    (WFLG_DRAGBAR    | \
     WFLG_DEPTHGADGET| \
     WFLG_CLOSEGADGET| \
     WFLG_ACTIVATE   | \
     WFLG_RMBTRAP    | \
     WFLG_REPORTMOUSE)

/* Window flags for fullscreen mode */
#define OS3_WFLG_FULLSCREEN \
    (WFLG_BORDERLESS | \
     WFLG_ACTIVATE   | \
     WFLG_RMBTRAP    | \
     WFLG_REPORTMOUSE)

static ULONG OS3_WindowFlags(const SDL_Window *window)
{
    if (window->flags & SDL_WINDOW_BORDERLESS) {
        return OS3_WFLG_FULLSCREEN;
    }
    if (window->flags & SDL_WINDOW_RESIZABLE) {
        return OS3_WFLG_WINDOWED | WFLG_SIZEGADGET | WFLG_SIZEBBOTTOM;
    }
    return OS3_WFLG_WINDOWED;
}

static SDL_bool OS3_MayReplaceWindow(const OS3_WindowData *data)
{
#if defined(SDL_AMIGAOS3_MINIGL)
    if (data->external_window || data->is_opengl) {
        return SDL_FALSE;
    }
#endif
    return SDL_TRUE;
}

static void OS3_CallBox(struct Window *iwin, OS3_WindowBox *box, UWORD what)
{
    box->Intuition = IntuitionBase;
    box->Window    = iwin;
    box->What      = what;
    (void)OS3_CALL_JOB(OS3_WindowBox68k, box);
}

static void OS3_DropIcon(OS3_WindowData *data)
{
    if (data->icon) {
        (void)OS3_CALL_JOB(OS3_RemoveIcon68k, data->icon);
        data->icon = NULL;
    }
}

static void OS3_CallFlash(struct Window *iwin, ULONG what)
{
    OS3_FlashJob job;

    job.Intuition = IntuitionBase;
    job.Graphics  = GfxBase;
    job.Window    = iwin;
    job.What      = what;
    (void)OS3_CALL_JOB(OS3_Flash68k, &job);
}

static void OS3_StopFlash(OS3_WindowData *data)
{
    if (data->flash_on) {
        OS3_CallFlash(data->window, OS3_FLASH_NORMAL);
    }
    data->flash_on    = SDL_FALSE;
    data->flash_steps = 0;
}

static void OS3_UpdateDrops(OS3_WindowData *data, SDL_bool accept)
{
    if (accept && data->window && !data->screen && !data->drops) {
        OS3_DropPort job;

        job.WorkbenchLibrary = (CONST_STRPTR)"workbench.library";
        job.Window           = data->window;
        data->drops = (struct OS3_Drops *)OS3_CALL_JOB(OS3_AddDrops68k, &job);
    } else if (!accept && data->drops) {
        (void)OS3_CALL_JOB(OS3_RemoveDrops68k, data->drops);
        data->drops = NULL;
    }
}

static void OS3_SetLimits(OS3_WindowData *data, SDL_Window *window)
{
    OS3_WindowBox box;

    if (!data->window || data->screen || !OS3_MayReplaceWindow(data) ||
        (window->flags & (SDL_WINDOW_RESIZABLE | SDL_WINDOW_BORDERLESS)) != SDL_WINDOW_RESIZABLE) {
        return;
    }
    box.Width     = (WORD)SDL_min(window->min_w ? window->min_w : SDL_min(OS3_MIN_SIZE, window->w), 0x7000);
    box.Height    = (WORD)SDL_min(window->min_h ? window->min_h : SDL_min(OS3_MIN_SIZE, window->h), 0x7000);
    box.MaxWidth  = (WORD)SDL_min(window->max_w, 0x7000);
    box.MaxHeight = (WORD)SDL_min(window->max_h, 0x7000);
    OS3_CallBox(data->window, &box, OS3_BOX_LIMITS);
}

/* --- Internal: close window and screen, leaving driverdata allocated --- */
static void OS3_CloseWindowAndScreen(OS3_WindowData *data)
{
#if defined(SDL_AMIGAOS3_MINIGL)
    if (data->external_window) return;
#endif
    if (data->window) {
        OS3_StopFlash(data);
        OS3_UpdateDrops(data, SDL_FALSE);
        OS3_ForgetPointer(data->window);
        ClearPointer(data->window);
        CloseWindow(data->window);
        data->window = NULL;
    }
    if (data->screen) {
        /* Free CHIP RAM empty pointer if we allocated one (stored in UserData) */
        if (data->screen->UserData) {
            FreeMem(data->screen->UserData, 6 * sizeof(UWORD));
            data->screen->UserData = NULL;
        }
        CloseScreen(data->screen);
        data->screen = NULL;
    }
    data->is_fullscreen = 0;
}

/* --- Internal: open a custom screen + borderless window --- */
static int OS3_OpenScreen(OS3_WindowData *data, int w, int h,
                          ULONG modeid, int depth)
{
    struct Screen *screen;
    struct Window *iwin;

    screen = OpenScreenTags(NULL,
        SA_Title,      (ULONG)"SDL",
        SA_Quiet,      TRUE,
        SA_ShowTitle,  FALSE,
        SA_Depth,      (ULONG)depth,
        SA_DisplayID,  modeid,
        SA_Type,       CUSTOMSCREEN,
        SA_Exclusive,  TRUE,
        SA_Draggable,  FALSE,
        SA_AutoScroll, FALSE,
        TAG_DONE
    );
    if (!screen) {
        return SDL_SetError("OS3: OpenScreenTags failed for %dx%dx%d",
                            w, h, depth);
    }

    iwin = OpenWindowTags(NULL,
        WA_Left,          0,
        WA_Top,           0,
        WA_Width,         (ULONG)screen->Width,
        WA_Height,        (ULONG)screen->Height,
        WA_Flags,         (ULONG)OS3_WFLG_FULLSCREEN,
        WA_IDCMP,         (ULONG)OS3_IDCMP_FULLSCREEN,
        WA_CustomScreen,  (ULONG)screen,
        TAG_DONE
    );
    if (!iwin) {
        CloseScreen(screen);
        return SDL_SetError("OS3: OpenWindowTags failed");
    }

    data->window        = iwin;
    data->screen        = screen;
    data->is_fullscreen = 1;

    /* Hide the Intuition pointer in fullscreen to prevent flicker.
     * Sprite data must be in CHIP RAM (ADCD pitfall). */
    {
        UWORD *empty_ptr = (UWORD *)AllocMem(6 * sizeof(UWORD),
                                              MEMF_CHIP | MEMF_CLEAR);
        if (empty_ptr) {
            SetPointer(iwin, empty_ptr, 1, 1, 0, 0);
            screen->UserData = (APTR)empty_ptr;
        }
    }

    return 0;
}

/* --- Internal: find RTG mode and open fullscreen --- */
static int OS3_OpenFullscreen(OS3_WindowData *data, int w, int h)
{
    ULONG modeid;

    if (!CyberGfxBase) {
        /* AGA path: use BestModeID for native mode selection */
        modeid = BestModeID(
            BIDTAG_NominalWidth,  (ULONG)w,
            BIDTAG_NominalHeight, (ULONG)h,
            BIDTAG_Depth,         8UL,
            TAG_DONE
        );
        if (modeid == INVALID_ID) {
            return SDL_SetError("OS3: no AGA mode found for %dx%d", w, h);
        }
        return OS3_OpenScreen(data, w, h, modeid, 8);
    }

    /* RTG path: BestCModeIDTags for CyberGraphX mode */
    if (w < 640) w = 640;
    if (h < 480) h = 480;

#if defined(WARPUP)
    {
        SDL_DisplayMode mode;

        if (SDL_GetCurrentDisplayMode(0, &mode) == 0 && mode.format == SDL_PIXELFORMAT_RGB565) {
            modeid = BestCModeIDTags(
                CYBRBIDTG_NominalWidth,  w,
                CYBRBIDTG_NominalHeight, h,
                CYBRBIDTG_Depth,         16,
                TAG_DONE
            );
            if (modeid != INVALID_ID) {
                return OS3_OpenScreen(data, w, h, modeid, 16);
            }
        }
    }
#endif

    modeid = BestCModeIDTags(
        CYBRBIDTG_NominalWidth,  w,
        CYBRBIDTG_NominalHeight, h,
        CYBRBIDTG_Depth,         32,
        TAG_DONE
    );
    if (modeid == INVALID_ID) {
        modeid = BestCModeIDTags(
            CYBRBIDTG_NominalWidth,  640,
            CYBRBIDTG_NominalHeight, 480,
            CYBRBIDTG_Depth,         16,
            TAG_DONE
        );
    }
    if (modeid == INVALID_ID) {
        /* P96/SAGA fallback: BestCModeIDTags may fail without
           cybergraphics.library. Walk modes manually. */
        modeid = OS3_FindRTGMode(w, h, 16);
    }
    if (modeid == INVALID_ID) {
        return SDL_SetError("OS3: no suitable RTG fullscreen mode found");
    }

    return OS3_OpenScreen(data, w, h, modeid, 32);
}

/* --- Internal: open a windowed window on WB or custom screen --- */
static int OS3_OpenWindowed(OS3_WindowData *data, SDL_Window *window)
{
    struct Window *iwin;
    int use_wb = 0;
    int xpos, ypos;
    const char *hint;
    int force_wb = 0, force_screen = 0;

    /*
     * SDL_HINT_VIDEO_AMIGAOS3_SCREEN lets the APPLICATION say where its
     * window goes, rather than this driver deciding on its behalf.
     *
     *   "workbench"  -- open on the Workbench public screen, skipping the
     *                   capability sniffing below
     *   "screen"     -- always open our own screen
     *   "auto"/unset -- existing behaviour: Workbench when the probe says
     *                   it is usable, our own screen otherwise
     *
     * The probe is a heuristic and it is demonstrably wrong in at least
     * one real case: on a Picasso96 Workbench it declines a screen that
     * SDL 1.2 windows onto quite happily. A heuristic nobody can override
     * is a policy baked into the driver, so it stays as the DEFAULT and
     * the application gets the last word.
     */
    hint = SDL_GetHint(SDL_HINT_VIDEO_AMIGAOS3_SCREEN);
    if (hint) {
        force_wb     = (SDL_strcasecmp(hint, "workbench") == 0);
        force_screen = (SDL_strcasecmp(hint, "screen") == 0);
    }

    if (force_screen) {
        return OS3_OpenFullscreen(data, window->w, window->h);
    }

    if (!CyberGfxBase) {
        /* AGA: always open a custom fullscreen screen.
         * No windowed mode on AGA (no chunky WB screen to open on).
         * "workbench" cannot be honoured here: there is no blit path for
         * an ARGB surface into a window on a planar screen. */
        return OS3_OpenFullscreen(data, window->w, window->h);
    }

    /* RTG path: check if Workbench is suitable */
    {
        struct Screen *wbscreen = LockPubScreen(NULL);
        if (wbscreen) {
            struct BitMap *bm = wbscreen->RastPort.BitMap;
            ULONG is_cyber = GetCyberMapAttr(bm, CYBRMATTR_ISCYBERGFX);
            /* If GetCyberMapAttr fails (P96 without CGX), check if WB
               screen depth >= 15 as a proxy for RTG */
            if (!is_cyber && GetBitMapAttr(bm, BMA_DEPTH) >= 15) {
                is_cyber = 1;
            }
            if (is_cyber && window->w <= (int)wbscreen->Width &&
                window->h <= (int)wbscreen->Height) {
                use_wb = 1;
            }
            /* Asked for Workbench explicitly: a public screen existing is
             * the only precondition we still insist on. */
            if (force_wb) {
                use_wb = 1;
            }
            UnlockPubScreen(NULL, wbscreen);
        }
    }

    if (use_wb) {
        xpos = (window->x == SDL_WINDOWPOS_CENTERED ||
                window->x == SDL_WINDOWPOS_UNDEFINED) ? 32 : window->x;
        ypos = (window->y == SDL_WINDOWPOS_CENTERED ||
                window->y == SDL_WINDOWPOS_UNDEFINED) ? 32 : window->y;

        iwin = OpenWindowTags(NULL,
            WA_Left,          (ULONG)xpos,
            WA_Top,           (ULONG)ypos,
            WA_InnerWidth,    (ULONG)window->w,
            WA_InnerHeight,   (ULONG)window->h,
            WA_Flags,         OS3_WindowFlags(window),
            WA_IDCMP,         (ULONG)OS3_IDCMP_WINDOWED,
            WA_PubScreen,     (ULONG)NULL,
            WA_GimmeZeroZero, TRUE,
            (window->flags & SDL_WINDOW_BORDERLESS) ? TAG_IGNORE : WA_Title, (ULONG)(window->title ? window->title : "SDL"),
            TAG_DONE
        );
        if (!iwin) {
            return SDL_SetError("OS3: OpenWindowTags (WB) failed");
        }
        data->window        = iwin;
        data->screen        = NULL;
        data->is_fullscreen = 0;
        OS3_SetLimits(data, window);
        OS3_UpdateDrops(data, data->accept_drops);
        SDL_SendWindowEvent(window, SDL_WINDOWEVENT_MOVED, iwin->LeftEdge, iwin->TopEdge);
    } else {
        /* Open our own RTG screen + window.
         * PERF FIX (PDR-015 OpenTTD): use EXACT requested size for the screen
         * instead of +64 padding. The padding caused BestCModeIDTags to pick
         * the next-bigger Picasso96 mode (640+64=704 -> 800x600) which made
         * window->Width != surface->w, forcing UpdateWindowFramebuffer down
         * the BitMapScale path instead of the LockBitMap fast-path memcpy.
         * For OpenTTD this was ~30 ms / frame extra. Real fix is to use the
         * exact size and let the LockBitMap branch fire. */
        ULONG modeid;
        int scrw = window->w;
        int scrh = window->h;

        modeid = BestCModeIDTags(
            CYBRBIDTG_NominalWidth,  scrw,
            CYBRBIDTG_NominalHeight, scrh,
            CYBRBIDTG_Depth,         32,
            TAG_DONE
        );
        if (modeid == INVALID_ID) {
            modeid = BestCModeIDTags(
                CYBRBIDTG_NominalWidth,  640,
                CYBRBIDTG_NominalHeight, 480,
                CYBRBIDTG_Depth,         16,
                TAG_DONE
            );
        }
        if (modeid == INVALID_ID) {
            /* P96/SAGA fallback */
            modeid = OS3_FindRTGMode(scrw, scrh, 16);
        }
        if (modeid == INVALID_ID) {
            return SDL_SetError("OS3: no RTG mode found for windowed");
        }

        return OS3_OpenScreen(data, scrw, scrh, modeid, 32);
    }
    return 0;
}

int OS3_CreateWindow(_THIS, SDL_Window *window)
{
    OS3_WindowData *data;
    int fullscreen;
    int rc;

    data = (OS3_WindowData *)SDL_calloc(1, sizeof(OS3_WindowData));
    if (!data) {
        return SDL_OutOfMemory();
    }

    fullscreen = (window->flags & SDL_WINDOW_FULLSCREEN) ? 1 : 0;

#if defined(SDL_AMIGAOS3_MINIGL)
    /* MiniGL borrows the same native window as the SDL window backend. */
    data->is_opengl = (window->flags & SDL_WINDOW_OPENGL) != 0;
    if (data->is_opengl && !CyberGfxBase) {
        SDL_free(data);
        return SDL_SetError("OS3: MiniGL requires an RTG display");
    }
#endif

    if (fullscreen || (window->is_hiding && OS3_MayReplaceWindow(data))) {
        rc = 0;
    } else {
        rc = OS3_OpenWindowed(data, window);
    }

    if (rc < 0) {
        SDL_free(data);
        return rc;
    }

    window->driverdata = data;
    return 0;
}

#if defined(SDL_AMIGAOS3_MINIGL)
int OS3_CreateWindowFrom(_THIS, SDL_Window *window, const void *native)
{
    struct Window *iwin = (struct Window *)native;
    OS3_WindowData *data;
    SDL_Window *other;
    int w, h;

    if (!iwin || !iwin->WScreen || !iwin->RPort || !iwin->RPort->BitMap)
        return SDL_SetError("OS3: SDL_CreateWindowFrom requires a live Intuition Window");
    if (!(window->flags & SDL_WINDOW_OPENGL))
        return SDL_SetError("OS3: set SDL_HINT_VIDEO_FOREIGN_WINDOW_OPENGL before wrapping a window");
    if (!CyberGfxBase || GetBitMapAttr(iwin->RPort->BitMap, BMA_DEPTH) <= 8)
        return SDL_SetError("OS3: foreign OpenGL windows require a true-color RTG display");
    for (other = _this->windows; other; other = other->next) {
        data = (OS3_WindowData *)other->driverdata;
        if (data && data->window == iwin)
            return SDL_SetError("OS3: native window already has an SDL wrapper");
    }
    w = iwin->Width - iwin->BorderLeft - iwin->BorderRight;
    h = iwin->Height - iwin->BorderTop - iwin->BorderBottom;
    if (w <= 0 || h <= 0)
        return SDL_SetError("OS3: native window has no drawable client area");
    data = (OS3_WindowData *)SDL_calloc(1, sizeof(*data));
    if (!data) return SDL_OutOfMemory();
    data->window = iwin;
    /* screen is reserved for screens owned by SDL, never the host screen. */
    data->external_window = 1;
    data->is_opengl = 1;
    window->driverdata = data;
    window->x = iwin->LeftEdge;
    window->y = iwin->TopEdge;
    window->w = w;
    window->h = h;
    window->flags |= SDL_WINDOW_SHOWN;
    return 0;
}

SDL_bool OS3_HasFixedNativeWindow(SDL_Window *window)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;
    return data && (data->external_window || data->gl_context) ? SDL_TRUE : SDL_FALSE;
}
#endif

void OS3_SetWindowFullscreen(_THIS, SDL_Window *window,
                             SDL_VideoDisplay *display, SDL_bool fullscreen)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;
    OS3_DisplayData *disp_data = display ? (OS3_DisplayData *)display->driverdata : NULL;
    struct Window *iwin;

#if defined(SDL_AMIGAOS3_MINIGL)
    if (!data || data->external_window || window->is_destroying) {
        return;
    }

    /* Never replace a native window while a context is borrowing it. */
    if (data->gl_context) {
        /* Keep the ownership state established when the window was opened. */
#if defined(SDL_VIDEO_OPENGL)
        if (data->gl_context && data->window) {
            int iw = data->window->Width - data->window->BorderLeft - data->window->BorderRight;
            int ih = data->window->Height - data->window->BorderTop - data->window->BorderBottom;
            if (iw > 0 && ih > 0) {
                OS3_GL_ResizeWindow(_this, window, iw, ih);
            }
        }
#endif
        return;
    }
#else
    if (!data || window->is_destroying) {
        return;
    }
#endif

    if (!fullscreen) {
        SDL_SendWindowEvent(window, SDL_WINDOWEVENT_RESIZED, window->windowed.w, window->windowed.h);
        SDL_SendWindowEvent(window, SDL_WINDOWEVENT_MOVED, window->windowed.x, window->windowed.y);
    }

    /* Destroy framebuffer -- it will be recreated on next
     * UpdateWindowFramebuffer with the new window's RastPort */
    OS3_DestroyWindowFramebuffer(_this, window);

    /* Close existing window (but NOT the display's fullscreen screen --
     * that's managed by SetDisplayMode) */
    if (data->window) {
        OS3_StopFlash(data);
        OS3_UpdateDrops(data, SDL_FALSE);
        OS3_ForgetPointer(data->window);
        ClearPointer(data->window);
        CloseWindow(data->window);
        data->window = NULL;
        SDL_ResetKeyboard();
    }
    /* Close any screen WE own (from windowed custom screen path) */
    if (data->screen && (!disp_data || data->screen != disp_data->fullscreen_screen)) {
        if (data->screen->UserData) {
            FreeMem(data->screen->UserData, 6 * sizeof(UWORD));
            data->screen->UserData = NULL;
        }
        CloseScreen(data->screen);
    }
    data->screen = NULL;
    data->is_fullscreen = 0;

    if (fullscreen && disp_data && disp_data->fullscreen_screen) {
        /* SetDisplayMode already opened a screen at the right resolution.
         * Open a borderless window filling that screen. */
        struct Screen *screen = disp_data->fullscreen_screen;

        iwin = OpenWindowTags(NULL,
            WA_Left,          0,
            WA_Top,           0,
            WA_Width,         (ULONG)screen->Width,
            WA_Height,        (ULONG)screen->Height,
            WA_Flags,         (ULONG)OS3_WFLG_FULLSCREEN,
            WA_IDCMP,         (ULONG)OS3_IDCMP_FULLSCREEN,
            WA_CustomScreen,  (ULONG)screen,
            TAG_DONE
        );
        if (iwin) {
            UWORD *empty_ptr;
            data->window = iwin;
            data->screen = screen;
            data->is_fullscreen = 1;

            /* Hide pointer in fullscreen (same reason as OS3_OpenFullscreen) */
            empty_ptr = (UWORD *)AllocMem(6 * sizeof(UWORD), MEMF_CHIP | MEMF_CLEAR);
            if (empty_ptr) {
                SetPointer(iwin, empty_ptr, 1, 1, 0, 0);
                screen->UserData = (APTR)empty_ptr;
            }

            /* Do NOT send SDL_WINDOWEVENT_RESIZED to screen size.
             * Keep SDL window at the game's logical size (e.g. 320x200).
             * The framebuffer stays small and ScalePixelArray in
             * UpdateWindowFramebuffer handles upscaling to the
             * actual Intuition window/screen size. */
        } else {
            /* Fallback to windowed */
            OS3_OpenWindowed(data, window);
        }
    } else if (fullscreen) {
        /* No display screen available -- use our own fullscreen */
        OS3_OpenFullscreen(data, display ? display->current_mode.w : window->w,
                           display ? display->current_mode.h : window->h);
    } else if (!window->is_hiding && !(window->flags & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED))) {
        /* Leaving fullscreen -- reopen windowed */
        OS3_OpenWindowed(data, window);
    }
}

void OS3_DestroyWindow(_THIS, SDL_Window *window)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;

    if (!data) {
        return;
    }

    /* Destroy framebuffer surface first */
    OS3_DestroyWindowFramebuffer(_this, window);

#if defined(SDL_AMIGAOS3_MINIGL) && defined(SDL_VIDEO_OPENGL)
    if (data->gl_context) {
        /* Context must be deleted while its borrowed native window is live. */
        OS3_GL_DeleteContext(_this, (SDL_GLContext)data->gl_context);
    }
#endif
    OS3_DropIcon(data);
    /* Close window before screen -- mandatory order per ADCD */
    OS3_CloseWindowAndScreen(data);

    SDL_free(data);
    window->driverdata = NULL;
}

void OS3_SetWindowTitle(_THIS, SDL_Window *window)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;

#if defined(SDL_AMIGAOS3_MINIGL)
    if (!data || !data->window || data->external_window) {
#else
    if (!data || !data->window) {
#endif
        return;
    }

    if ((window->flags & SDL_WINDOW_BORDERLESS) && !data->screen) {
        return;
    }

    /* SetWindowTitles: NULL means "do not change". Pass ~0 for icon title. */
    SetWindowTitles(data->window,
                    (CONST_STRPTR)(window->title ? window->title : ""),
                    (CONST_STRPTR)~0UL);   /* ~0 = leave icon title unchanged */
}

static ULONG OS3_CallSizeWindow(struct Window *iwin, ULONG size)
{
#if defined(WARPUP)
    return WOS_CallMouse68k((APTR)OS3_SizeWindow68k, iwin, IntuitionBase, (LONG)size, 0);
#else
    return OS3_SizeWindow68k(iwin, (APTR)IntuitionBase, size);
#endif
}

void OS3_FinishWindowSize(SDL_Window *window)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;

#if defined(SDL_AMIGAOS3_MINIGL)
    if (data->external_window) {
        return;
    }
#endif
    OS3_CallSizeWindow(data->window, 0);
}

void OS3_SetWindowSize(_THIS, SDL_Window *window)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;
    SDL_bool replace;
    ULONG size, wanted;
#if defined(WARPUP)
    Uint32 timeout;
#else
    int frames = 0;
#endif

    if (!data || !data->window) {
        return;
    }

    replace = (data->screen || window->w > data->window->WScreen->Width ||
               window->h > data->window->WScreen->Height) ? SDL_TRUE : SDL_FALSE;

#if defined(SDL_AMIGAOS3_MINIGL)
    if (data->external_window) {
        return;
    }
    if (data->gl_context) {
        replace = SDL_FALSE;
    }
#endif

    if (replace) {
        OS3_SetWindowFullscreen(_this, window, SDL_GetDisplayForWindow(window), SDL_FALSE);
        if (!data->window) {
            OS3_OpenFullscreen(data, window->w, window->h);
        }
        return;
    }

    size = ((ULONG)SDL_min(window->w, 0x7FFF) << 16) | (ULONG)SDL_min(window->h, 0x7FFF);
    wanted = OS3_CallSizeWindow(data->window, size);
#if defined(WARPUP)
    timeout = SDL_GetTicks() + OS3_SIZE_WAIT_MS;
    while ((size = OS3_CallSizeWindow(data->window, 0)) != wanted) {
        if (SDL_TICKS_PASSED(SDL_GetTicks(), timeout)) {
            break;
        }
        SDL_Delay(10);
    }
#else
    while ((size = OS3_CallSizeWindow(data->window, 0)) != wanted && frames++ < OS3_SIZE_FRAMES) {
        WaitTOF();
    }
#endif
    if (size) {
        window->w = (int)(size >> 16);
        window->h = (int)(size & 0xFFFF);
    }
    OS3_SetLimits(data, window);
}

static SDL_bool OS3_SameBox(const OS3_WindowBox *a, const OS3_WindowBox *b)
{
    return (a->Left == b->Left && a->Top == b->Top && a->Width == b->Width && a->Height == b->Height) ? SDL_TRUE : SDL_FALSE;
}

static void OS3_SetBox(SDL_Window *window, int x, int y, int w, int h)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;
    OS3_WindowBox wanted, now;
#if defined(WARPUP)
    Uint32 timeout;
#else
    int frames = 0;
#endif

    wanted.Left   = (WORD)SDL_clamp(x, -0x7000, 0x7000);
    wanted.Top    = (WORD)SDL_clamp(y, -0x7000, 0x7000);
    wanted.Width  = (WORD)SDL_min(w, 0x7000);
    wanted.Height = (WORD)SDL_min(h, 0x7000);
    OS3_CallBox(data->window, &wanted, OS3_BOX_CHANGE);
    OS3_CallBox(data->window, &now, OS3_BOX_ASK);
#if defined(WARPUP)
    timeout = SDL_GetTicks() + OS3_SIZE_WAIT_MS;
    while (!OS3_SameBox(&now, &wanted) && !SDL_TICKS_PASSED(SDL_GetTicks(), timeout)) {
        SDL_Delay(10);
        OS3_CallBox(data->window, &now, OS3_BOX_ASK);
    }
#else
    while (!OS3_SameBox(&now, &wanted) && frames++ < OS3_SIZE_FRAMES) {
        WaitTOF();
        OS3_CallBox(data->window, &now, OS3_BOX_ASK);
    }
#endif
    SDL_SendWindowEvent(window, SDL_WINDOWEVENT_MOVED, now.Left, now.Top);
    SDL_SendWindowEvent(window, SDL_WINDOWEVENT_RESIZED, now.Width, now.Height);
}

int OS3_SetWindowInputFocus(_THIS, SDL_Window *window)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;

    if (!data || !data->window) {
        return SDL_SetError("OS3: the window is not open");
    }
    ActivateWindow(data->window);
    return 0;
}

void OS3_SetWindowPosition(_THIS, SDL_Window *window)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;

    if (!data || !data->window || data->screen) {
        return;
    }
#if defined(SDL_AMIGAOS3_MINIGL)
    if (data->external_window) {
        return;
    }
#endif
    OS3_SetBox(window, window->x, window->y, window->w, window->h);
}

void OS3_SetWindowLimits(_THIS, SDL_Window *window)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;

    if (data) {
        OS3_SetLimits(data, window);
    }
}

int OS3_GetWindowBordersSize(_THIS, SDL_Window *window, int *top, int *left, int *bottom, int *right)
{
    const OS3_WindowData *data = (const OS3_WindowData *)window->driverdata;

    if (!data || !data->window) {
        return SDL_SetError("OS3: the window is not open");
    }
    *top    = data->window->BorderTop;
    *left   = data->window->BorderLeft;
    *bottom = data->window->BorderBottom;
    *right  = data->window->BorderRight;
    return 0;
}

static void OS3_PutAway(SDL_Window *window)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;

    if (SDL_GetMouseFocus() == window) {
        SDL_SetMouseFocus(NULL);
    }
    if (SDL_GetKeyboardFocus() == window) {
        SDL_SetKeyboardFocus(NULL);
    }
    OS3_CloseWindowAndScreen(data);
}

static void OS3_BringBack(SDL_Window *window)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;

    if (data->window || (window->flags & SDL_WINDOW_FULLSCREEN) || OS3_OpenWindowed(data, window) < 0) {
        return;
    }
#if defined(WARPUP)
    data->picture_whole = SDL_FALSE;
#endif
    if (window->surface_valid) {
        SDL_UpdateWindowSurface(window);
    }
    SDL_SendWindowEvent(window, SDL_WINDOWEVENT_EXPOSED, 0, 0);
}

static void OS3_ChangeFrame(SDL_Window *window)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;

    if (!data || !data->window || data->screen || !OS3_MayReplaceWindow(data)) {
        return;
    }
    if (SDL_GetMouseFocus() == window) {
        SDL_SetMouseFocus(NULL);
    }
    SDL_ResetKeyboard();
    OS3_CloseWindowAndScreen(data);
    OS3_BringBack(window);
}

void OS3_SetWindowBordered(_THIS, SDL_Window *window, SDL_bool bordered)
{
    OS3_ChangeFrame(window);
}

void OS3_SetWindowResizable(_THIS, SDL_Window *window, SDL_bool resizable)
{
    OS3_ChangeFrame(window);
}

static void OS3_AddIcon(SDL_Window *window)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;
    char *title = OS3_ToLatin1(window->title ? window->title : "");
    OS3_IconJob job;

    job.Dos              = DOSBase;
    job.IconLibrary      = (CONST_STRPTR)"icon.library";
    job.WorkbenchLibrary = (CONST_STRPTR)"workbench.library";
    job.Drawer           = (CONST_STRPTR)"PROGDIR:";
    job.Title            = (CONST_STRPTR)(title ? title : "");
    data->icon       = (struct OS3_Icon *)OS3_CALL_JOB(OS3_AddIcon68k, &job);
    data->icon_ticks = SDL_GetTicks() + OS3_ICON_MS;
    SDL_free(title);
}

void OS3_MinimizeWindow(_THIS, SDL_Window *window)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;

    if (!data || !data->window || data->icon || window->is_hiding || !OS3_MayReplaceWindow(data)) {
        return;
    }
    OS3_AddIcon(window);
    if (!data->icon) {
        SDL_SetError("OS3: no icon on the Workbench");
        return;
    }
    OS3_PutAway(window);
    SDL_SendWindowEvent(window, SDL_WINDOWEVENT_MINIMIZED, 0, 0);
}

void OS3_MaximizeWindow(_THIS, SDL_Window *window)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;
    int border_w, border_h, w, h;

    if (!data || !OS3_MayReplaceWindow(data)) {
        return;
    }
    if (window->flags & SDL_WINDOW_MINIMIZED) {
        OS3_RestoreWindow(_this, window);
    }
    if (!data->window || data->screen) {
        return;
    }
    data->restore.x = window->x;
    data->restore.y = window->y;
    data->restore.w = window->w;
    data->restore.h = window->h;

    border_w = data->window->BorderLeft + data->window->BorderRight;
    border_h = data->window->BorderTop + data->window->BorderBottom;
    w = data->window->WScreen->Width - border_w;
    h = data->window->WScreen->Height - border_h;
    if (window->max_w && w > window->max_w) {
        w = window->max_w;
    }
    if (window->max_h && h > window->max_h) {
        h = window->max_h;
    }
    OS3_SetBox(window, (data->window->WScreen->Width - border_w - w) / 2,
               (data->window->WScreen->Height - border_h - h) / 2, w, h);
    SDL_SendWindowEvent(window, SDL_WINDOWEVENT_MAXIMIZED, 0, 0);
}

void OS3_RestoreWindow(_THIS, SDL_Window *window)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;

    if (!data || !OS3_MayReplaceWindow(data)) {
        return;
    }
    if (window->flags & SDL_WINDOW_MINIMIZED) {
        OS3_DropIcon(data);
        if (!(window->flags & SDL_WINDOW_HIDDEN)) {
            OS3_BringBack(window);
        }
    } else if (data->window && !data->screen && data->restore.w) {
        OS3_SetBox(window, data->restore.x, data->restore.y, data->restore.w, data->restore.h);
    }
    SDL_SendWindowEvent(window, SDL_WINDOWEVENT_RESTORED, 0, 0);
}

void OS3_CheckIcon(_THIS, SDL_Window *window)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;

    SDL_SendWindowEvent(window, SDL_WINDOWEVENT_MINIMIZED, 0, 0);
    if (SDL_TICKS_PASSED(SDL_GetTicks(), data->icon_ticks)) {
        data->icon_ticks = SDL_GetTicks() + OS3_ICON_MS;
        if (OS3_CALL_JOB(OS3_AskIcon68k, data->icon)) {
            OS3_RestoreWindow(_this, window);
        }
    }
}

void OS3_ShowWindow(_THIS, SDL_Window *window)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;

    if (!data || data->window || !OS3_MayReplaceWindow(data)) {
        return;
    }
    if (window->flags & SDL_WINDOW_MINIMIZED) {
        if (!data->icon) {
            OS3_AddIcon(window);
        }
        if (data->icon) {
            return;
        }
        SDL_SendWindowEvent(window, SDL_WINDOWEVENT_RESTORED, 0, 0);
    }
    OS3_BringBack(window);
}

void OS3_HideWindow(_THIS, SDL_Window *window)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;

    if (!data || window->is_destroying || !OS3_MayReplaceWindow(data)) {
        return;
    }
    OS3_DropIcon(data);
    if (data->window) {
        OS3_PutAway(window);
    }
}

void OS3_RaiseWindow(_THIS, SDL_Window *window)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;

#if defined(SDL_AMIGAOS3_MINIGL)
    if (!data || !data->window || data->external_window) {
#else
    if (!data || !data->window) {
#endif
        return;
    }

    WindowToFront(data->window);
    ActivateWindow(data->window);
}

int OS3_FlashWindow(_THIS, SDL_Window *window, SDL_FlashOperation operation)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;

    if (!data || (!data->window && !data->icon)) {
        return SDL_SetError("OS3: the window is not open");
    }
    OS3_StopFlash(data);
    if (operation == SDL_FLASH_CANCEL ||
        (operation == SDL_FLASH_UNTIL_FOCUSED && (window->flags & SDL_WINDOW_INPUT_FOCUS))) {
        return 0;
    }
    if (!data->window || data->screen || data->window->BorderTop == 0) {
        OS3_CallFlash(data->window, OS3_FLASH_BEEP);
        return 0;
    }
    data->flash_steps = operation == SDL_FLASH_BRIEFLY ? OS3_FLASH_STEPS : -1;
    data->flash_ticks = SDL_GetTicks();
    OS3_StepFlash(window);
    return 0;
}

void OS3_StepFlash(SDL_Window *window)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;
    const Uint32 now = SDL_GetTicks();

    if (data->flash_steps < 0 && (window->flags & SDL_WINDOW_INPUT_FOCUS)) {
        OS3_StopFlash(data);
        return;
    }
    if (!SDL_TICKS_PASSED(now, data->flash_ticks)) {
        return;
    }
    data->flash_on    = data->flash_on ? SDL_FALSE : SDL_TRUE;
    data->flash_ticks = now + (data->flash_steps < 0 ? OS3_FLASH_FOCUSED_MS : OS3_FLASH_MS);
    if (data->flash_steps > 0) {
        data->flash_steps--;
    }
    OS3_CallFlash(data->window, data->flash_on ? OS3_FLASH_INVERT : OS3_FLASH_NORMAL);
}

SDL_bool OS3_GetWindowWMInfo(_THIS, SDL_Window *window, struct SDL_SysWMinfo *info)
{
    const OS3_WindowData *data = (const OS3_WindowData *)window->driverdata;

    if (info->version.major > SDL_MAJOR_VERSION) {
        SDL_SetError("Application not compiled with SDL %d", SDL_MAJOR_VERSION);
        return SDL_FALSE;
    }
    if (!data || !data->window) {
        SDL_SetError("OS3: the window is not open");
        return SDL_FALSE;
    }
    info->subsystem = SDL_SYSWM_AMIGAOS3;
    info->info.os3.window = data->window;
    return SDL_TRUE;
}

void OS3_AcceptDragAndDrop(SDL_Window *window, SDL_bool accept)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;

    if (!data) {
        return;
    }
#if defined(SDL_AMIGAOS3_MINIGL)
    if (data->external_window) {
        return;
    }
#endif
    data->accept_drops = accept;
    OS3_UpdateDrops(data, accept);
}

void OS3_ReadDrops(SDL_Window *window)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;
    char *names = (char *)SDL_malloc(OS3_DROP_BYTES);
    SDL_bool any = SDL_FALSE;
    OS3_DropJob job;
    ULONG found;

    if (!names) {
        return;
    }
    job.Dos   = DOSBase;
    job.Names = (STRPTR)names;
    do {
        const char *name = names;
        LONG i;

        job.Drops = data->drops;
        if (!job.Drops) {
            break;
        }
        job.Count = 0;
        found = OS3_CALL_JOB(OS3_ReadDrop68k, &job);
        for (i = 0; i < job.Count; i++) {
            SDL_SendDropFile(window, name);
            name += SDL_strlen(name) + 1;
            any = SDL_TRUE;
        }
        if (any && (found & OS3_DROP_READ)) {
            SDL_SendDropComplete(window);
            any = SDL_FALSE;
        }
    } while (found & OS3_DROP_MORE);
    SDL_free(names);
}

#endif /* SDL_VIDEO_DRIVER_AMIGAOS3 */
