#include "../../SDL_internal.h"

#if SDL_VIDEO_DRIVER_AMIGAOS3 && defined(WARPUP)

#include "../amigaos3/SDL_os3video.h"

#pragma pack(push,2)
#include <powerpc/powerpc.h>
#include <powerpc/powerpc_protos.h>
#pragma pack(pop)

#include "SDL_wosdraw.h"
#include "SDL_wosshow.h"

extern void WOS_LockDraw68k(void);
extern void WOS_UnlockDraw68k(void);

typedef union WOS_Line {
    Uint32 w[8];
    double f[4];
} WOS_Line;

SDL_FORCE_INLINE Uint32 WOS_TwoPixels16(Uint32 a, Uint32 b, const SDL_bool swap)
{
    const Uint32 v = ((a & 0x00F80000) << 8) | ((a & 0x0000FC00) << 11) | ((a & 0x000000F8) << 13) |
                     ((b & 0x00F80000) >> 8) | ((b & 0x0000FC00) >> 5) | ((b & 0x000000F8) >> 3);

    return swap ? (((v & 0x00FF00FF) << 8) | ((v >> 8) & 0x00FF00FF)) : v;
}

SDL_FORCE_INLINE void WOS_CopyRow16(Uint16 *dst, const Uint32 *src, int n, const SDL_bool swap)
{
    double *d;
    WOS_Line line;
    int i;

    if (n > 0 && ((size_t)dst & 2)) {
        *dst++ = (Uint16)WOS_TwoPixels16(0, *src++, swap);
        n--;
    }
    if (n > 1 && ((size_t)dst & 4)) {
        *(Uint32 *)dst = WOS_TwoPixels16(src[0], src[1], swap);
        dst += 2;
        src += 2;
        n -= 2;
    }
    d = (double *)dst;
    for (; n >= 16; n -= 16, src += 16, d += 4) {
        __builtin_prefetch(src + 24);
        __builtin_prefetch(src + 32);
        for (i = 0; i < 8; i++) {
            line.w[i] = WOS_TwoPixels16(src[i * 2], src[i * 2 + 1], swap);
        }
        d[0] = line.f[0];
        d[1] = line.f[1];
        d[2] = line.f[2];
        d[3] = line.f[3];
    }
    dst = (Uint16 *)d;
    for (; n > 1; n -= 2, src += 2, dst += 2) {
        *(Uint32 *)dst = WOS_TwoPixels16(src[0], src[1], swap);
    }
    if (n > 0) {
        *dst = (Uint16)WOS_TwoPixels16(0, *src, swap);
    }
}

SDL_FORCE_INLINE Uint32 WOS_SwapTwo565(Uint32 v)
{
    v = __builtin_bswap32(v);
    return (v << 16) | (v >> 16);
}

static void WOS_SwapRow565(Uint16 *dst, const Uint16 *src, int n)
{
    double *d;
    const Uint32 *s;
    WOS_Line line;
    int i;

    if (n > 0 && ((size_t)dst & 2)) {
        *dst++ = (Uint16)WOS_SwapTwo565(*src++);
        n--;
    }
    if (n > 1 && ((size_t)dst & 4)) {
        *(Uint32 *)dst = WOS_SwapTwo565(*(const Uint32 *)src);
        dst += 2;
        src += 2;
        n -= 2;
    }
    d = (double *)dst;
    s = (const Uint32 *)src;
    for (; n >= 16; n -= 16, s += 8, d += 4) {
        __builtin_prefetch(s + 16);
        for (i = 0; i < 8; i++) {
            line.w[i] = WOS_SwapTwo565(s[i]);
        }
        d[0] = line.f[0];
        d[1] = line.f[1];
        d[2] = line.f[2];
        d[3] = line.f[3];
    }
    dst = (Uint16 *)d;
    src = (const Uint16 *)s;
    for (; n > 1; n -= 2, src += 2, dst += 2) {
        *(Uint32 *)dst = WOS_SwapTwo565(*(const Uint32 *)src);
    }
    if (n > 0) {
        *dst = (Uint16)WOS_SwapTwo565(*src);
    }
}

void WOS_CopyRect565(Uint8 *dst, int dst_pitch, const Uint8 *src, int src_pitch, int w, int h, ULONG pixfmt)
{
    for (; h > 0; h--, dst += dst_pitch, src += src_pitch) {
        if (pixfmt == PIXFMT_RGB16PC) {
            WOS_SwapRow565((Uint16 *)dst, (const Uint16 *)src, w);
        } else {
            SDL_memcpy(dst, src, w * 2);
        }
    }
}

static int WOS_BytesPerPixel(ULONG pixfmt)
{
    switch (pixfmt) {
    case PIXFMT_RGB16:
    case PIXFMT_RGB16PC:
        return 2;
    case PIXFMT_ARGB32:
    case PIXFMT_BGRA32:
        return 4;
    default:
        return 0;
    }
}

void WOS_CopyRect(Uint8 *dst, int dst_pitch, const Uint8 *src, int src_pitch, int w, int h, ULONG pixfmt)
{
    int x;

    for (; h > 0; h--, dst += dst_pitch, src += src_pitch) {
        switch (pixfmt) {
        case PIXFMT_RGB16:
            WOS_CopyRow16((Uint16 *)dst, (const Uint32 *)src, w, SDL_FALSE);
            break;
        case PIXFMT_RGB16PC:
            WOS_CopyRow16((Uint16 *)dst, (const Uint32 *)src, w, SDL_TRUE);
            break;
        case PIXFMT_ARGB32:
            SDL_memcpy(dst, src, w * 4);
            break;
        case PIXFMT_BGRA32:
            for (x = 0; x < w; x++) {
                ((Uint32 *)dst)[x] = SDL_Swap32(((const Uint32 *)src)[x]);
            }
            break;
        default:
            break;
        }
    }
}

static ULONG WOS_CallDraw(APTR code, WOS_DrawJob *job)
{
    struct PPCArgs args;

    args.PP_Code      = code;
    args.PP_Offset    = 0;
    args.PP_Flags     = 0;
    args.PP_Stack     = NULL;
    args.PP_StackSize = 0;
    args.PP_Regs[PPREG_A0] = (ULONG)job;
    return Run68K(&args) == PPERR_SUCCESS ? args.PP_Regs[PPREG_D0] : 0;
}

static int WOS_DrawRects(OS3_WindowData *data, struct BitMap *bm, struct RastPort *rp, const SDL_Surface *surface,
                         int w, int h, const SDL_Rect *rects, int numrects)
{
    const SDL_Rect all = { 0, 0, w, h };
    const int from = surface->format->BytesPerPixel;
    SDL_Rect r, box = { 0, 0, 0, 0 };
    WOS_DrawJob job;
    int bpp, i;

    if (rp && !data->picture_whole) {
        rects = &all;
        numrects = 1;
    }
    for (i = 0; i < numrects; i++) {
        if (SDL_IntersectRect(&rects[i], &all, &r)) {
            SDL_UnionRect(&box, &r, &box);
        }
    }
    if (SDL_RectEmpty(&box)) {
        return SDL_TRUE;
    }

    job.CyberGfxBase = CyberGfxBase;
    job.GfxBase      = GfxBase;
    job.BitMap       = bm;
    job.RastPort     = rp;
    job.Base         = 0;
    job.Pitch        = 0;
    job.X            = box.x;
    job.Y            = box.y;
    job.W            = box.w;
    job.H            = box.h;

    if (!WOS_CallDraw((APTR)WOS_LockDraw68k, &job)) {
        data->no_direct = (job.PixFmt == ~0UL) ? SDL_TRUE : SDL_FALSE;
        data->picture_whole = SDL_FALSE;
        return SDL_FALSE;
    }
    bpp = job.Base ? WOS_BytesPerPixel(job.PixFmt) : 0;
    if (from == 2 && bpp != 2) {
        bpp = 0;
    }
    data->card_bytes = bpp;
    if (bpp == 0) {
        job.RastPort = NULL;
        data->no_direct = SDL_TRUE;
    }
    for (i = 0; bpp && i < numrects; i++) {
        if (!SDL_IntersectRect(&rects[i], &all, &r)) {
            continue;
        }
        if (from == 2) {
            WOS_CopyRect565((Uint8 *)job.Base + r.y * job.Pitch + r.x * 2, (int)job.Pitch,
                            (const Uint8 *)surface->pixels + r.y * surface->pitch + r.x * 2, surface->pitch,
                            r.w, r.h, job.PixFmt);
            continue;
        }
        WOS_CopyRect((Uint8 *)job.Base + r.y * job.Pitch + r.x * bpp, (int)job.Pitch,
                     (const Uint8 *)surface->pixels + r.y * surface->pitch + r.x * 4, surface->pitch,
                     r.w, r.h, job.PixFmt);
    }
    WOS_CallDraw((APTR)WOS_UnlockDraw68k, &job);
    if (rp) {
        data->picture_whole = bpp ? SDL_TRUE : SDL_FALSE;
    }
    return bpp ? SDL_TRUE : SDL_FALSE;
}

static SDL_bool WOS_Is16Bit(struct BitMap *bm)
{
    WOS_DrawJob job;

    job.CyberGfxBase = CyberGfxBase;
    job.GfxBase      = GfxBase;
    job.BitMap       = bm;
    job.RastPort     = NULL;
    job.Base         = 0;
    job.Pitch        = 0;
    if (!WOS_CallDraw((APTR)WOS_LockDraw68k, &job)) {
        return SDL_FALSE;
    }
    WOS_CallDraw((APTR)WOS_UnlockDraw68k, &job);
    return (job.Base && WOS_BytesPerPixel(job.PixFmt) == 2) ? SDL_TRUE : SDL_FALSE;
}

SDL_bool WOS_Is16BitWorkbench(void)
{
    struct Screen *wb = LockPubScreen(NULL);
    SDL_bool is16 = SDL_FALSE;

    if (wb) {
        struct BitMap *bm = wb->RastPort.BitMap;

        is16 = (GetCyberMapAttr(bm, CYBRMATTR_ISCYBERGFX) && WOS_BytesPerPixel(GetCyberMapAttr(bm, CYBRMATTR_PIXFMT)) == 2) ? SDL_TRUE : SDL_FALSE;
        UnlockPubScreen(NULL, wb);
    }
    return is16;
}

static SDL_bool WOS_Wants16Bit(const SDL_Window *window)
{
    Uint32 format = window->fullscreen_mode.format;
    SDL_DisplayMode desktop;

    if (!format && SDL_GetDesktopDisplayMode(0, &desktop) == 0) {
        format = desktop.format;
    }
    return (format == SDL_PIXELFORMAT_RGB565 || format == SDL_PIXELFORMAT_RGB555) ? SDL_TRUE : SDL_FALSE;
}

SDL_bool WOS_Use16Bit(SDL_Window *window, int w, int h)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;

    if (data && !data->window && !(window->flags & SDL_WINDOW_FULLSCREEN)) {
        return WOS_Is16BitWorkbench();
    }
    if (data && data->window && !data->is_fullscreen) {
        struct BitMap *bm = data->window->RPort->BitMap;

        if (!data->picture) {
            data->picture = AllocBitMap(w, h, GetCyberMapAttr(bm, CYBRMATTR_DEPTH), BMF_MINPLANES | BMF_DISPLAYABLE, bm);
        }
        return data->picture ? WOS_Is16Bit(data->picture) : SDL_FALSE;
    }
    if (!data || !data->window || !data->is_fullscreen || data->window->Width > w || data->window->Height > h ||
        !WOS_Wants16Bit(window)) {
        return SDL_FALSE;
    }
    return WOS_Is16Bit(data->window->RPort->BitMap);
}

int WOS_DrawWindow(OS3_WindowData *data, const SDL_Surface *surface, const SDL_Rect *rects, int numrects)
{
    struct Window *win = data->window;
    struct BitMap *bm = win->RPort->BitMap;
    int w = surface->w;
    int h = surface->h;

    if (data->no_direct) {
        data->picture_whole = SDL_FALSE;
        return SDL_FALSE;
    }

    if (data->is_fullscreen) {
        if (win->Width > w || win->Height > h) {
            return SDL_FALSE;
        }
        return WOS_DrawRects(data, bm, NULL, surface, SDL_min(w, win->Width), SDL_min(h, win->Height), rects, numrects);
    }

    if (!data->picture) {
        data->picture = AllocBitMap(w, h, GetCyberMapAttr(bm, CYBRMATTR_DEPTH), BMF_MINPLANES | BMF_DISPLAYABLE, bm);
        if (!data->picture) {
            data->no_direct = SDL_TRUE;
            return SDL_FALSE;
        }
    }
    return WOS_DrawRects(data, data->picture, win->RPort, surface, w, h, rects, numrects);
}

SDL_bool WOS_ShowPicture(SDL_Window *window, const SDL_Surface *picture)
{
    const SDL_Rect all = { 0, 0, picture->w, picture->h };
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;

    if (!window->surface_valid || !CyberGfxBase || !data || !data->window ||
        data->card_bytes != picture->format->BytesPerPixel ||
        (data->is_fullscreen && (data->window->Width != picture->w || data->window->Height != picture->h))) {
        return SDL_FALSE;
    }
    return WOS_DrawWindow(data, picture, &all, 1) ? SDL_TRUE : SDL_FALSE;
}

SDL_bool WOS_ReadPicture(SDL_Window *window, SDL_Surface *picture)
{
    OS3_WindowData *data = (OS3_WindowData *)window->driverdata;
    const int bpp = picture->format->BytesPerPixel;
    WOS_DrawJob job;
    SDL_bool ok;

    if (!CyberGfxBase || !data || !data->window || !(data->is_fullscreen || data->picture)) {
        return SDL_FALSE;
    }
    job.CyberGfxBase = CyberGfxBase;
    job.GfxBase      = GfxBase;
    job.BitMap       = data->is_fullscreen ? data->window->RPort->BitMap : data->picture;
    job.RastPort     = NULL;
    job.Base         = 0;
    job.Pitch        = 0;
    if (!WOS_CallDraw((APTR)WOS_LockDraw68k, &job)) {
        return SDL_FALSE;
    }
    ok = (job.Base && WOS_BytesPerPixel(job.PixFmt) == bpp) ? SDL_TRUE : SDL_FALSE;
    if (ok && bpp == 2) {
        WOS_CopyRect565((Uint8 *)picture->pixels, picture->pitch, (const Uint8 *)job.Base, (int)job.Pitch, picture->w, picture->h, job.PixFmt);
    } else if (ok) {
        WOS_CopyRect((Uint8 *)picture->pixels, picture->pitch, (const Uint8 *)job.Base, (int)job.Pitch, picture->w, picture->h, job.PixFmt);
    }
    WOS_CallDraw((APTR)WOS_UnlockDraw68k, &job);
    return ok;
}

int WOS_DrawBitMap(OS3_WindowData *data, struct BitMap *bm, const SDL_Surface *surface)
{
    const SDL_Rect all = { 0, 0, surface->w, surface->h };

    if (data->no_direct) {
        return SDL_FALSE;
    }
    return WOS_DrawRects(data, bm, NULL, surface, surface->w, surface->h, &all, 1);
}

void WOS_QuitDraw(OS3_WindowData *data)
{
    if (data && CyberGfxBase) {
        WaitBlit();
        if (data->picture) {
            FreeBitMap(data->picture);
            data->picture = NULL;
        }
        data->no_direct = SDL_FALSE;
        data->card_bytes = 0;
        data->picture_whole = SDL_FALSE;
    }
}

#endif /* SDL_VIDEO_DRIVER_AMIGAOS3 && WARPUP */
