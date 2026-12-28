#include "../../SDL_internal.h"

#if defined(WARPUP)

#include "SDL_render.h"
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

#define WOS_PAIR 0x00FF00FFu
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

#define WOS_PICK(type)                                         \
    *to++ = *(const type *)(row[sdy >> 16] + col[sdx >> 16]);  \
    sdx += (Uint32)stepx;                                      \
    sdy += (Uint32)stepy;

#define WOS_GATHER(name, type)                                                                              \
static void name(type *to, const Uint8 *const *row, const int *col, Uint32 sdx, Uint32 sdy,                 \
                 Sint32 stepx, Sint32 stepy, int n, SDL_bool whole_lines)                                   \
{                                                                                                           \
    if (whole_lines) {                                                                                      \
        for (; n > 0 && ((uintptr_t)to & (WOS_LINE - 1)); n--) {                                            \
            WOS_PICK(type)                                                                                  \
        }                                                                                                   \
        for (; n >= (int)(WOS_LINE / sizeof(type)); n -= (int)(WOS_LINE / sizeof(type))) {                  \
            int i;                                                                                          \
            __asm__ __volatile__("dcbz 0,%0" : : "r" (to) : "memory");                                      \
            for (i = (int)(WOS_LINE / sizeof(type)); i > 0; i--) {                                          \
                WOS_PICK(type)                                                                              \
            }                                                                                               \
        }                                                                                                   \
    }                                                                                                       \
    for (; n > 0; n--) {                                                                                    \
        WOS_PICK(type)                                                                                      \
    }                                                                                                       \
}

WOS_GATHER(WOS_Gather16, Uint16)
WOS_GATHER(WOS_Gather32, Uint32)

static void WOS_Widen565(Uint32 *to, const Uint16 *from, int n)
{
    for (; n > 0; n--) {
        const Uint32 p = *from++;
        const Uint32 rb = (((p << 5) & 0x1F0000) | (p & 0x1F)) * 1053;
        const Uint32 g = ((p >> 5) & 0x3F) * 4145;
        *to++ = 0xFF000000 | ((rb >> 7) & 0x00FF00FF) | ((g >> 2) & 0xFF00);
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

SDL_bool WOS_DrawTurned(SDL_Surface *src, const SDL_Rect *srcrect, SDL_Surface *dst, const SDL_Rect *target, const SDL_Rect *box,
                        double angle, double cangle, double sangle, const SDL_FPoint *center, int flip)
{
    const SDL_PixelFormat *sf = src->format, *df = dst->format;
    const int bpp = sf->BytesPerPixel, w = target->w, h = target->h;
    const int left = target->x + box->x, top = target->y + box->y;
    const int x0 = SDL_max(0, dst->clip_rect.x - left), x1 = SDL_min(box->w, dst->clip_rect.x + dst->clip_rect.w - left);
    const int y0 = SDL_max(0, dst->clip_rect.y - top), y1 = SDL_min(box->h, dst->clip_rect.y + dst->clip_rect.h - top);
    const Sint32 stepx = (Sint32)(cangle * 65536.0), stepy = (Sint32)(sangle * 65536.0);
    int quarter = (int)(angle / 90);
    SDL_bool modulate, scaled, widen, convert, copy, direct, result = SDL_FALSE;
    SDL_Surface *strip = NULL, *strip32 = NULL;
    SDL_BlendMode blend;
    Uint8 r, g, b, a;
    const Uint8 **row;
    Uint8 *memory, *line;
    int *col;
    Uint32 at, step;
    int i, y;

    if (SDL_GetSurfaceBlendMode(src, &blend) < 0 || SDL_GetSurfaceColorMod(src, &r, &g, &b) < 0 || SDL_GetSurfaceAlphaMod(src, &a) < 0) {
        return SDL_FALSE;
    }
    if ((blend != SDL_BLENDMODE_NONE && blend != SDL_BLENDMODE_BLEND && blend != SDL_BLENDMODE_ADD) ||
        (bpp != 2 && bpp != 4) || sf->palette || df->palette || SDL_HasColorKey(src) || SDL_MUSTLOCK(dst) || src->pixels == dst->pixels ||
        w <= 0 || h <= 0 || w > WOS_TURN_MAX || h > WOS_TURN_MAX || srcrect->w <= 0 || srcrect->h <= 0 ||
        srcrect->x < 0 || srcrect->y < 0 || srcrect->w > src->w - srcrect->x || srcrect->h > src->h - srcrect->y ||
        srcrect->w > WOS_TURN_MAX || srcrect->h > WOS_TURN_MAX ||
        !(center->x > -WOS_TURN_MAX && center->x < WOS_TURN_MAX && center->y > -WOS_TURN_MAX && center->y < WOS_TURN_MAX) ||
        (((uintptr_t)src->pixels | (uintptr_t)src->pitch) & (uintptr_t)(bpp - 1)) ||
        (((uintptr_t)dst->pixels | (uintptr_t)dst->pitch) & (uintptr_t)(df->BytesPerPixel - 1))) {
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
    copy = !modulate && (blend == SDL_BLENDMODE_NONE || (blend == SDL_BLENDMODE_BLEND && !sf->Amask));
    direct = copy && sf->format == df->format;
    scaled = srcrect->w != w || srcrect->h != h;
    widen = !direct && scaled && sf->format == SDL_PIXELFORMAT_RGB565 && !(blend == SDL_BLENDMODE_NONE && modulate);
    convert = widen || (!copy && (blend == SDL_BLENDMODE_NONE || bpp != 4 || SDL_PIXELLAYOUT(sf->format) != SDL_PACKEDLAYOUT_8888 || !sf->Amask ||
                                  (sf->format != SDL_PIXELFORMAT_ARGB8888 && (scaled || w != src->w || h != src->h))));

    memory = (Uint8 *)SDL_malloc((size_t)h * sizeof(*row) + (size_t)w * sizeof(*col) + (size_t)(x1 - x0) * 8 + 2 * WOS_LINE);
    if (!memory) {
        return SDL_FALSE;
    }
    row = (const Uint8 **)memory;
    col = (int *)(row + h);
    line = (Uint8 *)(((uintptr_t)(col + w) + WOS_LINE - 1) & ~(uintptr_t)(WOS_LINE - 1));
    if (!direct) {
        strip = SDL_CreateRGBSurfaceWithFormatFrom(line, x1 - x0, 1, sf->BitsPerPixel, (x1 - x0) * bpp, sf->format);
        if (!strip) {
            goto done;
        }
        if (convert) {
            line += ((x1 - x0) * 4 + WOS_LINE - 1) & ~(WOS_LINE - 1);
            strip32 = SDL_CreateRGBSurfaceWithFormatFrom(line, x1 - x0, 1, 32, (x1 - x0) * 4, SDL_PIXELFORMAT_ARGB8888);
            if (!strip32) {
                goto done;
            }
        }
        SDL_SetSurfaceBlendMode(strip, SDL_BLENDMODE_NONE);
        if (convert) {
            SDL_SetSurfaceBlendMode(strip32, SDL_BLENDMODE_NONE);
        }
        if (!copy) {
            SDL_Surface *last = convert ? strip32 : strip;
            SDL_Surface *modulated = blend == SDL_BLENDMODE_NONE ? strip : last;
            SDL_SetSurfaceBlendMode(last, blend);
            SDL_SetSurfaceColorMod(modulated, r, g, b);
            SDL_SetSurfaceAlphaMod(modulated, a);
        }
    }

    at = WOS_TurnSource(h, srcrect->h, (flip & SDL_FLIP_VERTICAL) ? SDL_TRUE : SDL_FALSE, &step);
    for (i = 0; i < h; i++) {
        row[i] = (const Uint8 *)src->pixels + (srcrect->y + (int)(at >> 16)) * src->pitch;
        at += step;
    }
    at = WOS_TurnSource(w, srcrect->w, (flip & SDL_FLIP_HORIZONTAL) ? SDL_TRUE : SDL_FALSE, &step);
    for (i = 0; i < w; i++) {
        col[i] = (srcrect->x + (int)(at >> 16)) * bpp;
        at += step;
    }

    result = SDL_TRUE;
    for (y = y0; y < y1; y++) {
        int from = x0, to = x1, n;
        Sint32 sdx, sdy;
        Uint8 *pixels;

        if (quarter < 0) {
            const double src_x = (box->x + 0 + 0.5 - center->x);
            const double src_y = (box->y + y + 0.5 - center->y);
            sdx = (int)((stepx * src_x - stepy * src_y) + (int)(center->x * 65536.0) - 0x8000);
            sdy = (int)((stepy * src_x + stepx * src_y) + (int)(center->y * 65536.0) - 0x8000);
        } else {
            sdx = (quarter == 0 ? 0 : quarter == 1 ? y : quarter == 2 ? w - 1 : w - 1 - y) * 65536;
            sdy = (quarter == 0 ? y : quarter == 1 ? h - 1 : quarter == 2 ? h - 1 - y : 0) * 65536;
        }
        WOS_TurnRange(sdx, stepx, w << 16, &from, &to);
        WOS_TurnRange(sdy, stepy, h << 16, &from, &to);
        n = to - from;
        if (n <= 0) {
            continue;
        }
        sdx += from * stepx;
        sdy += from * stepy;
        pixels = direct ? (Uint8 *)dst->pixels + (top + y) * dst->pitch + (left + from) * bpp : (Uint8 *)strip->pixels;
        if (bpp == 2) {
            WOS_Gather16((Uint16 *)pixels, row, col, (Uint32)sdx, (Uint32)sdy, stepx, stepy, n, direct);
        } else {
            WOS_Gather32((Uint32 *)pixels, row, col, (Uint32)sdx, (Uint32)sdy, stepx, stepy, n, direct);
        }
        if (!direct) {
            SDL_Rect whole, place;
            whole.x = whole.y = 0;
            whole.w = n;
            whole.h = 1;
            if (widen) {
                WOS_Widen565((Uint32 *)strip32->pixels, (const Uint16 *)pixels, n);
            } else if (convert) {
                place = whole;
                if (SDL_LowerBlit(strip, &whole, strip32, &place) < 0) {
                    result = SDL_FALSE;
                    break;
                }
            }
            place.x = left + from;
            place.y = top + y;
            place.w = n;
            place.h = 1;
            if (SDL_LowerBlit(convert ? strip32 : strip, &whole, dst, &place) < 0) {
                result = SDL_FALSE;
                break;
            }
        }
    }

done:
    SDL_FreeSurface(strip32);
    SDL_FreeSurface(strip);
    SDL_free(memory);
    return result;
}

#endif
