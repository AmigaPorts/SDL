/*
  SDL2 Video Driver -- AmigaOS 3.x (CyberGraphX)
  Internal header: structs and library base declarations.
*/

#ifndef SDL_os3video_h_
#define SDL_os3video_h_

#include "../../SDL_internal.h"
#include "../SDL_sysvideo.h"

/* AmigaOS headers */
#ifdef WARPUP
#pragma pack(push,2)
#endif
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/cybergraphics.h>
#include <cybergraphx/cybergraphics.h>
#include <graphics/displayinfo.h>
#include <intuition/screens.h>
#include <intuition/intuition.h>
#include <exec/types.h>
#ifdef WARPUP
#pragma pack(pop)
#endif

/*
 * Library bases.
 * IntuitionBase and GfxBase are declared by <proto/intuition.h> and
 * <proto/graphics.h> as their specific struct types (struct IntuitionBase *,
 * struct GfxBase *). Do not redeclare them here.
 * CyberGfxBase is declared by <proto/cybergraphics.h> as struct Library *.
 */

/* Per-display driver data */
typedef struct OS3_DisplayData {
    ULONG modeID;    /* CyberGraphX display mode ID for this display */
    int   width;     /* display width in pixels */
    int   height;    /* display height in pixels */
    int   depth;     /* display depth in bits */
    struct Screen *fullscreen_screen; /* custom screen for fullscreen mode (NULL = WB) */
} OS3_DisplayData;

/* Per-window driver data */
typedef struct OS3_WindowData {
    struct Window *window;    /* Intuition window */
    struct Screen *screen;    /* Intuition screen (NULL if using WB screen) */
    int            is_fullscreen; /* non-zero if we own the screen */
    SDL_Surface   *workbench_pens; /* indexed copy for a planar public screen */
    /* AGA palette shadow for dirty detection (used when CyberGfxBase == NULL) */
    SDL_Color      aga_palette[256];
    int            aga_palette_set; /* 0 = never synced */
    struct OS3_Icon *icon;
    Uint32         icon_ticks;
    SDL_Rect       restore;
    struct OS3_Drops *drops;
    SDL_bool       accept_drops;
    int            flash_steps;
    SDL_bool       flash_on;
    Uint32         flash_ticks;
#if defined(WARPUP)
    struct BitMap *picture;
    SDL_bool       no_direct;
    int            card_bytes;
    SDL_bool       picture_whole;
#endif
#if defined(SDL_AMIGAOS3_MINIGL)
    int            is_opengl;     /* SDL_WINDOW_OPENGL window */
    int            external_window; /* native Window and screen belong to caller */
    int            gl_width, gl_height; /* current MiniGL drawable size */
    void          *gl_context;    /* MiniGL context associated with this SDL window */
#endif
} OS3_WindowData;

#if defined(WARPUP)
extern int WOS_DrawWindow(OS3_WindowData *data, const SDL_Surface *surface, const SDL_Rect *rects, int numrects);
extern int WOS_DrawBitMap(OS3_WindowData *data, struct BitMap *bm, const SDL_Surface *surface);
extern void WOS_QuitDraw(OS3_WindowData *data);
extern SDL_bool WOS_Use16Bit(SDL_Window *window, int w, int h);
extern SDL_bool WOS_Is16BitWorkbench(void);
#endif

/* Bootstrap entry -- wired into SDL_VideoBootStrap array */
extern VideoBootStrap OS3_bootstrap;

#endif /* SDL_os3video_h_ */
