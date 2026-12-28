#ifndef SDL_wosblit_h_
#define SDL_wosblit_h_

#include "../SDL_blit.h"

#define WOS_MIX_MODES (SDL_COPY_BLEND | SDL_COPY_ADD | SDL_COPY_MOD | SDL_COPY_MUL)
#define WOS_COPY_OVER 1
#define WOS_STRIP     32
#define WOS_PAIR      0x00FF00FFu

typedef struct WOS_Mix
{
    void (*row)(const struct WOS_Mix *mix, void *dst, const void *src, int n);
    void (*fetch)(const struct WOS_Mix *mix, Uint32 *dst, const void *src, int n);
    int mode;
    int put;
    Uint32 set;
    Uint32 keep;
    SDL_bool src16;
    SDL_bool src_alpha;
    int rs, gs, bs, as;
    Uint32 r, g, b, a;
    union
    {
        Uint16 pixel[128];
        Uint8 part[256];
    } table;
} WOS_Mix;

typedef struct
{
    Uint16 entry[128];
    SDL_bool ready;
    int left;
} WOS_Table;

extern SDL_bool WOS_IsPlainCopy(const SDL_PixelFormat *src, const SDL_PixelFormat *dst, int flags);
extern SDL_bool WOS_CanMix565(const SDL_PixelFormat *src, const SDL_PixelFormat *dst, int flags);
extern SDL_bool WOS_CanMix(const SDL_PixelFormat *src, const SDL_PixelFormat *dst, int flags);
extern SDL_bool WOS_CanDraw(const SDL_PixelFormat *src, const SDL_PixelFormat *dst, int flags);
extern int WOS_MixMode(const SDL_PixelFormat *src, int flags);
extern void WOS_SetMix(WOS_Mix *mix, const SDL_PixelFormat *src, const SDL_PixelFormat *dst, int mode, Uint32 r, Uint32 g, Uint32 b, Uint32 a, int pixels);
extern void WOS_SetMixARGB(WOS_Mix *mix, const SDL_PixelFormat *dst, int mode);
extern void WOS_PickRow(WOS_Mix *mix);
extern void WOS_MixRow(const WOS_Mix *mix, void *dst, const void *src, int n);
extern void WOS_RowAlpha16(const WOS_Mix *mix, void *dst, const void *src, int n);
extern void WOS_RowAlpha32(const WOS_Mix *mix, void *dst, const void *src, int n);
extern void WOS_BlitMix(SDL_BlitInfo *info);
extern SDL_bool WOS_CanConvert(const SDL_PixelFormat *src, const SDL_PixelFormat *dst, SDL_bool key);
extern void WOS_Convert(SDL_BlitInfo *info);
extern SDL_bool WOS_DrawPoints(SDL_Surface *dst, const SDL_Point *points, int count, Uint32 color);
extern SDL_bool WOS_BlendPoints(SDL_Surface *dst, const SDL_Point *points, int count, SDL_BlendMode mode, Uint8 r, Uint8 g, Uint8 b, Uint8 a);
extern SDL_bool WOS_BlendFillNext(WOS_Table *table, SDL_Surface *dst, const SDL_Rect *rect, SDL_BlendMode mode, Uint8 r, Uint8 g, Uint8 b, Uint8 a);
extern SDL_bool WOS_BlendFill(SDL_Surface *dst, const SDL_Rect *rect, SDL_BlendMode mode, Uint8 r, Uint8 g, Uint8 b, Uint8 a);
extern SDL_bool WOS_BlendLine(SDL_Surface *dst, int x1, int y1, int x2, int y2, SDL_BlendMode mode, Uint8 r, Uint8 g, Uint8 b, Uint8 a, SDL_bool draw_end);
extern SDL_bool WOS_CopySetAlpha(const SDL_BlitInfo *info, Uint32 alpha);
extern void WOS_ClearPixels(void *pixels, size_t size);
extern SDL_bool WOS_DrawTurned(SDL_Surface *src, const SDL_Rect *srcrect, SDL_Surface *dst, const SDL_Rect *target, const SDL_Rect *box,
                               double angle, double cangle, double sangle, const SDL_FPoint *center, int flip, SDL_bool smooth);
extern SDL_bool WOS_StretchLinear(const SDL_Surface *src, const SDL_Rect *srcrect, SDL_Surface *dst, const SDL_Rect *dstrect, SDL_bool blend);

typedef Uint32 WOS_CopyWord __attribute__((may_alias));
typedef double WOS_CopyPair __attribute__((may_alias));

static SDL_INLINE void WOS_CopyRow(Uint8 *dst, const Uint8 *src, int len)
{
    WOS_CopyWord *d = (WOS_CopyWord *)dst;
    const WOS_CopyWord *s = (const WOS_CopyWord *)src;
    int n = len >> 2;

    if (len < 64 || (((uintptr_t)dst | (uintptr_t)src) & 3)) {
        SDL_memcpy(dst, src, len);
        return;
    }
    while ((uintptr_t)d & 31) {
        *d++ = *s++;
        --n;
    }
    while (n >= 8) {
        const WOS_CopyPair *from = (const WOS_CopyPair *)s;
        WOS_CopyPair *to = (WOS_CopyPair *)d;
        double a = from[0];
        double b = from[1];
        double c = from[2];
        double e = from[3];

        __asm__ __volatile__("dcbz 0,%4" : "+f" (a), "+f" (b), "+f" (c), "+f" (e) : "r" (d) : "memory");
        to[0] = a;
        to[1] = b;
        to[2] = c;
        to[3] = e;
        s += 8;
        d += 8;
        n -= 8;
    }
    while (n--) {
        *d++ = *s++;
    }
    if (len & 3) {
        SDL_memcpy(d, s, len & 3);
    }
}

#define WOS_DIV255(x) (((x) + 1 + ((x) >> 8)) >> 8)
#define WOS_DIV255_TWO(x) ((((x) + 0x00010001 + (((x) >> 8) & 0x00FF00FF)) >> 8) & 0x00FF00FF)

SDL_FORCE_INLINE Uint32 WOS_Times(Uint32 large, Uint32 small)
{
#if defined(__PPC__)
    Uint32 x;

    __asm__("mullw %0,%1,%2" : "=r" (x) : "r" (large), "r" (small));
    return x;
#else
    return large * small;
#endif
}

SDL_FORCE_INLINE Uint32 WOS_DivPair(Uint32 x)
{
    return ((x + 0x00010001 + ((x >> 8) & WOS_PAIR)) >> 8) & WOS_PAIR;
}

SDL_FORCE_INLINE Uint32 WOS_FivePair(Uint32 p)
{
    return ((((p << 5) & 0x1F0000) | (p & 0x1F)) * 1053 >> 7) & WOS_PAIR;
}

SDL_FORCE_INLINE Uint32 WOS_Six(Uint32 p)
{
    return ((p >> 5) & 0x3F) * 4145 >> 10;
}

SDL_FORCE_INLINE void WOS_AlphaPixel16(Uint16 *to, Uint32 s)
{
    const Uint32 alpha = s >> 27;

    if (alpha == (SDL_ALPHA_OPAQUE >> 3)) {
        *to = (Uint16)(((s >> 8) & 0xF800) | ((s >> 5) & 0x07E0) | ((s >> 3) & 0x001F));
    } else if (alpha) {
        Uint32 d = *to;

        s = ((s & 0xFC00) << 11) | ((s >> 8) & 0xF800) | ((s >> 3) & 0x001F);
        d = (d | (d << 16)) & 0x07E0F81Fu;
        d = (d + ((s - d) * alpha >> 5)) & 0x07E0F81Fu;
        *to = (Uint16)(d | (d >> 16));
    }
}

SDL_FORCE_INLINE void WOS_AlphaPixel32(Uint32 *to, Uint32 s)
{
    const Uint32 alpha = s >> 24;

    if (alpha == SDL_ALPHA_OPAQUE) {
        *to = s;
    } else if (alpha) {
        const Uint32 d = *to;
        const Uint32 d_rb = d & WOS_PAIR;
        const Uint32 d_ag = (d >> 8) & WOS_PAIR;
        const Uint32 s_ag = 0x01000000u | ((s >> 8) & 0xFF);
        const Uint32 sum = (d & ~WOS_PAIR) - (d_ag & 0x00FF0000) + (s_ag - d_ag) * alpha;

        *to = (sum & ~WOS_PAIR) | ((d_rb + (((s & WOS_PAIR) - d_rb) * alpha >> 8)) & WOS_PAIR);
    }
}

#endif /* SDL_wosblit_h_ */
