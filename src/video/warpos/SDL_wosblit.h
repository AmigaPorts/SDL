#ifndef SDL_wosblit_h_
#define SDL_wosblit_h_

#include "../SDL_blit.h"

#define WOS_MIX_MODES (SDL_COPY_BLEND | SDL_COPY_ADD | SDL_COPY_MOD | SDL_COPY_MUL)

typedef struct WOS_Mix
{
    void (*row)(const struct WOS_Mix *mix, Uint16 *dst, const void *src, int n);
    int mode;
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

extern SDL_bool WOS_IsPlainCopy(const SDL_PixelFormat *src, const SDL_PixelFormat *dst, int flags);
extern SDL_bool WOS_CanMix565(const SDL_PixelFormat *src, const SDL_PixelFormat *dst, int flags);
extern void WOS_SetMix565(WOS_Mix *mix, const SDL_PixelFormat *src, int mode, Uint32 r, Uint32 g, Uint32 b, Uint32 a, int pixels);
extern void WOS_Blit565(SDL_BlitInfo *info);
extern SDL_bool WOS_CopySetAlpha(const SDL_BlitInfo *info, Uint32 alpha);
extern void WOS_ClearPixels(void *pixels, size_t size);
extern SDL_bool WOS_DrawTurned(SDL_Surface *src, const SDL_Rect *srcrect, SDL_Surface *dst, const SDL_Rect *target, const SDL_Rect *box,
                               double angle, double cangle, double sangle, const SDL_FPoint *center, int flip);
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

SDL_FORCE_INLINE Uint32 WOS_MixPixel565(Uint32 srcR, Uint32 srcG, Uint32 srcB, Uint32 srcA, const Uint16 *dst,
                                        const int mode, const Uint8 *five, const Uint8 *six)
{
    if (mode == SDL_COPY_BLEND) {
        if (srcA < 255) {
            const Uint32 old = *dst, rest = 255 - srcA;
            const Uint32 two = ((srcR << 16) | srcB) * srcA;
            const Uint32 dst_two = (((Uint32)five[old >> 11] << 16) | five[old & 31]) * rest;
            const Uint32 one = srcG * srcA;
            const Uint32 dst_one = six[(old >> 5) & 63] * rest;
            const Uint32 sum = WOS_DIV255_TWO(two) + WOS_DIV255_TWO(dst_two);
            const Uint32 g = WOS_DIV255(one) + WOS_DIV255(dst_one);
            return ((sum >> 19) << 11) | ((g >> 2) << 5) | ((sum & 0xFF) >> 3);
        }
    } else if (mode) {
        const Uint32 old = *dst;
        const Uint32 dstR = five[old >> 11];
        const Uint32 dstG = six[(old >> 5) & 63];
        const Uint32 dstB = five[old & 31];
        const Uint32 rest = 255 - srcA;

        if (mode == SDL_COPY_ADD && rest) {
            srcR = WOS_DIV255(srcR * srcA);
            srcG = WOS_DIV255(srcG * srcA);
            srcB = WOS_DIV255(srcB * srcA);
        }
        switch (mode) {
        case SDL_COPY_ADD:
            srcR = SDL_min(srcR + dstR, 255);
            srcG = SDL_min(srcG + dstG, 255);
            srcB = SDL_min(srcB + dstB, 255);
            break;
        case SDL_COPY_MOD:
            srcR = WOS_DIV255(srcR * dstR);
            srcG = WOS_DIV255(srcG * dstG);
            srcB = WOS_DIV255(srcB * dstB);
            break;
        default:
            srcR = SDL_min((srcR + rest) * dstR / 255, 255);
            srcG = SDL_min((srcG + rest) * dstG / 255, 255);
            srcB = SDL_min((srcB + rest) * dstB / 255, 255);
            break;
        }
    }
    return ((srcR >> 3) << 11) | ((srcG >> 2) << 5) | (srcB >> 3);
}

#endif /* SDL_wosblit_h_ */
