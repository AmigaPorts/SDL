#include "../../SDL_internal.h"

#if defined(WARPUP)

#include "SDL_render.h"
#include "SDL_wosblit.h"
#include "../SDL_pixels_c.h"
#include "../../render/SDL_sysrender.h"

#define WOS_TABLE_PIXELS 128
#define WOS_LINE 32

typedef union WOS_Pixels
{
    Uint32 word[WOS_LINE];
    Uint16 half[WOS_LINE];
} WOS_Pixels;

static void WOS_Row565Table(const WOS_Mix *mix, void *to, const void *src, int n)
{
    Uint16 *dst = (Uint16 *)to;
    const Uint16 *s = (const Uint16 *)src;
    const Uint16 *r = mix->table.pixel, *g = r + 32, *b = r + 96;

    for (; n > 0; n--) {
        const Uint32 pixel = *s++;
        *dst++ = r[pixel >> 11] | g[(pixel >> 5) & 63] | b[pixel & 31];
    }
}

static void WOS_Row565BlendTable(const WOS_Mix *mix, void *to, const void *src, int n)
{
    Uint16 *dst = (Uint16 *)to;
    const Uint16 *s = (const Uint16 *)src;
    const Uint8 *r0 = mix->table.part, *g0 = r0 + 32, *b0 = r0 + 96;
    const Uint8 *r1 = r0 + 128, *g1 = r0 + 160, *b1 = r0 + 224;

    for (; n > 0; n--) {
        const Uint32 pixel = *s++, old = *dst;
        const Uint32 r = r0[pixel >> 11] + r1[old >> 11];
        const Uint32 g = g0[(pixel >> 5) & 63] + g1[(old >> 5) & 63];
        const Uint32 b = b0[pixel & 31] + b1[old & 31];
        *dst++ = (Uint16)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    }
}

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

SDL_FORCE_INLINE void WOS_RowMix(const WOS_Mix *mix, void *to, const void *src, int n,
                                 const SDL_bool src16, const int mode, const SDL_bool modulate)
{
    const Uint8 *five = SDL_expand_byte[3], *six = SDL_expand_byte[2];
    const int rs = mix->rs, gs = mix->gs, bs = mix->bs, as = mix->as;
    const Uint32 r = mix->r, g = mix->g, b = mix->b, a = mix->a;
    const SDL_bool src_alpha = mix->src_alpha;
    const Uint16 *half = (const Uint16 *)src;
    const Uint32 *word = (const Uint32 *)src;
    Uint16 *dst = (Uint16 *)to;

    for (; n > 0; n--) {
        Uint32 srcR, srcG, srcB, srcA = 255;
        if (src16) {
            const Uint32 pixel = *half++;
            srcR = five[pixel >> 11];
            srcG = six[(pixel >> 5) & 63];
            srcB = five[pixel & 31];
        } else {
            const Uint32 pixel = *word++;
            srcR = (pixel >> rs) & 0xFF;
            srcG = (pixel >> gs) & 0xFF;
            srcB = (pixel >> bs) & 0xFF;
            if (mode && src_alpha) {
                srcA = (pixel >> as) & 0xFF;
            }
        }
        if (modulate) {
            srcR = WOS_DIV255(srcR * r);
            srcG = WOS_DIV255(srcG * g);
            srcB = WOS_DIV255(srcB * b);
            if (mode) {
                srcA = WOS_DIV255(srcA * a);
            }
        }
        if (mode != SDL_COPY_BLEND || srcA) {
            *dst = (Uint16)WOS_MixPixel565(srcR, srcG, srcB, srcA, dst, mode, five, six);
        }
        dst++;
    }
}

static void WOS_Row8888(const WOS_Mix *mix, void *dst, const void *src, int n)
{
    WOS_RowMix(mix, dst, src, n, SDL_FALSE, 0, SDL_FALSE);
}

static void WOS_Row8888Modulate(const WOS_Mix *mix, void *dst, const void *src, int n)
{
    WOS_RowMix(mix, dst, src, n, SDL_FALSE, 0, SDL_TRUE);
}

static void WOS_Row8888Blend(const WOS_Mix *mix, void *dst, const void *src, int n)
{
    WOS_RowMix(mix, dst, src, n, SDL_FALSE, SDL_COPY_BLEND, SDL_FALSE);
}

static void WOS_Row8888BlendModulate(const WOS_Mix *mix, void *dst, const void *src, int n)
{
    WOS_RowMix(mix, dst, src, n, SDL_FALSE, SDL_COPY_BLEND, SDL_TRUE);
}

static void WOS_Row8888Any(const WOS_Mix *mix, void *dst, const void *src, int n)
{
    WOS_RowMix(mix, dst, src, n, SDL_FALSE, mix->mode, SDL_TRUE);
}

static void WOS_Row565Any(const WOS_Mix *mix, void *dst, const void *src, int n)
{
    WOS_RowMix(mix, dst, src, n, SDL_TRUE, mix->mode, SDL_TRUE);
}

static void WOS_FillTables(WOS_Mix *mix)
{
    const Uint32 mod[3] = { mix->r, mix->g, mix->b };
    const Uint32 a = mix->a, rest = 255 - a;
    int i, k, at = 0;

    for (k = 0; k < 3; k++) {
        const Uint8 *expand = SDL_expand_byte[k == 1 ? 2 : 3];
        const int size = k == 1 ? 64 : 32;
        for (i = 0; i < size; i++, at++) {
            const Uint32 full = expand[i];
            const Uint32 value = WOS_DIV255(full * mod[k]);
            if (mix->mode) {
                mix->table.part[at] = (Uint8)WOS_DIV255(value * a);
                mix->table.part[128 + at] = (Uint8)WOS_DIV255(full * rest);
            } else {
                mix->table.pixel[at] = (Uint16)(k == 0 ? (value >> 3) << 11 : k == 1 ? (value >> 2) << 5 : value >> 3);
            }
        }
    }
}

SDL_bool WOS_CopySetAlpha(const SDL_BlitInfo *info, Uint32 alpha)
{
    const Uint8 *src = info->src;
    Uint8 *dst = info->dst;
    const int src_pitch = info->src_pitch, dst_pitch = info->dst_pitch, w = info->dst_w;
    int h = info->dst_h;

    if (w < 16 || (((uintptr_t)src | (uintptr_t)dst | src_pitch | dst_pitch) & 3) ||
        (src < dst + h * dst_pitch && dst < src + h * src_pitch)) {
        return SDL_FALSE;
    }
    for (; h > 0; h--) {
        const Uint32 *s = (const Uint32 *)src;
        Uint32 *d = (Uint32 *)dst;
        int n = w;

        while ((uintptr_t)d & 31) {
            *d++ = *s++ | alpha;
            n--;
        }
        for (; n >= 8; n -= 8) {
            const Uint32 p0 = s[0] | alpha, p1 = s[1] | alpha, p2 = s[2] | alpha, p3 = s[3] | alpha;
            const Uint32 p4 = s[4] | alpha, p5 = s[5] | alpha, p6 = s[6] | alpha, p7 = s[7] | alpha;

            __asm__ __volatile__("dcbz 0,%0" : : "r" (d) : "memory");
            d[0] = p0;
            d[1] = p1;
            d[2] = p2;
            d[3] = p3;
            d[4] = p4;
            d[5] = p5;
            d[6] = p6;
            d[7] = p7;
            s += 8;
            d += 8;
        }
        while (n-- > 0) {
            *d++ = *s++ | alpha;
        }
        src += src_pitch;
        dst += dst_pitch;
    }
    return SDL_TRUE;
}

SDL_bool WOS_IsPlainCopy(const SDL_PixelFormat *src, const SDL_PixelFormat *dst, int flags)
{
    if ((flags & ~SDL_COPY_RLE_MASK) != SDL_COPY_BLEND || src->Amask || src->palette || dst->palette) {
        return SDL_FALSE;
    }
    if (src->BytesPerPixel < 2 || dst->BytesPerPixel < 2 || src->Rloss > 8 || dst->Rloss > 8) {
        return SDL_FALSE;
    }
    return src->format != SDL_PIXELFORMAT_RGB565 || dst->BytesPerPixel != 4;
}

static SDL_bool WOS_IsSource(const SDL_PixelFormat *f)
{
    return f->format == SDL_PIXELFORMAT_RGB565 ||
           (f->BytesPerPixel == 4 && f->format != SDL_PIXELFORMAT_ARGB2101010 && !f->palette &&
            !f->Rloss && !f->Gloss && !f->Bloss && (!f->Amask || !f->Aloss));
}

SDL_bool WOS_CanMix565(const SDL_PixelFormat *src, const SDL_PixelFormat *dst, int flags)
{
    const int mode = flags & WOS_MIX_MODES;

    return dst->format == SDL_PIXELFORMAT_RGB565 && !(flags & SDL_COPY_COLORKEY) && !(mode & (mode - 1)) && WOS_IsSource(src);
}

SDL_bool WOS_CanDraw(const SDL_PixelFormat *src, const SDL_PixelFormat *dst, int flags)
{
    const int mode = flags & WOS_MIX_MODES;

    return (dst->format == SDL_PIXELFORMAT_RGB565 || dst->format == SDL_PIXELFORMAT_ARGB8888 || dst->format == SDL_PIXELFORMAT_RGB888) &&
           !(flags & SDL_COPY_COLORKEY) && !(mode & (mode - 1)) && WOS_IsSource(src);
}

int WOS_MixMode(const SDL_PixelFormat *src, int flags)
{
    const int plain = flags & ~SDL_COPY_RLE_MASK;

    if (src->Amask ? plain == SDL_COPY_BLEND : plain == (SDL_COPY_BLEND | SDL_COPY_MODULATE_ALPHA)) {
        return WOS_COPY_OVER;
    }
    return flags & WOS_MIX_MODES;
}

SDL_bool WOS_CanMix(const SDL_PixelFormat *src, const SDL_PixelFormat *dst, int flags)
{
    const SDL_bool to16 = dst->BytesPerPixel == 2;

    if (!WOS_CanDraw(src, dst, flags)) {
        return SDL_FALSE;
    }
    if (WOS_MixMode(src, flags) == WOS_COPY_OVER) {
        if (src->Amask) {
            return src->format != SDL_PIXELFORMAT_ARGB8888 && (to16 || src->format != SDL_PIXELFORMAT_ABGR8888);
        }
        return src->Rmask != dst->Rmask || src->Gmask != dst->Gmask || src->Bmask != dst->Bmask;
    }
    if (to16) {
        return SDL_FALSE;
    }
    return (flags & (WOS_MIX_MODES | SDL_COPY_MODULATE_COLOR | SDL_COPY_MODULATE_ALPHA)) ||
           ((flags & SDL_COPY_NEAREST) && src->format != dst->format);
}

static void WOS_SetRow(WOS_Mix *mix, const SDL_PixelFormat *dst, int mode, int pixels)
{
    const SDL_bool modulate_color = (mix->r & mix->g & mix->b) != 255;

    mix->put = dst->BytesPerPixel;
    mix->keep = mix->put == 2 ? 0xFFFFFFFF : dst->Amask | 0x00FFFFFF;
    mix->fetch = NULL;
    if (mode == SDL_COPY_BLEND && !mix->src_alpha && mix->a == 255) {
        mode = 0;
    }
    if (mode == SDL_COPY_MUL && !mix->src_alpha && mix->a == 255) {
        mode = SDL_COPY_MOD;
    }
    mix->mode = mode;
    if (mix->put == 2 && !mode && !mix->src16) {
        mix->row = modulate_color ? WOS_Row8888Modulate : WOS_Row8888;
    } else if (mix->put == 2 && !mode && !modulate_color) {
        mix->row = NULL;
    } else if (mix->put == 2 && mix->src16 && pixels >= WOS_TABLE_PIXELS && (!mode || mode == SDL_COPY_BLEND)) {
        WOS_FillTables(mix);
        mix->row = mode ? WOS_Row565BlendTable : WOS_Row565Table;
    } else if (mix->put == 2 && mix->src16 && (modulate_color || mode == SDL_COPY_BLEND || (mode == SDL_COPY_MUL && mix->a != 255))) {
        mix->row = WOS_Row565Any;
    } else if (mix->put == 2 && !mix->src16 && mode == SDL_COPY_BLEND && (modulate_color || mix->a == 255)) {
        mix->row = modulate_color ? WOS_Row8888BlendModulate : WOS_Row8888Blend;
    } else if (mix->put == 2 && !mix->src16 && modulate_color && (mode == SDL_COPY_ADD || mode == SDL_COPY_MOD)) {
        mix->row = WOS_Row8888Any;
    } else {
        WOS_PickRow(mix);
    }
}

void WOS_SetMix(WOS_Mix *mix, const SDL_PixelFormat *src, const SDL_PixelFormat *dst, int mode, Uint32 r, Uint32 g, Uint32 b, Uint32 a, int pixels)
{
    mix->src16 = src->BytesPerPixel == 2;
    mix->src_alpha = src->Amask != 0;
    mix->rs = src->Rshift;
    mix->gs = src->Gshift;
    mix->bs = src->Bshift;
    mix->as = src->Ashift;
    mix->r = r;
    mix->g = g;
    mix->b = b;
    mix->a = a;
    WOS_SetRow(mix, dst, mode, pixels);
}

void WOS_SetMixARGB(WOS_Mix *mix, const SDL_PixelFormat *dst, int mode)
{
    mix->src16 = SDL_FALSE;
    mix->src_alpha = SDL_TRUE;
    mix->rs = 16;
    mix->gs = 8;
    mix->bs = 0;
    mix->as = 24;
    mix->r = mix->g = mix->b = mix->a = 255;
    WOS_SetRow(mix, dst, mode, 0);
}

static __attribute__((noinline)) void WOS_ScaleRow(const WOS_Mix *mix, Uint8 *dst, const Uint8 *src, int n, Uint32 step)
{
    const Uint32 *word = (const Uint32 *)src;
    const Uint16 *half = (const Uint16 *)src;
    WOS_Pixels line;
    Uint32 at = step / 2;

    while (n > 0) {
        const int count = SDL_min(n, WOS_LINE);
        int i;
        if (!mix->row) {
            Uint16 *to = (Uint16 *)dst;
            for (i = 0; i < count; i++, at += step) {
                to[i] = half[at >> 16];
            }
        } else {
            if (mix->src16) {
                for (i = 0; i < count; i++, at += step) {
                    line.half[i] = half[at >> 16];
                }
            } else {
                for (i = 0; i < count; i++, at += step) {
                    line.word[i] = word[at >> 16];
                }
            }
            WOS_MixRow(mix, dst, &line, count);
        }
        dst += count * mix->put;
        n -= count;
    }
}

void WOS_BlitMix(SDL_BlitInfo *info)
{
    const int flags = info->flags;
    const int w = info->dst_w, h = info->dst_h;
    const SDL_bool color = (flags & SDL_COPY_MODULATE_COLOR) != 0;
    const SDL_bool same = info->src_w == w && info->src_h == h;
    Uint8 *dst = info->dst;
    WOS_Mix mix;
    int y;

    WOS_SetMix(&mix, info->src_fmt, info->dst_fmt, WOS_MixMode(info->src_fmt, flags), color ? info->r : 255, color ? info->g : 255,
               color ? info->b : 255, (flags & SDL_COPY_MODULATE_ALPHA) ? info->a : 255, w * h);
    if (same) {
        const Uint8 *src = info->src;
        for (y = 0; y < h; y++) {
            if (mix.row) {
                WOS_MixRow(&mix, dst, src, w);
            } else {
                SDL_memcpy(dst, src, w * 2);
            }
            src += info->src_pitch;
            dst += info->dst_pitch;
        }
    } else {
        const Uint32 step_x = ((Uint32)info->src_w << 16) / (Uint32)w;
        const Uint32 step_y = ((Uint32)info->src_h << 16) / (Uint32)h;
        Uint32 at = step_y / 2;
        for (y = 0; y < h; y++) {
            WOS_ScaleRow(&mix, dst, info->src + (at >> 16) * info->src_pitch, w, step_x);
            at += step_y;
            dst += info->dst_pitch;
        }
    }
}

void WOS_ClearPixels(void *pixels, size_t size)
{
    Uint8 *d = (Uint8 *)pixels;

    if (size >= 4 * WOS_LINE) {
        const size_t head = (size_t)(0 - (uintptr_t)d) & (WOS_LINE - 1);

        SDL_memset(d, 0, head);
        d += head;
        size -= head;
        for (; size >= WOS_LINE; size -= WOS_LINE) {
            __asm__ __volatile__("dcbz 0,%0" : : "r" (d) : "memory");
            d += WOS_LINE;
        }
    }
    SDL_memset(d, 0, size);
}

typedef struct WOS_Pair
{
    Uint32 rb;
    Uint32 ag;
} WOS_Pair;

typedef struct WOS_Scale
{
    Sint32 start;
    Uint32 step;
    int left;
    int right;
} WOS_Scale;

#define WOS_PART_BITS 7
#define WOS_PART(pos) (((Uint32)(pos) >> (16 - WOS_PART_BITS)) & ((1 << WOS_PART_BITS) - 1))
#define WOS_MIX_PAIR(a, b, part) (((a) << WOS_PART_BITS) + ((b) - (a)) * (part))

static void WOS_SetScale(WOS_Scale *scale, int from, int to)
{
    const Uint32 step = ((Uint32)from << 16) / (Uint32)to;
    const Sint32 start = (Sint32)(((Uint64)step * 0x8000 + 0x8000) >> 16) - 0x8000;
    Sint64 pos = start;
    int i;

    scale->start = start;
    scale->step = step;
    scale->left = 0;
    scale->right = 0;
    for (i = 0; i < to; i++) {
        if (pos < 0) {
            scale->left++;
        } else if ((int)(pos >> 16) > from - 2) {
            scale->right = to - i;
            break;
        }
        pos += step;
    }
}

static void WOS_SplitRow(WOS_Pair *to, const void *from, int n, const Uint8 *five, const Uint8 *six)
{
    if (five) {
        const Uint16 *s = (const Uint16 *)from;
        while (n--) {
            const Uint32 c = *s++;
            to->rb = ((Uint32)five[c >> 11] << 16) | five[c & 31];
            to->ag = 0x00FF0000u | six[(c >> 5) & 63];
            to++;
        }
    } else {
        const Uint32 *s = (const Uint32 *)from;
        while (n--) {
            const Uint32 c = *s++;
            to->rb = c & WOS_PAIR;
            to->ag = (c >> 8) & WOS_PAIR;
            to++;
        }
    }
}

static void WOS_MixRows(WOS_Pair *to, const WOS_Pair *a, const WOS_Pair *b, Uint32 part, int n)
{
    while (n--) {
        const Uint32 rb = WOS_MIX_PAIR(a->rb, b->rb, part);
        const Uint32 ag = WOS_MIX_PAIR(a->ag, b->ag, part);
        to->rb = (rb >> WOS_PART_BITS) & WOS_PAIR;
        to->ag = (ag >> WOS_PART_BITS) & WOS_PAIR;
        a++;
        b++;
        to++;
    }
}

SDL_FORCE_INLINE Uint32 WOS_SmoothPixel(const WOS_Pair *row, Uint32 pos, Uint32 set, const SDL_bool to16)
{
    const WOS_Pair *p = row + (pos >> 16);
    const Uint32 part = WOS_PART(pos);
    const Uint32 rb = WOS_MIX_PAIR(p[0].rb, p[1].rb, part);
    const Uint32 ag = WOS_MIX_PAIR(p[0].ag, p[1].ag, part);

    if (to16) {
        return ((rb >> 15) & 0xF800) | ((ag >> 4) & 0x07E0) | ((rb >> 10) & 0x001F);
    }
    return ((rb >> 7) & WOS_PAIR) | ((ag << 1) & 0xFF00FF00u) | set;
}

static Uint16 *WOS_SmoothRow16(Uint16 *d, const WOS_Pair *row, Uint32 pos, Uint32 step, int n)
{
    int k;

    for (; n > 0 && ((uintptr_t)d & (WOS_LINE - 1)); n--, pos += step) {
        *d++ = (Uint16)WOS_SmoothPixel(row, pos, 0, SDL_TRUE);
    }
    for (; n >= WOS_LINE / 2; n -= WOS_LINE / 2) {
        __asm__ __volatile__("dcbz 0,%0" : : "r" (d) : "memory");
        for (k = 0; k < WOS_LINE / 2; k++, pos += step) {
            *d++ = (Uint16)WOS_SmoothPixel(row, pos, 0, SDL_TRUE);
        }
    }
    for (; n > 0; n--, pos += step) {
        *d++ = (Uint16)WOS_SmoothPixel(row, pos, 0, SDL_TRUE);
    }
    return d;
}

static Uint32 *WOS_SmoothRow32(Uint32 *d, const WOS_Pair *row, Uint32 pos, Uint32 step, int n, Uint32 set)
{
    int k;

    for (; n > 0 && ((uintptr_t)d & (WOS_LINE - 1)); n--, pos += step) {
        *d++ = WOS_SmoothPixel(row, pos, set, SDL_FALSE);
    }
    for (; n >= WOS_LINE / 4; n -= WOS_LINE / 4) {
        __asm__ __volatile__("dcbz 0,%0" : : "r" (d) : "memory");
        for (k = 0; k < WOS_LINE / 4; k++, pos += step) {
            *d++ = WOS_SmoothPixel(row, pos, set, SDL_FALSE);
        }
    }
    for (; n > 0; n--, pos += step) {
        *d++ = WOS_SmoothPixel(row, pos, set, SDL_FALSE);
    }
    return d;
}

SDL_FORCE_INLINE void WOS_SmoothBlend16(Uint16 *to, const WOS_Pair *row, Uint32 pos)
{
    const WOS_Pair *p = row + (pos >> 16);
    const Uint32 part = WOS_PART(pos);
    const Uint32 ag = WOS_MIX_PAIR(p[0].ag, p[1].ag, part);
    const Uint32 alpha = ag >> 26;

    if (alpha) {
        const Uint32 rb = WOS_MIX_PAIR(p[0].rb, p[1].rb, part);

        if (alpha == (SDL_ALPHA_OPAQUE >> 3)) {
            *to = (Uint16)(((rb >> 15) & 0xF800) | ((ag >> 4) & 0x07E0) | ((rb >> 10) & 0x001F));
        } else {
            const Uint32 s = ((ag << 12) & 0x07E00000) | ((rb >> 15) & 0xF800) | ((rb >> 10) & 0x001F);
            Uint32 d = *to;

            d = (d | (d << 16)) & 0x07E0F81Fu;
            d = (d + ((s - d) * alpha >> 5)) & 0x07E0F81Fu;
            *to = (Uint16)(d | (d >> 16));
        }
    }
}

SDL_FORCE_INLINE void WOS_SmoothBlend32(Uint32 *to, const WOS_Pair *row, Uint32 pos)
{
    const WOS_Pair *p = row + (pos >> 16);
    const Uint32 part = WOS_PART(pos);
    const Uint32 ag = WOS_MIX_PAIR(p[0].ag, p[1].ag, part);
    const Uint32 alpha = ag >> 23;

    if (alpha) {
        const Uint32 rb = (WOS_MIX_PAIR(p[0].rb, p[1].rb, part) >> WOS_PART_BITS) & WOS_PAIR;

        if (alpha == SDL_ALPHA_OPAQUE) {
            *to = 0xFF000000u | rb | ((ag << 1) & 0xFF00);
        } else {
            const Uint32 d = *to;
            const Uint32 d_rb = d & WOS_PAIR;
            const Uint32 d_ag = (d >> 8) & WOS_PAIR;
            const Uint32 s_ag = 0x01000000u | ((ag >> WOS_PART_BITS) & 0xFF);
            const Uint32 sum = (d & ~WOS_PAIR) - (d_ag & 0x00FF0000) + (s_ag - d_ag) * alpha;

            *to = (sum & ~WOS_PAIR) | ((d_rb + ((rb - d_rb) * alpha >> 8)) & WOS_PAIR);
        }
    }
}

static Uint16 *WOS_BlendRow16(Uint16 *d, const WOS_Pair *row, Uint32 pos, Uint32 step, int n)
{
    int k;

    for (; n >= WOS_LINE / 2; n -= WOS_LINE / 2) {
        __builtin_prefetch(d + WOS_LINE);
        for (k = 0; k < WOS_LINE / 2; k++, pos += step) {
            WOS_SmoothBlend16(d++, row, pos);
        }
    }
    for (; n > 0; n--, pos += step) {
        WOS_SmoothBlend16(d++, row, pos);
    }
    return d;
}

static Uint32 *WOS_BlendRow32(Uint32 *d, const WOS_Pair *row, Uint32 pos, Uint32 step, int n)
{
    int k;

    for (; n >= WOS_LINE / 4; n -= WOS_LINE / 4) {
        __builtin_prefetch(d + WOS_LINE / 2);
        for (k = 0; k < WOS_LINE / 4; k++, pos += step) {
            WOS_SmoothBlend32(d++, row, pos);
        }
    }
    for (; n > 0; n--, pos += step) {
        WOS_SmoothBlend32(d++, row, pos);
    }
    return d;
}

static SDL_bool WOS_InSurface(const SDL_Surface *s, const SDL_Rect *r)
{
    return s->pixels && !SDL_MUSTLOCK(s) && r->x >= 0 && r->y >= 0 && r->w > 0 && r->h > 0 &&
           r->w <= SDL_MAX_UINT16 && r->h <= SDL_MAX_UINT16 && r->w <= s->w - r->x && r->h <= s->h - r->y &&
           !(((uintptr_t)s->pixels | (uintptr_t)s->pitch) & (uintptr_t)(s->format->BytesPerPixel - 1));
}

SDL_bool WOS_StretchLinear(const SDL_Surface *src, const SDL_Rect *srcrect, SDL_Surface *dst, const SDL_Rect *dstrect, SDL_bool blend)
{
    const SDL_PixelFormat *sf = src->format;
    const SDL_PixelFormat *df = dst->format;
    const SDL_bool from16 = sf->format == SDL_PIXELFORMAT_RGB565;
    const SDL_bool to16 = df->format == SDL_PIXELFORMAT_RGB565;
    const Uint8 *from, *from_end;
    Uint8 *to, *to_end;
    Uint8 five[32], six[64];
    WOS_Pair *row[3];
    int have[2] = { -1, -1 };
    WOS_Scale across, down;
    Uint32 set = 0;
    Sint64 pos;
    void *memory;
    int i, k, middle;

    if (blend && (sf->format != SDL_PIXELFORMAT_ARGB8888 || (!to16 && df->format != SDL_PIXELFORMAT_ARGB8888))) {
        return SDL_FALSE;
    }
    if (sf->format != df->format || sf->BytesPerPixel != 4 || sf->format == SDL_PIXELFORMAT_ARGB2101010) {
        if ((!from16 && sf->format != SDL_PIXELFORMAT_RGB888 && sf->format != SDL_PIXELFORMAT_ARGB8888) ||
            (!to16 && df->format != SDL_PIXELFORMAT_ARGB8888)) {
            return SDL_FALSE;
        }
        if (sf->format == SDL_PIXELFORMAT_RGB888 && !to16) {
            set = df->Amask;
        }
    }
    if (!WOS_InSurface(src, srcrect) || !WOS_InSurface(dst, dstrect) ||
        srcrect->w > 2 * dstrect->w || srcrect->h > 2 * dstrect->h) {
        return SDL_FALSE;
    }
    from = (const Uint8 *)src->pixels + srcrect->y * src->pitch + srcrect->x * sf->BytesPerPixel;
    from_end = from + (srcrect->h - 1) * src->pitch + srcrect->w * sf->BytesPerPixel;
    to = (Uint8 *)dst->pixels + dstrect->y * dst->pitch + dstrect->x * df->BytesPerPixel;
    to_end = to + (dstrect->h - 1) * dst->pitch + dstrect->w * df->BytesPerPixel;
    if (from < to_end && to < from_end) {
        return SDL_FALSE;
    }
    memory = SDL_malloc((size_t)(srcrect->w + 1) * sizeof(WOS_Pair) * 3 + WOS_LINE);
    if (!memory) {
        return SDL_FALSE;
    }
    row[0] = (WOS_Pair *)(((uintptr_t)memory + WOS_LINE - 1) & ~(uintptr_t)(WOS_LINE - 1));
    for (k = 0; k < 3; k++) {
        row[k] = row[0] + k * (srcrect->w + 1);
        row[k][srcrect->w].rb = 0;
        row[k][srcrect->w].ag = 0;
    }
    if (from16) {
        for (i = 0; i < 64; i++) {
            five[i & 31] = SDL_expand_byte[3][i & 31];
            six[i] = SDL_expand_byte[2][i];
        }
    }
    WOS_SetScale(&across, srcrect->w, dstrect->w);
    WOS_SetScale(&down, srcrect->h, dstrect->h);
    middle = dstrect->w - across.left - across.right;
    pos = down.start;

    for (i = 0; i < dstrect->h; i++, pos += down.step, to += dst->pitch) {
        const Uint32 first = (Uint32)across.start + (Uint32)across.left * across.step;
        const Uint32 last = (Uint32)(srcrect->w - 1) << 16;
        const WOS_Pair *line;
        Uint32 part = 0;
        int y = 0;

        if (i >= dstrect->h - down.right) {
            y = srcrect->h - 1;
        } else if (i >= down.left) {
            y = (int)(pos >> 16);
            part = WOS_PART(pos);
        }
        for (k = y; k <= y + (part != 0); k++) {
            if (have[k & 1] != k) {
                WOS_SplitRow(row[k & 1], from + k * src->pitch, srcrect->w, from16 ? five : NULL, six);
                have[k & 1] = k;
            }
        }
        line = row[y & 1];
        if (part) {
            WOS_MixRows(row[2], line, row[(y + 1) & 1], part, srcrect->w);
            line = row[2];
        }
        if (blend && to16) {
            Uint16 *d = WOS_BlendRow16((Uint16 *)to, line, 0, 0, across.left);
            d = WOS_BlendRow16(d, line, first, across.step, middle);
            WOS_BlendRow16(d, line, last, 0, across.right);
        } else if (blend) {
            Uint32 *d = WOS_BlendRow32((Uint32 *)to, line, 0, 0, across.left);
            d = WOS_BlendRow32(d, line, first, across.step, middle);
            WOS_BlendRow32(d, line, last, 0, across.right);
        } else if (to16) {
            Uint16 *d = WOS_SmoothRow16((Uint16 *)to, line, 0, 0, across.left);
            d = WOS_SmoothRow16(d, line, first, across.step, middle);
            WOS_SmoothRow16(d, line, last, 0, across.right);
        } else {
            Uint32 *d = WOS_SmoothRow32((Uint32 *)to, line, 0, 0, across.left, set);
            d = WOS_SmoothRow32(d, line, first, across.step, middle, set);
            WOS_SmoothRow32(d, line, last, 0, across.right, set);
        }
    }
    SDL_free(memory);
    return SDL_TRUE;
}

#define WOS_TURN_MAX 4096

#define WOS_PICK(type, pad)                                             \
    *to++ = *(const type *)(row[sdy >> 16] + col[sdx >> 16]) | (pad);   \
    sdx += (Uint32)stepx;                                               \
    sdy += (Uint32)stepy;

#define WOS_GATHER(name, type, pad)                                                                         \
static void name(type *to, const Uint8 *const *row, const int *col, Uint32 sdx, Uint32 sdy,                 \
                 Sint32 stepx, Sint32 stepy, int n, SDL_bool whole_lines)                                   \
{                                                                                                           \
    if (whole_lines) {                                                                                      \
        for (; n > 0 && ((uintptr_t)to & (WOS_LINE - 1)); n--) {                                            \
            WOS_PICK(type, pad)                                                                             \
        }                                                                                                   \
        for (; n >= (int)(WOS_LINE / sizeof(type)); n -= (int)(WOS_LINE / sizeof(type))) {                  \
            int i;                                                                                          \
            __asm__ __volatile__("dcbz 0,%0" : : "r" (to) : "memory");                                      \
            for (i = (int)(WOS_LINE / sizeof(type)); i > 0; i--) {                                          \
                WOS_PICK(type, pad)                                                                         \
            }                                                                                               \
        }                                                                                                   \
    }                                                                                                       \
    for (; n > 0; n--) {                                                                                    \
        WOS_PICK(type, pad)                                                                                 \
    }                                                                                                       \
}

WOS_GATHER(WOS_Gather16, Uint16, 0)
WOS_GATHER(WOS_Gather32, Uint32, 0)
/* The generic rotation path promotes opaque XRGB to ARGB before copying. */
WOS_GATHER(WOS_GatherXRGB, Uint32, 0xFF000000u)

static void WOS_Widen565(Uint32 *to, const Uint16 *from, int n)
{
    for (; n > 0; n--) {
        const Uint32 p = *from++;
        *to++ = 0xFF000000 | WOS_FivePair(p) | (WOS_Six(p) << 8);
    }
}

static void WOS_TurnRange(Sint32 start, Sint32 step, Sint32 end, int *from, int *to)
{
    int first = 0, past = *to;

    if (step > 0) {
        const Uint32 d = (Uint32)step;
        if (start < 0) {
            first = (int)(((Uint32)-start + d - 1) / d);
        }
        past = start < end ? (int)(((Uint32)(end - start) + d - 1) / d) : 0;
    } else if (step < 0) {
        const Uint32 d = (Uint32)-step;
        if (start >= end) {
            first = (int)((Uint32)(start - end) / d) + 1;
        }
        past = start >= 0 ? (int)((Uint32)start / d) + 1 : 0;
    } else if (start < 0 || start >= end) {
        past = 0;
    }
    *from = SDL_max(*from, first);
    *to = SDL_min(*to, past);
}

static Uint32 WOS_TurnSource(int size, int from, SDL_bool mirror, Uint32 *step)
{
    const Uint32 forward = ((Uint32)from << 16) / (Uint32)size;

    *step = mirror ? 0 - forward : forward;
    return forward / 2 + (mirror ? (Uint32)(size - 1) * forward : 0);
}

typedef struct WOS_Turn
{
    const Uint8 **row;
    int *col;
    Uint32 stepx;
    Uint32 stepy;
    int right;
    int down;
    Uint32 alpha;
} WOS_Turn;

static __attribute__((noinline)) void WOS_TurnBlend16(Uint16 *to, const WOS_Turn *t, Uint32 sdx, Uint32 sdy, int n)
{
    const Uint8 *const *row = t->row;
    const int *col = t->col;
    const Uint32 stepx = t->stepx, stepy = t->stepy;

    for (; n > 0; n--, to++) {
        const Uint32 s = *(const Uint32 *)(row[sdy >> 16] + col[sdx >> 16]);

        sdx += stepx;
        sdy += stepy;
        WOS_AlphaPixel16(to, s);
    }
}

static __attribute__((noinline)) void WOS_TurnBlend32(Uint32 *to, const WOS_Turn *t, Uint32 sdx, Uint32 sdy, int n)
{
    const Uint8 *const *row = t->row;
    const int *col = t->col;
    const Uint32 stepx = t->stepx, stepy = t->stepy;

    for (; n > 0; n--, to++) {
        const Uint32 s = *(const Uint32 *)(row[sdy >> 16] + col[sdx >> 16]);

        sdx += stepx;
        sdy += stepy;
        WOS_AlphaPixel32(to, s);
    }
}

SDL_FORCE_INLINE Uint32 WOS_MixFour(Uint32 c00, Uint32 c01, Uint32 c10, Uint32 c11, int ex, int ey, const int shift)
{
    const int a = (int)((c00 >> shift) & 0xFF), b = (int)((c10 >> shift) & 0xFF);
    const int up = a + ((((int)((c01 >> shift) & 0xFF) - a) * ex) >> 16);
    const int low = b + ((((int)((c11 >> shift) & 0xFF) - b) * ex) >> 16);

    return (Uint32)(up + (((low - up) * ey) >> 16));
}

SDL_FORCE_INLINE void WOS_GatherMix(void *to, const WOS_Turn *t, Uint32 sdx, Uint32 sdy, int n, const SDL_bool opaque, const SDL_bool to16)
{
    const Uint8 *const *row = t->row;
    const int *col = t->col;
    const Uint32 stepx = t->stepx, stepy = t->stepy, mask = t->alpha;
    const int right = t->right, down = t->down, both = right + down;
    Uint32 *word = (Uint32 *)to;
    Uint16 *half = (Uint16 *)to;

    for (; n > 0; n--) {
        const Uint8 *p = row[sdy >> 16] + col[sdx >> 16];
        const Uint32 c00 = *(const Uint32 *)p, c01 = *(const Uint32 *)(p + right);
        const Uint32 c10 = *(const Uint32 *)(p + down), c11 = *(const Uint32 *)(p + both);
        const int ex = (int)(sdx & 0xFFFF), ey = (int)(sdy & 0xFFFF);
        Uint32 c0, c1, c2;

        sdx += stepx;
        sdy += stepy;
        if (!opaque && !((c00 | c01 | c10 | c11) & mask)) {
            *word++ = 0;
            continue;
        }
        c0 = WOS_MixFour(c00, c01, c10, c11, ex, ey, 0);
        c1 = WOS_MixFour(c00, c01, c10, c11, ex, ey, 8);
        c2 = WOS_MixFour(c00, c01, c10, c11, ex, ey, 16);
        if (to16) {
            *half++ = (Uint16)(((c2 << 8) & 0xF800) | ((c1 << 3) & 0x07E0) | (c0 >> 3));
        } else {
            *word++ = c0 | (c1 << 8) | (c2 << 16) | ((opaque ? 255 : WOS_MixFour(c00, c01, c10, c11, ex, ey, 24)) << 24);
        }
    }
}

static __attribute__((noinline)) void WOS_GatherSmooth16(void *to, const WOS_Turn *t, Uint32 sdx, Uint32 sdy, int n)
{
    WOS_GatherMix(to, t, sdx, sdy, n, SDL_TRUE, SDL_TRUE);
}

static __attribute__((noinline)) void WOS_GatherSmooth(void *to, const WOS_Turn *t, Uint32 sdx, Uint32 sdy, int n)
{
    WOS_GatherMix(to, t, sdx, sdy, n, SDL_TRUE, SDL_FALSE);
}

static __attribute__((noinline)) void WOS_GatherSmoothAlpha(void *to, const WOS_Turn *t, Uint32 sdx, Uint32 sdy, int n)
{
    WOS_GatherMix(to, t, sdx, sdy, n, SDL_FALSE, SDL_FALSE);
}

static void WOS_DrawRow(SDL_Surface *src, Uint8 *to, int n)
{
    SDL_BlitInfo *info = &src->map->info;

    info->src = (Uint8 *)src->pixels;
    info->src_w = n;
    info->src_h = 1;
    info->src_pitch = src->pitch;
    info->src_skip = src->pitch - n * src->format->BytesPerPixel;
    info->dst = to;
    info->dst_w = n;
    info->dst_h = 1;
    info->dst_pitch = src->map->dst->pitch;
    info->dst_skip = info->dst_pitch - n * info->dst_fmt->BytesPerPixel;
    ((SDL_BlitFunc)src->map->data)(info);
}

static SDL_Surface *WOS_TurnPicture(SDL_Surface *src, const SDL_Rect *srcrect, int w, int h, SDL_bool early,
                                    Uint8 r, Uint8 g, Uint8 b, Uint8 a, void **memory)
{
    SDL_Surface *clone, *picture = NULL;
    SDL_Rect whole;

    *memory = SDL_malloc((size_t)w * (size_t)h * 4 + WOS_LINE);
    clone = SDL_CreateRGBSurfaceWithFormatFrom(src->pixels, src->w, src->h, src->format->BitsPerPixel, src->pitch, src->format->format);
    if (*memory && clone) {
        picture = SDL_CreateRGBSurfaceWithFormatFrom((void *)(((uintptr_t)*memory + WOS_LINE - 1) & ~(uintptr_t)(WOS_LINE - 1)),
                                                     w, h, 32, w * 4, SDL_PIXELFORMAT_ARGB8888);
    }
    if (picture) {
        whole.x = whole.y = 0;
        whole.w = w;
        whole.h = h;
        SDL_SetSurfaceBlendMode(clone, SDL_BLENDMODE_NONE);
        if (early) {
            SDL_SetSurfaceColorMod(clone, r, g, b);
            SDL_SetSurfaceAlphaMod(clone, a);
        }
        if (SDL_PrivateUpperBlitScaled(clone, srcrect, picture, &whole, SDL_ScaleModeLinear) < 0) {
            SDL_FreeSurface(picture);
            picture = NULL;
        }
    }
    SDL_FreeSurface(clone);
    if (!picture) {
        SDL_free(*memory);
        *memory = NULL;
    }
    return picture;
}

static void WOS_SetTurnTable(WOS_Mix *mix, const SDL_PixelFormat *sf, SDL_BlendMode blend, Uint8 r, Uint8 g, Uint8 b, Uint8 a, SDL_bool exact)
{
    Uint32 i;

    WOS_SetMix(mix, sf, sf, blend == SDL_BLENDMODE_BLEND ? SDL_COPY_BLEND : 0, r, g, b, a, WOS_TABLE_PIXELS);
    if (!exact && mix->row) {
        for (i = 0; i < 64; i++) {
            const Uint32 full = (i & 7) * 4 + ((i & 56) * 4145 >> 10);
            const Uint32 value = WOS_DIV255(full * g);
            if (mix->mode) {
                mix->table.part[32 + i] = (Uint8)WOS_DIV255(value * a);
            } else {
                mix->table.pixel[32 + i] = (Uint16)((value >> 2) << 5);
            }
        }
    }
}

static void WOS_WhiteStays(Uint32 *p, int n, Uint32 alpha)
{
    for (; n > 0; n--, p++) {
        if ((*p | alpha) == 0xFFFFFFFF) {
            *p = 0xFFFFFFFF;
        }
    }
}

enum
{
    WOS_TURN_PLAIN,
    WOS_TURN_BLEND,
    WOS_TURN_TABLE,
    WOS_TURN_STRIP
};

SDL_bool WOS_DrawTurned(SDL_Surface *src, const SDL_Rect *srcrect, SDL_Surface *dst, const SDL_Rect *target, const SDL_Rect *box,
                        double angle, double cangle, double sangle, const SDL_FPoint *center, int flip, SDL_bool smooth)
{
    const SDL_PixelFormat *sf = src->format, *df = dst->format;
    const int w = target->w, h = target->h, put = df->BytesPerPixel;
    const int left = target->x + box->x, top = target->y + box->y;
    const int x0 = SDL_max(0, dst->clip_rect.x - left), x1 = SDL_min(box->w, dst->clip_rect.x + dst->clip_rect.w - left);
    const int y0 = SDL_max(0, dst->clip_rect.y - top), y1 = SDL_min(box->h, dst->clip_rect.y + dst->clip_rect.h - top);
    const Sint32 stepx = (Sint32)(cangle * 65536.0), stepy = (Sint32)(sangle * 65536.0);
    int bpp = sf->BytesPerPixel, quarter = (int)(angle / 90), way, i, y;
    SDL_bool opaque = sf->Amask ? SDL_FALSE : SDL_TRUE;
    SDL_bool modulate, scaled, copy, mixed, early, zero, widen = SDL_FALSE, convert = SDL_FALSE, result = SDL_FALSE;
    SDL_Surface *picture = NULL, *strip = NULL, *strip32 = NULL, *last = NULL;
    void *memory = NULL, *picture_memory = NULL;
    SDL_Rect area = *srcrect;
    SDL_BlendMode blend;
    Uint8 r, g, b, a;
    WOS_Mix *mix;
    WOS_Turn turn;
    Uint8 *line;
    Uint32 at, step;

    if (SDL_GetSurfaceBlendMode(src, &blend) < 0 || SDL_GetSurfaceColorMod(src, &r, &g, &b) < 0 || SDL_GetSurfaceAlphaMod(src, &a) < 0) {
        return SDL_FALSE;
    }
    if ((blend != SDL_BLENDMODE_NONE && blend != SDL_BLENDMODE_BLEND && blend != SDL_BLENDMODE_ADD && blend != SDL_BLENDMODE_MOD && blend != SDL_BLENDMODE_MUL) ||
        (bpp != 2 && bpp != 4) || sf->palette || df->palette || SDL_HasColorKey(src) || SDL_MUSTLOCK(dst) || src->pixels == dst->pixels ||
        w <= 0 || h <= 0 || w > WOS_TURN_MAX || h > WOS_TURN_MAX || area.w <= 0 || area.h <= 0 ||
        area.x < 0 || area.y < 0 || area.w > src->w - area.x || area.h > src->h - area.y ||
        area.w > WOS_TURN_MAX || area.h > WOS_TURN_MAX ||
        !(center->x > -WOS_TURN_MAX && center->x < WOS_TURN_MAX && center->y > -WOS_TURN_MAX && center->y < WOS_TURN_MAX) ||
        (((uintptr_t)src->pixels | (uintptr_t)src->pitch) & (uintptr_t)(bpp - 1)) ||
        (((uintptr_t)dst->pixels | (uintptr_t)dst->pitch) & (uintptr_t)(put - 1))) {
        return SDL_FALSE;
    }
    if (x0 >= x1 || y0 >= y1) {
        return SDL_TRUE;
    }
    if (quarter != angle / 90) {
        quarter = -1;
    } else {
        quarter &= 3;
    }

    modulate = (r & g & b & a) != 255;
    scaled = area.w != w || area.h != h;
    mixed = smooth && quarter < 0;
    early = blend == SDL_BLENDMODE_NONE || blend == SDL_BLENDMODE_MOD || blend == SDL_BLENDMODE_MUL;
    zero = mixed && blend == SDL_BLENDMODE_NONE && (!opaque || a != 255);
    if (zero && df->format != SDL_PIXELFORMAT_RGB565 && df->format != SDL_PIXELFORMAT_ARGB8888 && df->format != SDL_PIXELFORMAT_RGB888) {
        return SDL_FALSE;
    }
    if (smooth && (scaled || (mixed && ((early && modulate) || (zero && sf->format != SDL_PIXELFORMAT_ARGB8888) || opaque || bpp != 4 || SDL_PIXELLAYOUT(sf->format) != SDL_PACKEDLAYOUT_8888 ||
                                        (sf->format != SDL_PIXELFORMAT_ARGB8888 && (w != src->w || h != src->h)))))) {
        picture = WOS_TurnPicture(src, &area, w, h, early, r, g, b, a, &picture_memory);
        if (!picture) {
            return SDL_FALSE;
        }
        if (early) {
            if (a != 255) {
                opaque = SDL_FALSE;
            }
            r = g = b = a = 255;
            modulate = SDL_FALSE;
        }
        src = picture;
        sf = src->format;
        bpp = 4;
        area.x = area.y = 0;
        area.w = w;
        area.h = h;
        scaled = SDL_FALSE;
    }

    copy = !modulate && (blend == SDL_BLENDMODE_NONE || (blend == SDL_BLENDMODE_BLEND && opaque));
    if (copy && (sf->format == df->format || zero || (mixed && df->format == SDL_PIXELFORMAT_RGB565))) {
        way = WOS_TURN_PLAIN;
    } else if (!mixed && !modulate && blend == SDL_BLENDMODE_BLEND && sf->format == SDL_PIXELFORMAT_ARGB8888 &&
               (df->format == SDL_PIXELFORMAT_RGB565 || df->format == SDL_PIXELFORMAT_ARGB8888 || df->format == SDL_PIXELFORMAT_RGB888)) {
        way = WOS_TURN_BLEND;
    } else if ((blend == SDL_BLENDMODE_NONE || blend == SDL_BLENDMODE_BLEND) && sf->format == SDL_PIXELFORMAT_RGB565 &&
               df->format == SDL_PIXELFORMAT_RGB565 && w * h >= WOS_TABLE_PIXELS) {
        way = WOS_TURN_TABLE;
    } else {
        way = WOS_TURN_STRIP;
        widen = scaled && sf->format == SDL_PIXELFORMAT_RGB565 && !(early && modulate);
        convert = widen || (!copy && ((early && modulate) || bpp != 4 || SDL_PIXELLAYOUT(sf->format) != SDL_PACKEDLAYOUT_8888 || !sf->Amask ||
                                      (sf->format != SDL_PIXELFORMAT_ARGB8888 && (scaled || w != src->w || h != src->h))));
    }

    memory = SDL_malloc(sizeof(*mix) + (size_t)h * sizeof(*turn.row) + (size_t)w * sizeof(*turn.col) + (size_t)(x1 - x0) * 8 + 3 * WOS_LINE);
    if (!memory) {
        goto done;
    }
    mix = (WOS_Mix *)memory;
    mix->row = NULL;
    turn.row = (const Uint8 **)(mix + 1);
    turn.col = (int *)(turn.row + h);
    turn.stepx = (Uint32)stepx;
    turn.stepy = (Uint32)stepy;
    turn.right = (flip & SDL_FLIP_HORIZONTAL) ? -4 : 4;
    turn.down = (flip & SDL_FLIP_VERTICAL) ? -src->pitch : src->pitch;
    turn.alpha = early ? 0xFFFFFFFF : sf->Amask;
    line = (Uint8 *)(((uintptr_t)(turn.col + w) + WOS_LINE - 1) & ~(uintptr_t)(WOS_LINE - 1));

    if (way == WOS_TURN_TABLE) {
        WOS_SetTurnTable(mix, sf, blend, r, g, b, a, scaled || blend == SDL_BLENDMODE_NONE);
        if (!mix->row) {
            way = WOS_TURN_PLAIN;
        }
    } else if (way == WOS_TURN_STRIP) {
        strip = SDL_CreateRGBSurfaceWithFormatFrom(line, x1 - x0, 1, sf->BitsPerPixel, (x1 - x0) * bpp, sf->format);
        if (!strip) {
            goto done;
        }
        last = strip;
        if (convert) {
            strip32 = SDL_CreateRGBSurfaceWithFormatFrom(line + (((x1 - x0) * 4 + WOS_LINE - 1) & ~(WOS_LINE - 1)), x1 - x0, 1, 32,
                                                         (x1 - x0) * 4, SDL_PIXELFORMAT_ARGB8888);
            if (!strip32) {
                goto done;
            }
            last = strip32;
            SDL_SetSurfaceBlendMode(strip32, SDL_BLENDMODE_NONE);
        }
        SDL_SetSurfaceBlendMode(strip, SDL_BLENDMODE_NONE);
        if (!copy) {
            SDL_Surface *modulated = early ? strip : last;
            SDL_SetSurfaceBlendMode(last, blend);
            SDL_SetSurfaceColorMod(modulated, r, g, b);
            SDL_SetSurfaceAlphaMod(modulated, a);
        }
        if ((convert && !widen && SDL_MapSurface(strip, strip32) < 0) || SDL_MapSurface(last, dst) < 0) {
            goto done;
        }
        if ((SDL_BlitFunc)last->map->data == WOS_BlitMix) {
            const SDL_bool color = last == strip || !early;
            WOS_SetMix(mix, last->format, df, WOS_MixMode(last->format, last->map->info.flags),
                       color ? r : 255, color ? g : 255, color ? b : 255, color ? a : 255, 0);
        }
    }

    at = WOS_TurnSource(h, area.h, (flip & SDL_FLIP_VERTICAL) ? SDL_TRUE : SDL_FALSE, &step);
    for (i = 0; i < h; i++) {
        turn.row[i] = (const Uint8 *)src->pixels + (area.y + (int)(at >> 16)) * src->pitch;
        at += step;
    }
    at = WOS_TurnSource(w, area.w, (flip & SDL_FLIP_HORIZONTAL) ? SDL_TRUE : SDL_FALSE, &step);
    for (i = 0; i < w; i++) {
        turn.col[i] = (area.x + (int)(at >> 16)) * bpp;
        at += step;
    }

    result = SDL_TRUE;
    for (y = y0; y < y1; y++) {
        int from = x0, to = x1, n;
        Sint32 sdx, sdy;
        Uint8 *pixels;

        if (quarter < 0) {
            const double src_x = (box->x + 0.5 - center->x);
            const double src_y = (box->y + y + 0.5 - center->y);
            sdx = (int)((stepx * src_x - stepy * src_y) + (int)(center->x * 65536.0) - 0x8000);
            sdy = (int)((stepy * src_x + stepx * src_y) + (int)(center->y * 65536.0) - 0x8000);
        } else {
            sdx = (quarter == 0 ? 0 : quarter == 1 ? y : quarter == 2 ? w - 1 : w - 1 - y) * 65536;
            sdy = (quarter == 0 ? y : quarter == 1 ? h - 1 : quarter == 2 ? h - 1 - y : 0) * 65536;
        }
        if (zero) {
            WOS_TurnRange(sdx, stepx, w << 16, &from, &to);
            WOS_TurnRange(sdy, stepy, h << 16, &from, &to);
            if (to > from) {
                SDL_memset((Uint8 *)dst->pixels + (top + y) * dst->pitch + (left + from) * put, 0, (to - from) * put);
            }
            from = x0;
            to = x1;
        }
        if (mixed) {
            sdx -= (flip & SDL_FLIP_HORIZONTAL) ? 65536 : 0;
            sdy -= (flip & SDL_FLIP_VERTICAL) ? 65536 : 0;
        }
        WOS_TurnRange(sdx, stepx, (mixed ? w - 1 : w) << 16, &from, &to);
        WOS_TurnRange(sdy, stepy, (mixed ? h - 1 : h) << 16, &from, &to);
        n = to - from;
        if (n <= 0) {
            continue;
        }
        sdx += from * stepx;
        sdy += from * stepy;
        pixels = (Uint8 *)dst->pixels + (top + y) * dst->pitch + (left + from) * put;
        switch (way) {
        case WOS_TURN_PLAIN:
            if (mixed) {
                Uint8 *start = line + ((uintptr_t)pixels & (WOS_LINE - 1));
                if (put == 2) {
                    WOS_GatherSmooth16(start, &turn, (Uint32)sdx, (Uint32)sdy, n);
                    if ((uintptr_t)pixels & 2) {
                        *(Uint16 *)pixels = *(Uint16 *)start;
                        pixels += 2;
                        start += 2;
                        n--;
                    }
                } else if (zero) {
                    WOS_GatherSmoothAlpha(start, &turn, (Uint32)sdx, (Uint32)sdy, n);
                    if (!df->Amask) {
                        for (i = 0; i < n; i++) {
                            ((Uint32 *)start)[i] &= 0x00FFFFFF;
                        }
                    }
                } else {
                    WOS_GatherSmooth(start, &turn, (Uint32)sdx, (Uint32)sdy, n);
                }
                WOS_CopyRow(pixels, start, n * put);
            } else if (bpp == 2) {
                WOS_Gather16((Uint16 *)pixels, turn.row, turn.col, (Uint32)sdx, (Uint32)sdy, stepx, stepy, n, SDL_TRUE);
            } else if (sf->format == SDL_PIXELFORMAT_RGB888 && df->format == SDL_PIXELFORMAT_RGB888) {
                WOS_GatherXRGB((Uint32 *)pixels, turn.row, turn.col, (Uint32)sdx, (Uint32)sdy, stepx, stepy, n, SDL_TRUE);
            } else {
                WOS_Gather32((Uint32 *)pixels, turn.row, turn.col, (Uint32)sdx, (Uint32)sdy, stepx, stepy, n, SDL_TRUE);
            }
            break;
        case WOS_TURN_BLEND:
            if (put == 2) {
                WOS_TurnBlend16((Uint16 *)pixels, &turn, (Uint32)sdx, (Uint32)sdy, n);
            } else {
                WOS_TurnBlend32((Uint32 *)pixels, &turn, (Uint32)sdx, (Uint32)sdy, n);
            }
            break;
        case WOS_TURN_TABLE:
            WOS_Gather16((Uint16 *)line, turn.row, turn.col, (Uint32)sdx, (Uint32)sdy, stepx, stepy, n, SDL_FALSE);
            WOS_MixRow(mix, pixels, line, n);
            break;
        default:
            if (mixed) {
                if (opaque) {
                    WOS_GatherSmooth(line, &turn, (Uint32)sdx, (Uint32)sdy, n);
                } else {
                    WOS_GatherSmoothAlpha(line, &turn, (Uint32)sdx, (Uint32)sdy, n);
                }
            } else if (bpp == 2) {
                WOS_Gather16((Uint16 *)line, turn.row, turn.col, (Uint32)sdx, (Uint32)sdy, stepx, stepy, n, SDL_FALSE);
            } else {
                WOS_Gather32((Uint32 *)line, turn.row, turn.col, (Uint32)sdx, (Uint32)sdy, stepx, stepy, n, SDL_FALSE);
            }
            if (widen) {
                WOS_Widen565((Uint32 *)strip32->pixels, (const Uint16 *)line, n);
            } else if (convert) {
                WOS_DrawRow(strip, (Uint8 *)strip32->pixels, n);
            }
            if (blend == SDL_BLENDMODE_MUL) {
                WOS_WhiteStays((Uint32 *)last->pixels, n, last->format->Amask);
            }
            if (mix->row) {
                WOS_MixRow(mix, pixels, last->pixels, n);
            } else {
                WOS_DrawRow(last, pixels, n);
            }
            break;
        }
    }

done:
    SDL_FreeSurface(strip32);
    SDL_FreeSurface(strip);
    SDL_FreeSurface(picture);
    SDL_free(memory);
    SDL_free(picture_memory);
    return result;
}

#endif
