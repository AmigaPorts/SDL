/*
  SDL2 Video Driver -- AmigaOS 3.x (CyberGraphX)
  Mouse/cursor backend: SetPointer-based cursor management.

  Amiga hardware sprites: 16px wide max, 2 bitplanes (4 colors: transparent + 3).
  Sprite data must be in CHIP RAM (ADCD ch.10).
  Sprite 0 (Intuition pointer) uses color registers 17, 18, 19.

  References:
    ADCD: 10-custom-pointer-the-sprite-data-structure.md
    ADCD: 4-sprite-hardware-summary-of-sprite-color-registers.md
    ADCD: intuition-library-setpointer-2.md
*/

#include "../../SDL_internal.h"

#if SDL_VIDEO_DRIVER_AMIGAOS3

#ifdef WARPUP
#pragma pack(push,2)
#endif
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <exec/types.h>
#include <exec/memory.h>
#ifdef WARPUP
#pragma pack(pop)
#endif

#include "SDL_os3video.h"
#include "SDL_os3mouse.h"
#include "SDL_os3mouse_68k.h"
#include "SDL_os3services_68k.h"
#include "SDL_os3pointers.h"
#include "SDL_os3events.h"
#if defined(WARPUP)
#include "../warpos/SDL_wosevents.h"
#endif
#include "../../events/SDL_mouse_c.h"
#include "../../events/default_cursor.h"

/* Driver data stored in SDL_Cursor->driverdata */
typedef struct {
    UWORD *sprite_data;   /* CHIP RAM sprite image */
    ULONG  alloc_size;    /* Size of CHIP RAM allocation (for FreeMem) */
    int    width;         /* Sprite width (max 16) */
    int    height;        /* Sprite height */
    int    hot_x;         /* Hot spot X */
    int    hot_y;         /* Hot spot Y */
    Uint32 colors[3];     /* Chosen palette colors as 0x00RRGGBB */
    int    num_colors;
    int    pens[3];
} OS3_CursorData;

/* Forward declarations */
static SDL_Cursor *OS3_CreateCursor(SDL_Surface *surface, int hot_x, int hot_y);
static SDL_Cursor *OS3_CreateSystemCursor(SDL_SystemCursor id);
static int  OS3_ShowCursor(SDL_Cursor *cursor);
static void OS3_FreeCursor(SDL_Cursor *cursor);
static void OS3_WarpMouse(SDL_Window *window, int x, int y);
static int  OS3_SetRelativeMouseMode(SDL_bool enabled);

static SDL_bool relative_mouse = SDL_FALSE;

static struct {
    OS3_MouseGrab *handler;
    struct Window *window;
    SDL_Rect rect;
    UWORD what;
} mouse_grab;

static void OS3_SetMouseGrab(struct Window *iwin, const SDL_Rect *rect, UWORD what);

/* ------------------------------------------------------------------ */
/* Color reduction: find 3 most frequent non-transparent colors       */
/* ------------------------------------------------------------------ */

/* Simple histogram bucket -- we only track a small number of unique colors */
#define MAX_COLOR_BUCKETS 64

typedef struct {
    Uint32 color;   /* 0x00RRGGBB */
    int    count;
} ColorBucket;

/* Return squared distance between two RGB colors (no overflow for 8-bit) */
static Uint32 OS3_ColorDistSq(Uint32 a, Uint32 b)
{
    int dr = (int)((a >> 16) & 0xFF) - (int)((b >> 16) & 0xFF);
    int dg = (int)((a >>  8) & 0xFF) - (int)((b >>  8) & 0xFF);
    int db = (int)((a      ) & 0xFF) - (int)((b      ) & 0xFF);
    return (Uint32)(dr * dr + dg * dg + db * db);
}

/* Find the top 3 most frequent non-transparent colors in an ARGB8888 surface.
   Returns the number of distinct colors found (0..3). */
static int OS3_FindTopColors(SDL_Surface *surface, int sw, int sh,
                             Uint32 out_colors[3])
{
    ColorBucket buckets[MAX_COLOR_BUCKETS];
    int num_buckets = 0;
    int x, y, i;

    for (y = 0; y < sh; y++) {
        Uint32 *row = (Uint32 *)((Uint8 *)surface->pixels + y * surface->pitch);
        for (x = 0; x < sw; x++) {
            Uint32 px = row[x];
            Uint8 alpha = (Uint8)(px >> 24);
            Uint32 rgb;
            int found;

            if (alpha < 128) {
                continue;  /* transparent */
            }
            rgb = px & 0x00FFFFFF;

            /* Find or insert into histogram */
            found = 0;
            for (i = 0; i < num_buckets; i++) {
                /* Merge similar colors (distance < 32^2 = 1024) */
                if (OS3_ColorDistSq(buckets[i].color, rgb) < 1024) {
                    buckets[i].count++;
                    found = 1;
                    break;
                }
            }
            if (!found && num_buckets < MAX_COLOR_BUCKETS) {
                buckets[num_buckets].color = rgb;
                buckets[num_buckets].count = 1;
                num_buckets++;
            }
        }
    }

    /* Sort by count descending (simple selection sort, max 64 items) */
    for (i = 0; i < num_buckets - 1 && i < 3; i++) {
        int best = i;
        int j;
        for (j = i + 1; j < num_buckets; j++) {
            if (buckets[j].count > buckets[best].count) {
                best = j;
            }
        }
        if (best != i) {
            ColorBucket tmp = buckets[i];
            buckets[i] = buckets[best];
            buckets[best] = tmp;
        }
    }

    /* Output top 3 */
    {
        int result = (num_buckets < 3) ? num_buckets : 3;
        for (i = 0; i < result; i++) {
            out_colors[i] = buckets[i].color;
        }
        return result;
    }
}

/* ------------------------------------------------------------------ */
/* ARGB8888 surface -> Amiga sprite data in CHIP RAM                  */
/* ------------------------------------------------------------------ */

/* Map a single ARGB pixel to sprite color index 0-3.
   0 = transparent, 1/2/3 = palette colors. */
static int OS3_MapPixel(Uint32 px, const Uint32 palette[3], int num_colors)
{
    Uint8 alpha = (Uint8)(px >> 24);
    Uint32 rgb;
    Uint32 best_dist;
    int best_idx;
    int i;

    if (alpha < 128 || num_colors == 0) {
        return 0;  /* transparent */
    }
    rgb = px & 0x00FFFFFF;
    best_dist = OS3_ColorDistSq(rgb, palette[0]);
    best_idx = 1;  /* sprite color 1 */

    for (i = 1; i < num_colors; i++) {
        Uint32 d = OS3_ColorDistSq(rgb, palette[i]);
        if (d < best_dist) {
            best_dist = d;
            best_idx = i + 1;  /* sprite colors are 1-based */
        }
    }
    return best_idx;
}

/* Build Amiga sprite data from an ARGB8888 surface.
   Downsamples if source > 16px wide or > 64px tall.
   Returns CHIP RAM pointer (caller must FreeMem with returned alloc_size). */
static UWORD *OS3_BuildSpriteData(SDL_Surface *surface, int hot_x, int hot_y,
                                   const Uint32 palette[3], int num_colors,
                                   int *out_w, int *out_h,
                                   int *out_hot_x, int *out_hot_y,
                                   ULONG *out_alloc_size)
{
    int src_w = surface->w;
    int src_h = surface->h;
    int dst_w, dst_h;
    int scale_x, scale_y;
    ULONG alloc_size;
    UWORD *sprite;
    int row, col;

    /* Determine scaling */
    scale_x = 1;
    scale_y = 1;
    dst_w = src_w;
    dst_h = src_h;

    while (dst_w > 16) {
        scale_x *= 2;
        dst_w = src_w / scale_x;
    }
    while (dst_h > 64) {
        scale_y *= 2;
        dst_h = src_h / scale_y;
    }
    if (dst_w > 16) dst_w = 16;
    if (dst_h > 64) dst_h = 64;

    /* Sprite data: 2 control + (height * 2 bitplane words) + 2 terminator */
    alloc_size = (ULONG)((2 + dst_h * 2 + 2) * sizeof(UWORD));

    sprite = (UWORD *)AllocMem(alloc_size, MEMF_CHIP | MEMF_CLEAR);
    if (!sprite) {
        return NULL;
    }

    /* Control words are 0 (MEMF_CLEAR handles this) */
    /* sprite[0] = 0; sprite[1] = 0; */

    /* Build bitplane data -- interleaved: plane0, plane1 per line */
    for (row = 0; row < dst_h; row++) {
        UWORD plane0 = 0;
        UWORD plane1 = 0;
        int src_y = row * scale_y;
        Uint32 *src_row;

        if (src_y >= src_h) src_y = src_h - 1;
        src_row = (Uint32 *)((Uint8 *)surface->pixels + src_y * surface->pitch);

        for (col = 0; col < dst_w; col++) {
            int src_x = col * scale_x;
            int ci;
            int bit;

            if (src_x >= src_w) src_x = src_w - 1;
            ci = OS3_MapPixel(src_row[src_x], palette, num_colors);

            /* Bit position: MSB = leftmost pixel */
            bit = 15 - col;
            if (ci & 1) plane0 |= (UWORD)(1 << bit);
            if (ci & 2) plane1 |= (UWORD)(1 << bit);
        }

        sprite[2 + row * 2]     = plane0;
        sprite[2 + row * 2 + 1] = plane1;
    }

    /* Terminator words are 0 (MEMF_CLEAR handles this) */

    *out_w = dst_w;
    *out_h = dst_h;
    *out_hot_x = hot_x / scale_x;
    *out_hot_y = hot_y / scale_y;
    *out_alloc_size = alloc_size;

    return sprite;
}

/* ------------------------------------------------------------------ */
/* Set sprite 0 color registers (17, 18, 19) for the active screen    */
/* ------------------------------------------------------------------ */

static void OS3_SetSpriteColors(struct Screen *screen,
                                const Uint32 colors[3], int num_colors)
{
    struct ViewPort *vp;
    int i;

    if (!screen) return;
    vp = &screen->ViewPort;

    for (i = 0; i < num_colors && i < 3; i++) {
        ULONG r = (colors[i] >> 16) & 0xFF;
        ULONG g = (colors[i] >>  8) & 0xFF;
        ULONG b = (colors[i]      ) & 0xFF;

        /* SetRGB32 takes 32-bit left-justified fractions.
           Expand 8-bit value to full 32-bit range. */
        ULONG r32 = (r << 24) | (r << 16) | (r << 8) | r;
        ULONG g32 = (g << 24) | (g << 16) | (g << 8) | g;
        ULONG b32 = (b << 24) | (b << 16) | (b << 8) | b;

        /* Sprite 0 uses color registers 17, 18, 19 */
        SetRGB32(vp, (ULONG)(17 + i), r32, g32, b32);
    }
}

static void OS3_MatchPens(const Uint32 *colors, int num_colors,
                          const Uint32 have[3], int pens[3])
{
    static const Uint8 orders[6][3] = {
        { 1, 2, 3 }, { 1, 3, 2 }, { 2, 1, 3 }, { 2, 3, 1 }, { 3, 1, 2 }, { 3, 2, 1 }
    };
    Uint32 best = 0xFFFFFFFF;
    int o, i;

    for (o = 0; o < 6; o++) {
        Uint32 dist = 0;

        for (i = 0; i < num_colors; i++) {
            dist += OS3_ColorDistSq(colors[i], have[orders[o][i] - 1]);
        }
        if (dist < best) {
            best = dist;
            for (i = 0; i < 3; i++) {
                pens[i] = orders[o][i];
            }
        }
    }
}

static void OS3_UsePens(OS3_CursorData *data, const int pens[3])
{
    UWORD *line = data->sprite_data + 2;
    int row, i;

    if (data->pens[0] == pens[0] && data->pens[1] == pens[1] && data->pens[2] == pens[2]) {
        return;
    }

    for (row = 0; row < data->height; row++, line += 2) {
        const UWORD plane0 = line[0];
        const UWORD plane1 = line[1];
        UWORD pixels[3];
        UWORD new0 = 0;
        UWORD new1 = 0;

        pixels[0] = (UWORD)(plane0 & ~plane1);
        pixels[1] = (UWORD)(plane1 & ~plane0);
        pixels[2] = (UWORD)(plane0 & plane1);
        for (i = 0; i < 3; i++) {
            const UWORD bits = pixels[data->pens[i] - 1];

            if (pens[i] & 1) new0 |= bits;
            if (pens[i] & 2) new1 |= bits;
        }
        line[0] = new0;
        line[1] = new1;
    }

    for (i = 0; i < 3; i++) {
        data->pens[i] = pens[i];
    }
}

static void OS3_UseScreenPens(struct Screen *screen, OS3_CursorData *data)
{
    ULONG rgb[9];
    Uint32 have[3];
    int pens[3];
    int i;

    GetRGB32(screen->ViewPort.ColorMap, 17UL, 3UL, rgb);
    for (i = 0; i < 3; i++) {
        have[i] = ((rgb[i * 3] >> 24) << 16) | ((rgb[i * 3 + 1] >> 24) << 8) | (rgb[i * 3 + 2] >> 24);
    }
    OS3_MatchPens(data->colors, data->num_colors, have, pens);
    OS3_UsePens(data, pens);
}

/* ------------------------------------------------------------------ */
/* SDL_Mouse callbacks                                                */
/* ------------------------------------------------------------------ */

static SDL_Cursor *OS3_CreateCursor(SDL_Surface *surface, int hot_x, int hot_y)
{
    SDL_Cursor *cursor;
    OS3_CursorData *data;
    UWORD *sprite;
    Uint32 colors[3] = {0, 0, 0};
    int num_colors;
    int dst_w, dst_h, dst_hx, dst_hy;
    ULONG alloc_size;

    SDL_assert(surface->format->format == SDL_PIXELFORMAT_ARGB8888);

    /* Find dominant colors */
    num_colors = OS3_FindTopColors(surface, surface->w, surface->h, colors);
    if (num_colors == 0) {
        /* Fully transparent cursor -- still allocate a minimal sprite */
        num_colors = 1;
        colors[0] = 0x000000;
    }

    /* Build sprite data */
    sprite = OS3_BuildSpriteData(surface, hot_x, hot_y,
                                  colors, num_colors,
                                  &dst_w, &dst_h, &dst_hx, &dst_hy,
                                  &alloc_size);
    if (!sprite) {
        SDL_OutOfMemory();
        return NULL;
    }

    /* Allocate SDL cursor + driver data */
    cursor = (SDL_Cursor *)SDL_calloc(1, sizeof(*cursor));
    if (!cursor) {
        FreeMem(sprite, alloc_size);
        SDL_OutOfMemory();
        return NULL;
    }

    data = (OS3_CursorData *)SDL_calloc(1, sizeof(*data));
    if (!data) {
        FreeMem(sprite, alloc_size);
        SDL_free(cursor);
        SDL_OutOfMemory();
        return NULL;
    }

    data->sprite_data = sprite;
    data->alloc_size  = alloc_size;
    data->width       = dst_w;
    data->height      = dst_h;
    data->hot_x       = dst_hx;
    data->hot_y       = dst_hy;
    SDL_memcpy(data->colors, colors, sizeof(data->colors));
    data->num_colors  = num_colors;
    data->pens[0]     = 1;
    data->pens[1]     = 2;
    data->pens[2]     = 3;

    cursor->driverdata = data;
    return cursor;
}

#define OS3_POINTER_BLACK 0xFF000000
#define OS3_POINTER_WHITE 0xFFFFFFFF

static Uint32 OS3_ArrowPixel(int x, int y)
{
    const int byte = y * (DEFAULT_CWIDTH / 8) + x / 8;
    const int bit = 0x80 >> (x & 7);

    if (default_cdata[byte] & bit) {
        return OS3_POINTER_BLACK;
    }
    return (default_cmask[byte] & bit) ? OS3_POINTER_WHITE : 0;
}

static Uint32 OS3_ShapePixel(const OS3_PointerShape *shape, int x, int y)
{
    int nx, ny;

    if (shape->rows[y][x] == 'X') {
        return OS3_POINTER_BLACK;
    }
    if (shape->rows[y][x] == '.') {
        return OS3_POINTER_WHITE;
    }
    for (ny = SDL_max(y - 1, 0); ny <= SDL_min(y + 1, 15); ny++) {
        for (nx = SDL_max(x - 1, 0); nx <= SDL_min(x + 1, 15); nx++) {
            if (shape->rows[ny][nx] == 'X') {
                return OS3_POINTER_WHITE;
            }
        }
    }
    return 0;
}

static SDL_Cursor *OS3_CreateSystemCursor(SDL_SystemCursor id)
{
    const OS3_PointerShape *shape = NULL;
    SDL_Surface *surface;
    SDL_Cursor *cursor;
    int x, y, i;

    for (i = 0; i < (int)SDL_arraysize(os3_pointer_shapes); i++) {
        if (os3_pointer_shapes[i].id == id) {
            shape = &os3_pointer_shapes[i];
        }
    }

    surface = SDL_CreateRGBSurfaceWithFormat(0, 16, 16, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!surface) {
        return NULL;
    }

    for (y = 0; y < 16; y++) {
        Uint32 *row = (Uint32 *)((Uint8 *)surface->pixels + y * surface->pitch);

        for (x = 0; x < 16; x++) {
            row[x] = shape ? OS3_ShapePixel(shape, x, y) : OS3_ArrowPixel(x, y);
        }
    }

    cursor = OS3_CreateCursor(surface, shape ? shape->hot_x : DEFAULT_CHOTX,
                              shape ? shape->hot_y : DEFAULT_CHOTY);
    SDL_FreeSurface(surface);
    return cursor;
}

static struct Window *os3_pointer_window = NULL;

static void OS3_RestorePointer(const struct Window *keep)
{
    if (os3_pointer_window && os3_pointer_window != keep) {
        ClearPointer(os3_pointer_window);
        os3_pointer_window = NULL;
    }
}

void OS3_ForgetPointer(struct Window *iwin)
{
    if (os3_pointer_window == iwin) {
        os3_pointer_window = NULL;
    }
    if (mouse_grab.window == iwin) {
        OS3_SetMouseGrab(NULL, NULL, 0);
    }
}

static int OS3_ShowCursor(SDL_Cursor *cursor)
{
    SDL_Window *sdl_window;
    OS3_WindowData *wdata;
    struct Window *iwin;
    struct Screen *screen;

    sdl_window = SDL_GetMouseFocus();
    if (!sdl_window) {
        OS3_RestorePointer(NULL);
        return 0;
    }
    wdata = (OS3_WindowData *)sdl_window->driverdata;
#if defined(SDL_AMIGAOS3_MINIGL)
    if (!wdata || !wdata->window || wdata->external_window) {
#else
    if (!wdata || !wdata->window) {
#endif
        return 0;
    }
    iwin = wdata->window;
    screen = iwin->WScreen;
    OS3_RestorePointer(iwin);
    os3_pointer_window = wdata->screen ? NULL : iwin;

    if (cursor) {
        OS3_CursorData *data = (OS3_CursorData *)cursor->driverdata;

        if (!data || !data->sprite_data) {
            ClearPointer(iwin);
            return 0;
        }

        if (wdata->screen) {
            static const int own_pens[3] = { 1, 2, 3 };

            OS3_UsePens(data, own_pens);
            OS3_SetSpriteColors(screen, data->colors, 3);
        } else {
            OS3_UseScreenPens(screen, data);
        }

        /* ADCD: xOffset/yOffset are from hot spot to top-left of sprite.
           "For compatibility, the application must specify that the
           hot spot is one pixel to the left of the desired position." */
        SetPointer(iwin, data->sprite_data,
                   (WORD)data->height, (WORD)data->width,
                   (WORD)(-data->hot_x), (WORD)(-data->hot_y));
    } else {
        /* Hide cursor: set an empty 1x1 transparent sprite */
        /* Use a static CHIP RAM allocation for the empty pointer.
           Cannot use stack -- sprite data must persist and be in CHIP RAM. */
        static UWORD *empty_sprite = NULL;
        static ULONG empty_size = 0;

        if (!empty_sprite) {
            /* 2 control + 2 data (1 line) + 2 terminator = 6 words */
            empty_size = 6 * sizeof(UWORD);
            empty_sprite = (UWORD *)AllocMem(empty_size, MEMF_CHIP | MEMF_CLEAR);
        }
        if (empty_sprite) {
            SetPointer(iwin, empty_sprite, 1, 1, 0, 0);
        }
    }

    return 0;
}

static void OS3_FreeCursor(SDL_Cursor *cursor)
{
    OS3_CursorData *data;

    if (!cursor) return;

    data = (OS3_CursorData *)cursor->driverdata;
    if (data) {
        if (data->sprite_data && data->alloc_size > 0) {
            FreeMem(data->sprite_data, data->alloc_size);
        }
        SDL_free(data);
    }
    SDL_free(cursor);
}

static void OS3_WarpMouse(SDL_Window *window, int x, int y)
{
    const OS3_WindowData *data = (const OS3_WindowData *)window->driverdata;

    if (data && data->window) {
#if defined(WARPUP)
        WOS_CallMouse68k((APTR)OS3_WarpMouse68k, data->window, "input.device", x, y);
#else
        OS3_WarpMouse68k(data->window, (CONST_STRPTR)"input.device", x, y);
#endif
    }
}

void OS3_UpdateRelativeMouse(struct Window *iwin)
{
    const SDL_bool deltas = (iwin->IDCMPFlags & IDCMP_DELTAMOVE) ? SDL_TRUE : SDL_FALSE;

    if (deltas != relative_mouse) {
#if defined(WARPUP)
        WOS_CallMouse68k((APTR)OS3_SetDeltaMoves68k, iwin, IntuitionBase, relative_mouse, 0);
#else
        OS3_SetDeltaMoves68k(iwin, (APTR)IntuitionBase, relative_mouse);
#endif
    }
}

static int OS3_SetRelativeMouseMode(SDL_bool enabled)
{
    struct Window *iwin = OS3_GetFocusWindow();

    relative_mouse = enabled;
    if (iwin) {
        OS3_UpdateRelativeMouse(iwin);
    }
    return 0;
}

static void OS3_SetMouseGrab(struct Window *iwin, const SDL_Rect *rect, UWORD what)
{
    OS3_GrabJob job;

    SDL_zero(job);
    job.Device           = (CONST_STRPTR)"input.device";
    job.IntuitionLibrary = (CONST_STRPTR)"intuition.library";
    job.Name             = (STRPTR)"SDL2 mouse";
    job.Code             = (APTR)OS3_GrabHandler68k;
    job.Grab             = mouse_grab.handler;
    job.Window           = iwin;
    job.What             = what;
    if (rect) {
        const int left   = SDL_clamp(rect->x, -OS3_GRAB_FAR, OS3_GRAB_FAR);
        const int top    = SDL_clamp(rect->y, -OS3_GRAB_FAR, OS3_GRAB_FAR);
        const Sint64 right  = SDL_clamp((Sint64)rect->x + rect->w, -OS3_GRAB_FAR, OS3_GRAB_FAR);
        const Sint64 bottom = SDL_clamp((Sint64)rect->y + rect->h, -OS3_GRAB_FAR, OS3_GRAB_FAR);

        job.Left   = (WORD)left;
        job.Top    = (WORD)top;
        job.Width  = (WORD)(right - left);
        job.Height = (WORD)(bottom - top);
        mouse_grab.rect = *rect;
    } else {
        SDL_zero(mouse_grab.rect);
    }
    mouse_grab.handler = (OS3_MouseGrab *)OS3_CALL_JOB(OS3_GrabMouse68k, &job);
    mouse_grab.window  = mouse_grab.handler ? iwin : NULL;
    mouse_grab.what    = what;
}

static void OS3_StopMouseGrab(void)
{
    if (mouse_grab.handler) {
        OS3_SetMouseGrab(NULL, NULL, 0);
    }
}

struct OS3_MouseGrab *OS3_GetMouseGrab(void)
{
    return mouse_grab.handler;
}

#if !defined(WARPUP)
void OS3_KeepMouseGrab(void)
{
    if (mouse_grab.handler) {
        mouse_grab.handler->Alive = 1;
    }
}
#endif

void OS3_UpdateMouseGrab(SDL_Window *window)
{
    static SDL_bool stops_at_exit = SDL_FALSE;
    const OS3_WindowData *data = (const OS3_WindowData *)window->driverdata;
    struct Window *iwin = data ? data->window : NULL;
    const SDL_Rect *rect = NULL;
    UWORD what = 0;

    if (!iwin) {
        return;
    }
#if defined(SDL_AMIGAOS3_MINIGL)
    if (data->external_window) {
        return;
    }
#endif
    if (window->flags & SDL_WINDOW_INPUT_FOCUS) {
        if (window->mouse_rect.w > 0 && window->mouse_rect.h > 0) {
            rect = &window->mouse_rect;
            what = OS3_GRAB_AREA;
        }
        if (relative_mouse) {
            what = OS3_GRAB_BUTTONS;
            rect = NULL;
        } else if (SDL_GetMouse()->relative_mode || (window->flags & SDL_WINDOW_MOUSE_GRABBED)) {
            what = OS3_GRAB_AREA | OS3_GRAB_BUTTONS;
        }
        if (data->screen && !rect) {
            what = 0;
        }
    }

    if (!what) {
        if (mouse_grab.window == iwin) {
            OS3_SetMouseGrab(NULL, NULL, 0);
        }
        return;
    }
    if (mouse_grab.window == iwin && mouse_grab.what == what &&
        (rect ? SDL_RectEquals(rect, &mouse_grab.rect) : SDL_RectEmpty(&mouse_grab.rect))) {
        return;
    }
    if (!stops_at_exit) {
        if (atexit(OS3_StopMouseGrab) != 0) {
            return;
        }
        stops_at_exit = SDL_TRUE;
    }
    OS3_SetMouseGrab(iwin, rect, what);
}

void OS3_SetWindowMouseGrab(_THIS, SDL_Window *window, SDL_bool grabbed)
{
    OS3_UpdateMouseGrab(window);
}

void OS3_SetWindowMouseRect(_THIS, SDL_Window *window)
{
    OS3_UpdateMouseGrab(window);
}

/* ------------------------------------------------------------------ */
/* Init / Quit                                                        */
/* ------------------------------------------------------------------ */

void OS3_InitMouse(void)
{
    SDL_Mouse *mouse = SDL_GetMouse();

    mouse->CreateCursor      = OS3_CreateCursor;
    mouse->CreateSystemCursor = OS3_CreateSystemCursor;
    mouse->ShowCursor         = OS3_ShowCursor;
    mouse->FreeCursor         = OS3_FreeCursor;
    mouse->WarpMouse          = OS3_WarpMouse;
    mouse->SetRelativeMouseMode = OS3_SetRelativeMouseMode;

    SDL_SetDefaultCursor(OS3_CreateSystemCursor(SDL_SYSTEM_CURSOR_ARROW));
}

void OS3_QuitMouse(void)
{
    SDL_Mouse *mouse = SDL_GetMouse();

    /* SDL2 core frees cursors via FreeCursor callback.
       Just clear the function pointers. */
    mouse->CreateCursor       = NULL;
    mouse->CreateSystemCursor = NULL;
    mouse->ShowCursor         = NULL;
    mouse->FreeCursor         = NULL;
    mouse->WarpMouse          = NULL;
    mouse->SetRelativeMouseMode = NULL;
    relative_mouse = SDL_FALSE;
    OS3_StopMouseGrab();

    /* Note: the static empty_sprite in OS3_ShowCursor is intentionally
       NOT freed here. It is a tiny 12-byte CHIP RAM allocation that
       persists until process exit. Freeing it while SetPointer may still
       reference it risks a crash. On AmigaOS, process exit reclaims it. */
}

#endif /* SDL_VIDEO_DRIVER_AMIGAOS3 */
