#include "../../SDL_internal.h"

#if defined(WARPUP)

#include "SDL_wosblit.h"

#define WOS_TABLE_PIXELS 128
#define WOS_LINE 32

typedef union WOS_Pixels
{
    Uint32 word[WOS_LINE];
    Uint16 half[WOS_LINE];
} WOS_Pixels;

static void WOS_Row565Table(const WOS_Mix *mix, Uint16 *dst, const void *src, int n)
{
    const Uint16 *s = (const Uint16 *)src;
    const Uint16 *r = mix->table.pixel, *g = r + 32, *b = r + 96;

    for (; n > 0; n--) {
        const Uint32 pixel = *s++;
        *dst++ = r[pixel >> 11] | g[(pixel >> 5) & 63] | b[pixel & 31];
    }
}

static void WOS_Row565BlendTable(const WOS_Mix *mix, Uint16 *dst, const void *src, int n)
{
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

SDL_FORCE_INLINE void WOS_RowMix(const WOS_Mix *mix, Uint16 *dst, const void *src, int n,
                                 const SDL_bool src16, const int mode, const SDL_bool modulate)
{
    const Uint8 *five = SDL_expand_byte[3], *six = SDL_expand_byte[2];
    const int rs = mix->rs, gs = mix->gs, bs = mix->bs, as = mix->as;
    const Uint32 r = mix->r, g = mix->g, b = mix->b, a = mix->a;
    const SDL_bool src_alpha = mix->src_alpha;
    const Uint16 *half = (const Uint16 *)src;
    const Uint32 *word = (const Uint32 *)src;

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

static void WOS_Row8888(const WOS_Mix *mix, Uint16 *dst, const void *src, int n)
{
    WOS_RowMix(mix, dst, src, n, SDL_FALSE, 0, SDL_FALSE);
}

static void WOS_Row8888Modulate(const WOS_Mix *mix, Uint16 *dst, const void *src, int n)
{
    WOS_RowMix(mix, dst, src, n, SDL_FALSE, 0, SDL_TRUE);
}

static void WOS_Row8888Blend(const WOS_Mix *mix, Uint16 *dst, const void *src, int n)
{
    WOS_RowMix(mix, dst, src, n, SDL_FALSE, SDL_COPY_BLEND, SDL_FALSE);
}

static void WOS_Row8888BlendModulate(const WOS_Mix *mix, Uint16 *dst, const void *src, int n)
{
    WOS_RowMix(mix, dst, src, n, SDL_FALSE, SDL_COPY_BLEND, SDL_TRUE);
}

static void WOS_Row8888Any(const WOS_Mix *mix, Uint16 *dst, const void *src, int n)
{
    WOS_RowMix(mix, dst, src, n, SDL_FALSE, mix->mode, SDL_TRUE);
}

static void WOS_Row565Any(const WOS_Mix *mix, Uint16 *dst, const void *src, int n)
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

SDL_bool WOS_CanMix565(const SDL_PixelFormat *src, const SDL_PixelFormat *dst, int flags)
{
    const int mode = flags & WOS_MIX_MODES;

    if (dst->format != SDL_PIXELFORMAT_RGB565 || (flags & SDL_COPY_COLORKEY) || (mode & (mode - 1))) {
        return SDL_FALSE;
    }
    return src->format == SDL_PIXELFORMAT_RGB565 ||
           (src->BytesPerPixel == 4 && src->format != SDL_PIXELFORMAT_ARGB2101010 && !src->palette &&
            !src->Rloss && !src->Gloss && !src->Bloss && (!src->Amask || !src->Aloss));
}

void WOS_SetMix565(WOS_Mix *mix, const SDL_PixelFormat *src, int mode, Uint32 r, Uint32 g, Uint32 b, Uint32 a, int pixels)
{
    const SDL_bool modulate_color = (r & g & b) != 255;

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
    if (mode == SDL_COPY_BLEND && !mix->src_alpha && a == 255) {
        mode = 0;
    }
    mix->mode = mode;
    if (mix->src16) {
        if (!mode && !modulate_color) {
            mix->row = NULL;
        } else if (pixels >= WOS_TABLE_PIXELS && (!mode || mode == SDL_COPY_BLEND)) {
            WOS_FillTables(mix);
            mix->row = mode ? WOS_Row565BlendTable : WOS_Row565Table;
        } else {
            mix->row = WOS_Row565Any;
        }
    } else if (!mode) {
        mix->row = modulate_color ? WOS_Row8888Modulate : WOS_Row8888;
    } else if (mode == SDL_COPY_BLEND) {
        mix->row = modulate_color || a != 255 ? WOS_Row8888BlendModulate : WOS_Row8888Blend;
    } else {
        mix->row = WOS_Row8888Any;
    }
}

static void WOS_ScaleRow565(const WOS_Mix *mix, Uint16 *dst, const Uint8 *src, int n, Uint32 step)
{
    const Uint32 *word = (const Uint32 *)src;
    const Uint16 *half = (const Uint16 *)src;
    WOS_Pixels line;
    Uint32 at = step / 2;

    while (n > 0) {
        const int count = SDL_min(n, WOS_LINE);
        int i;
        if (!mix->row) {
            for (i = 0; i < count; i++, at += step) {
                dst[i] = half[at >> 16];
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
            mix->row(mix, dst, &line, count);
        }
        dst += count;
        n -= count;
    }
}

void WOS_Blit565(SDL_BlitInfo *info)
{
    const int flags = info->flags;
    const int w = info->dst_w, h = info->dst_h;
    const SDL_bool color = (flags & SDL_COPY_MODULATE_COLOR) != 0;
    const SDL_bool same = info->src_w == w && info->src_h == h;
    Uint8 *dst = info->dst;
    WOS_Mix mix;
    int y;

    WOS_SetMix565(&mix, info->src_fmt, flags & WOS_MIX_MODES, color ? info->r : 255, color ? info->g : 255,
                  color ? info->b : 255, (flags & SDL_COPY_MODULATE_ALPHA) ? info->a : 255, w * h);
    if (same) {
        const Uint8 *src = info->src;
        for (y = 0; y < h; y++) {
            if (mix.row) {
                mix.row(&mix, (Uint16 *)dst, src, w);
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
            WOS_ScaleRow565(&mix, (Uint16 *)dst, info->src + (at >> 16) * info->src_pitch, w, step_x);
            at += step_y;
            dst += info->dst_pitch;
        }
    }
}

#endif
