#include "../../SDL_internal.h"

#if defined(WARPUP)

#include "SDL_wosblit.h"

#define WOS_GROUP 8
#define WOS_FADE  1
#define WOS_TINT  2
#define WOS_FULL  3

SDL_FORCE_INLINE Uint32 WOS_DivOne(Uint32 x)
{
    return (x + 1 + (x >> 8)) >> 8;
}

SDL_FORCE_INLINE Uint32 WOS_FullPair(Uint32 x)
{
    const Uint32 over = x & 0x01000100;

    return (x | (over - (over >> 8))) & WOS_PAIR;
}

SDL_FORCE_INLINE void WOS_PutPixel(void *to, Uint32 rb, Uint32 ag, Uint32 keep, const SDL_bool to16)
{
    if (to16) {
        *(Uint16 *)to = (Uint16)(((rb >> 8) & 0xF800) | ((ag << 3) & 0x07E0) | ((rb >> 3) & 0x001F));
    } else {
        *(Uint32 *)to = (rb | (ag << 8)) & keep;
    }
}

SDL_FORCE_INLINE void WOS_RowPixel(void *to, Uint32 s, Uint32 r, Uint32 g, Uint32 b, Uint32 a, Uint32 keep,
                                   const int mode, const int modulate, const SDL_bool to16)
{
    Uint32 rb = s & WOS_PAIR, ag = (s >> 8) & WOS_PAIR, alpha, old_rb, old_ag;

    if (modulate == WOS_TINT) {
        rb = WOS_DivPair(WOS_Times(r, rb >> 16) + (rb & 0xFF) * b);
        ag = WOS_DivPair(WOS_Times(a, ag >> 16) + (ag & 0xFF) * g);
    }
    if (!mode) {
        if (modulate == WOS_FADE) {
            ag = (WOS_DivOne((ag >> 16) * a) << 16) | (ag & 0xFF);
        }
        WOS_PutPixel(to, rb, ag, keep, to16);
        return;
    }
    alpha = modulate == WOS_FULL ? 255 : ag >> 16;
    if (modulate == WOS_FADE) {
        alpha = WOS_DivOne(alpha * a);
    }
    if (mode == WOS_COPY_OVER && !alpha) {
        return;
    }
    if (mode == SDL_COPY_BLEND) {
        if (alpha == 255) {
            WOS_PutPixel(to, rb, ag, keep, to16);
            return;
        }
        if (!alpha && keep == 0xFFFFFFFF) {
            return;
        }
    }
    if (to16) {
        const Uint32 old = *(const Uint16 *)to;
        old_rb = WOS_FivePair(old);
        old_ag = WOS_Six(old);
    } else {
        const Uint32 old = *(const Uint32 *)to;
        old_rb = old & WOS_PAIR;
        old_ag = (old >> 8) & WOS_PAIR;
    }
    switch (mode) {
    case SDL_COPY_BLEND:
        rb = WOS_DivPair(rb * alpha) + WOS_DivPair(old_rb * (255 - alpha));
        ag = WOS_DivPair((0x00FF0000 | (ag & 0xFF)) * alpha) + WOS_DivPair(old_ag * (255 - alpha));
        break;
    case WOS_COPY_OVER:
    {
        const Uint32 rest = 255 - alpha;
        const Uint32 less = ((old_rb | 0x01000100) - rb) & 0x01000100;
        const Uint32 new_g = ag & 0xFF, old_g = old_ag & 0xFF, old_a = old_ag >> 16;
        const Uint32 less_g = ((old_g | 0x0100) - new_g) & 0x0100;
        const Uint32 sum = WOS_DivPair(((old_a * alpha) << 16) + new_g * alpha + old_g * rest + less_g - (less_g >> 7));

        rb = WOS_DivPair(rb * alpha + old_rb * rest + less - (less >> 7));
        ag = ((alpha + old_a - (sum >> 16)) << 16) | (sum & 0xFF);
        break;
    }
    case SDL_COPY_ADD:
        ag &= 0xFF;
        if (alpha != 255) {
            rb = WOS_DivPair(rb * alpha);
            ag = WOS_DivOne(ag * alpha);
        }
        rb = WOS_FullPair(rb + old_rb);
        ag = WOS_FullPair(ag + old_ag);
        break;
    case SDL_COPY_MOD:
        rb = WOS_DivPair(WOS_Times(old_rb & 0x00FF0000, rb >> 16) + (rb & 0xFF) * (old_rb & 0xFF));
        ag = WOS_DivOne((ag & 0xFF) * (old_ag & 0xFF)) | (old_ag & 0x00FF0000);
        break;
    default:
    {
        const Uint32 rest = 255 - alpha;
        Uint32 red = ((rb >> 16) + rest) * (old_rb >> 16);
        Uint32 green = ((ag & 0xFF) + rest) * (old_ag & 0xFF);
        Uint32 blue = ((rb & 0xFF) + rest) * (old_rb & 0xFF);

        if (red > 255 * 255) {
            red = 255 * 255;
        }
        if (green > 255 * 255) {
            green = 255 * 255;
        }
        if (blue > 255 * 255) {
            blue = 255 * 255;
        }
        rb = WOS_DivPair((red << 16) | blue);
        ag = WOS_DivOne(green) | (old_ag & 0x00FF0000);
        break;
    }
    }
    WOS_PutPixel(to, rb, ag, keep, to16);
}

SDL_FORCE_INLINE void WOS_RowARGB(const WOS_Mix *mix, void *dst, const void *src, int n,
                                  const int mode, const int modulate, const SDL_bool to16)
{
    const Uint32 *from = (const Uint32 *)src;
    const Uint32 set = mix->set, keep = mix->keep;
    const Uint32 take = mix->src_alpha ? 0xFFFFFFFF : 0x00FFFFFF;
    const Uint32 r = mix->r << 16, g = mix->g, b = mix->b, a = modulate == WOS_FADE ? mix->a : mix->a << 16;
    const int put = to16 ? 2 : 4;
    Uint8 *to = (Uint8 *)dst;
    int i;

    for (; n >= WOS_GROUP; n -= WOS_GROUP) {
        __builtin_prefetch(to + 64);
        __builtin_prefetch(from + 16);
        for (i = WOS_GROUP; i > 0; i--) {
            WOS_RowPixel(to, (mode == WOS_COPY_OVER || modulate == WOS_FULL ? *from & take : *from) | set, r, g, b, a, keep, mode, modulate, to16);
            from++;
            to += put;
        }
    }
    for (; n > 0; n--) {
        WOS_RowPixel(to, (mode == WOS_COPY_OVER || modulate == WOS_FULL ? *from & take : *from) | set, r, g, b, a, keep, mode, modulate, to16);
        from++;
        to += put;
    }
}

#define WOS_ROW(name, mode, modulate, to16)                                         \
static void name(const WOS_Mix *mix, void *dst, const void *src, int n)             \
{                                                                                   \
    WOS_RowARGB(mix, dst, src, n, mode, modulate, to16);                            \
}

WOS_ROW(WOS_RowPlain32, 0, 0, SDL_FALSE)
WOS_ROW(WOS_RowTake32, 0, WOS_FULL, SDL_FALSE)
WOS_ROW(WOS_RowFade32, 0, WOS_FADE, SDL_FALSE)
WOS_ROW(WOS_RowColor32, 0, WOS_TINT, SDL_FALSE)
WOS_ROW(WOS_RowBlend32, SDL_COPY_BLEND, 0, SDL_FALSE)
WOS_ROW(WOS_RowBlendFade32, SDL_COPY_BLEND, WOS_FADE, SDL_FALSE)
WOS_ROW(WOS_RowBlendColor32, SDL_COPY_BLEND, WOS_TINT, SDL_FALSE)
WOS_ROW(WOS_RowAdd32, SDL_COPY_ADD, 0, SDL_FALSE)
WOS_ROW(WOS_RowAddFull32, SDL_COPY_ADD, WOS_FULL, SDL_FALSE)
WOS_ROW(WOS_RowAddFade32, SDL_COPY_ADD, WOS_FADE, SDL_FALSE)
WOS_ROW(WOS_RowAddColor32, SDL_COPY_ADD, WOS_TINT, SDL_FALSE)
WOS_ROW(WOS_RowMod32, SDL_COPY_MOD, 0, SDL_FALSE)
WOS_ROW(WOS_RowModColor32, SDL_COPY_MOD, WOS_TINT, SDL_FALSE)
WOS_ROW(WOS_RowMul32, SDL_COPY_MUL, 0, SDL_FALSE)
WOS_ROW(WOS_RowMulFade32, SDL_COPY_MUL, WOS_FADE, SDL_FALSE)
WOS_ROW(WOS_RowMulColor32, SDL_COPY_MUL, WOS_TINT, SDL_FALSE)
WOS_ROW(WOS_RowOver32, WOS_COPY_OVER, 0, SDL_FALSE)
WOS_ROW(WOS_RowBlendFade16, SDL_COPY_BLEND, WOS_FADE, SDL_TRUE)
WOS_ROW(WOS_RowAdd16, SDL_COPY_ADD, 0, SDL_TRUE)
WOS_ROW(WOS_RowAddFull16, SDL_COPY_ADD, WOS_FULL, SDL_TRUE)
WOS_ROW(WOS_RowAddFade16, SDL_COPY_ADD, WOS_FADE, SDL_TRUE)
WOS_ROW(WOS_RowMod16, SDL_COPY_MOD, 0, SDL_TRUE)
WOS_ROW(WOS_RowMul16, SDL_COPY_MUL, 0, SDL_TRUE)
WOS_ROW(WOS_RowMulFade16, SDL_COPY_MUL, WOS_FADE, SDL_TRUE)
WOS_ROW(WOS_RowMulColor16, SDL_COPY_MUL, WOS_TINT, SDL_TRUE)
WOS_ROW(WOS_RowOver16, WOS_COPY_OVER, 0, SDL_TRUE)

static void WOS_RowWiden32(const WOS_Mix *mix, void *dst, const void *src, int n)
{
    const Uint16 *from = (const Uint16 *)src;
    const Uint32 set = mix->set & mix->keep;
    Uint32 *to = (Uint32 *)dst;
    int i;

    for (; n > 0 && ((uintptr_t)to & 31); n--) {
        const Uint32 p = *from++;
        *to++ = set | WOS_FivePair(p) | (WOS_Six(p) << 8);
    }
    for (; n >= 8; n -= 8) {
        __asm__ __volatile__("dcbz 0,%0" : : "r" (to) : "memory");
        for (i = 8; i > 0; i--) {
            const Uint32 p = *from++;
            *to++ = set | WOS_FivePair(p) | (WOS_Six(p) << 8);
        }
    }
    for (; n > 0; n--) {
        const Uint32 p = *from++;
        *to++ = set | WOS_FivePair(p) | (WOS_Six(p) << 8);
    }
}

static void WOS_FetchWiden(const WOS_Mix *mix, Uint32 *to, const void *src, int n)
{
    const Uint16 *from = (const Uint16 *)src;

    (void)mix;
    for (; n > 0; n--) {
        const Uint32 p = *from++;
        *to++ = WOS_FivePair(p) | (WOS_Six(p) << 8);
    }
}

static void WOS_FetchOrder(const WOS_Mix *mix, Uint32 *to, const void *src, int n)
{
    const Uint32 *from = (const Uint32 *)src;
    const int rs = mix->rs, gs = mix->gs, bs = mix->bs, as = mix->as;

    for (; n > 0; n--) {
        const Uint32 p = *from++;
        *to++ = (((p >> as) & 0xFF) << 24) | (((p >> rs) & 0xFF) << 16) | (((p >> gs) & 0xFF) << 8) | ((p >> bs) & 0xFF);
    }
}

void WOS_PickRow(WOS_Mix *mix)
{
    const SDL_bool tint = (mix->r & mix->g & mix->b) != 255, fade = mix->a != 255;
    const SDL_bool to16 = mix->put == 2;

    mix->set = mix->src_alpha ? 0 : mix->mode == WOS_COPY_OVER ? mix->a << 24 : 0xFF000000;
    if (mix->src16) {
        mix->fetch = WOS_FetchWiden;
    } else if (mix->rs != 16 || mix->gs != 8 || mix->bs != 0) {
        mix->fetch = WOS_FetchOrder;
    } else {
        mix->fetch = NULL;
    }
    switch (mix->mode) {
    case 0:
        if (tint) {
            mix->row = WOS_RowColor32;
        } else if (mix->src_alpha) {
            mix->row = fade && (mix->keep >> 24) ? WOS_RowFade32 : WOS_RowPlain32;
        } else {
            mix->set = mix->a << 24;
            if (mix->src16) {
                mix->fetch = NULL;
                mix->row = WOS_RowWiden32;
            } else {
                mix->row = fade ? WOS_RowTake32 : WOS_RowPlain32;
            }
        }
        break;
    case SDL_COPY_BLEND:
        if (to16) {
            mix->row = WOS_RowBlendFade16;
        } else {
            mix->row = tint ? WOS_RowBlendColor32 : fade ? WOS_RowBlendFade32 : WOS_RowBlend32;
        }
        break;
    case WOS_COPY_OVER:
        mix->row = to16 ? WOS_RowOver16 : WOS_RowOver32;
        break;
    case SDL_COPY_ADD:
        if (to16) {
            mix->row = fade ? WOS_RowAddFade16 : mix->src_alpha ? WOS_RowAdd16 : WOS_RowAddFull16;
        } else {
            mix->row = tint ? WOS_RowAddColor32 : fade ? WOS_RowAddFade32 : mix->src_alpha ? WOS_RowAdd32 : WOS_RowAddFull32;
        }
        break;
    case SDL_COPY_MOD:
        if (to16) {
            mix->row = WOS_RowMod16;
        } else {
            mix->row = tint ? WOS_RowModColor32 : WOS_RowMod32;
        }
        break;
    default:
        if (to16) {
            mix->row = tint ? WOS_RowMulColor16 : fade ? WOS_RowMulFade16 : WOS_RowMul16;
        } else {
            mix->row = tint ? WOS_RowMulColor32 : fade ? WOS_RowMulFade32 : WOS_RowMul32;
        }
        break;
    }
}

void WOS_MixRow(const WOS_Mix *mix, void *dst, const void *src, int n)
{
    const int get = mix->src16 ? 2 : 4;
    const Uint8 *from = (const Uint8 *)src;
    Uint8 *to = (Uint8 *)dst;

    if (!mix->fetch) {
        mix->row(mix, dst, src, n);
        return;
    }
    while (n > 0) {
        Uint32 line[WOS_STRIP];
        const int count = SDL_min(n, WOS_STRIP);

        mix->fetch(mix, line, from, count);
        mix->row(mix, to, line, count);
        from += count * get;
        to += count * mix->put;
        n -= count;
    }
}

void WOS_RowAlpha16(const WOS_Mix *mix, void *dst, const void *src, int n)
{
    const Uint32 *from = (const Uint32 *)src;
    Uint16 *to = (Uint16 *)dst;

    (void)mix;
    for (; n > 0; n--) {
        WOS_AlphaPixel16(to++, *from++);
    }
}

void WOS_RowAlpha32(const WOS_Mix *mix, void *dst, const void *src, int n)
{
    const Uint32 *from = (const Uint32 *)src;
    Uint32 *to = (Uint32 *)dst;

    (void)mix;
    for (; n > 0; n--) {
        WOS_AlphaPixel32(to++, *from++);
    }
}

enum
{
    WOS_NO_KIND,
    WOS_RGB565,
    WOS_RGB555,
    WOS_RGB24,
    WOS_BGR24,
    WOS_RGB32
};

#define WOS_SKIP 0x80000000u

static int WOS_Kind(const SDL_PixelFormat *f)
{
    if (f->palette) {
        return WOS_NO_KIND;
    }
    if (f->BytesPerPixel == 2 && f->Bmask == 0x001F) {
        if (f->Rmask == 0xF800 && f->Gmask == 0x07E0) {
            return WOS_RGB565;
        }
        return f->Rmask == 0x7C00 && f->Gmask == 0x03E0 ? WOS_RGB555 : WOS_NO_KIND;
    }
    if (f->format == SDL_PIXELFORMAT_RGB24) {
        return WOS_RGB24;
    }
    if (f->format == SDL_PIXELFORMAT_BGR24) {
        return WOS_BGR24;
    }
    if (f->BytesPerPixel == 4 && f->format != SDL_PIXELFORMAT_ARGB2101010 && !f->Rloss && !f->Gloss && !f->Bloss && (!f->Amask || !f->Aloss)) {
        return WOS_RGB32;
    }
    return WOS_NO_KIND;
}

SDL_bool WOS_CanConvert(const SDL_PixelFormat *src, const SDL_PixelFormat *dst, SDL_bool key)
{
    const int from = WOS_Kind(src), to = WOS_Kind(dst);

    if (from == WOS_NO_KIND || to == WOS_NO_KIND || (src->Amask && (src->BytesPerPixel == 2 || (dst->Amask && dst->BytesPerPixel == 2)))) {
        return SDL_FALSE;
    }
    return !key || src->BytesPerPixel == 2 || dst->BytesPerPixel == 2;
}

SDL_FORCE_INLINE void WOS_FetchKind(Uint32 *to, const Uint8 *from, int n, const int kind, const SDL_PixelFormat *f,
                                    const SDL_bool key, Uint32 mask, Uint32 ckey)
{
    const int rs = f->Rshift, gs = f->Gshift, bs = f->Bshift;

    for (; n > 0; n--) {
        Uint32 p, c;
        switch (kind) {
        case WOS_RGB565:
            p = *(const Uint16 *)from;
            c = WOS_FivePair(p) | (WOS_Six(p) << 8);
            from += 2;
            break;
        case WOS_RGB555:
            p = *(const Uint16 *)from;
            c = WOS_FivePair(((p << 1) & 0xF800) | (p & 0x1F)) | (((((p >> 5) & 0x1F) * 1053) >> 7) << 8);
            from += 2;
            break;
        case WOS_RGB24:
        case WOS_BGR24:
            c = kind == WOS_RGB24 ? ((Uint32)from[0] << 16) | ((Uint32)from[1] << 8) | from[2] :
                                    ((Uint32)from[2] << 16) | ((Uint32)from[1] << 8) | from[0];
            p = (Uint32)((c >> 16) << rs) | (((c >> 8) & 0xFF) << gs) | ((c & 0xFF) << bs);
            from += 3;
            break;
        default:
            p = *(const Uint32 *)from;
            c = (((p >> rs) & 0xFF) << 16) | (((p >> gs) & 0xFF) << 8) | ((p >> bs) & 0xFF);
            from += 4;
            break;
        }
        *to++ = key && (p & mask) == ckey ? WOS_SKIP : c;
    }
}

SDL_FORCE_INLINE void WOS_StoreKind(Uint8 *to, const Uint32 *from, int n, const int kind, const SDL_PixelFormat *f,
                                    Uint32 set, const SDL_bool key)
{
    const int rs = f->Rshift, gs = f->Gshift, bs = f->Bshift, put = f->BytesPerPixel;

    for (; n > 0; n--, to += put) {
        const Uint32 c = *from++;
        if (key && (c & WOS_SKIP)) {
            continue;
        }
        switch (kind) {
        case WOS_RGB565:
            *(Uint16 *)to = (Uint16)(((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F));
            break;
        case WOS_RGB555:
            *(Uint16 *)to = (Uint16)(((c >> 9) & 0x7C00) | ((c >> 6) & 0x03E0) | ((c >> 3) & 0x001F) | set);
            break;
        case WOS_RGB24:
            to[0] = (Uint8)(c >> 16);
            to[1] = (Uint8)(c >> 8);
            to[2] = (Uint8)c;
            break;
        case WOS_BGR24:
            to[0] = (Uint8)c;
            to[1] = (Uint8)(c >> 8);
            to[2] = (Uint8)(c >> 16);
            break;
        default:
            *(Uint32 *)to = (((c >> 16) & 0xFF) << rs) | (((c >> 8) & 0xFF) << gs) | ((c & 0xFF) << bs) | set;
            break;
        }
    }
}

#define WOS_EACH_KIND(kind, call) \
    switch (kind) {               \
    case WOS_RGB565:              \
        call(WOS_RGB565);         \
        break;                    \
    case WOS_RGB555:              \
        call(WOS_RGB555);         \
        break;                    \
    case WOS_RGB24:               \
        call(WOS_RGB24);          \
        break;                    \
    case WOS_BGR24:               \
        call(WOS_BGR24);          \
        break;                    \
    default:                      \
        call(WOS_RGB32);          \
        break;                    \
    }

static __attribute__((noinline)) void WOS_FetchStrip(Uint32 *to, const Uint8 *from, int n, int kind, const SDL_PixelFormat *f)
{
#define WOS_FETCH(k) WOS_FetchKind(to, from, n, k, f, SDL_FALSE, 0, 0)
    WOS_EACH_KIND(kind, WOS_FETCH)
}

static __attribute__((noinline)) void WOS_FetchStripKey(Uint32 *to, const Uint8 *from, int n, int kind, const SDL_PixelFormat *f, Uint32 mask, Uint32 ckey)
{
#define WOS_FETCH_KEY(k) WOS_FetchKind(to, from, n, k, f, SDL_TRUE, mask, ckey)
    WOS_EACH_KIND(kind, WOS_FETCH_KEY)
}

static __attribute__((noinline)) void WOS_StoreStrip(Uint8 *to, const Uint32 *from, int n, int kind, const SDL_PixelFormat *f, Uint32 set)
{
#define WOS_STORE(k) WOS_StoreKind(to, from, n, k, f, set, SDL_FALSE)
    WOS_EACH_KIND(kind, WOS_STORE)
}

static __attribute__((noinline)) void WOS_StoreStripKey(Uint8 *to, const Uint32 *from, int n, int kind, const SDL_PixelFormat *f, Uint32 set)
{
#define WOS_STORE_KEY(k) WOS_StoreKind(to, from, n, k, f, set, SDL_TRUE)
    WOS_EACH_KIND(kind, WOS_STORE_KEY)
}

static void WOS_Reorder(Uint32 *to, const Uint32 *from, int n, const SDL_PixelFormat *sf, const SDL_PixelFormat *df, Uint32 set)
{
    const int rs = sf->Rshift, gs = sf->Gshift, bs = sf->Bshift, as = sf->Ashift;
    const int rd = df->Rshift, gd = df->Gshift, bd = df->Bshift, ad = df->Ashift;
    const Uint32 alpha = sf->Amask && df->Amask ? 0xFF : 0;

    for (; n > 0; n--) {
        const Uint32 p = *from++;
        *to++ = (((p >> rs) & 0xFF) << rd) | (((p >> gs) & 0xFF) << gd) | (((p >> bs) & 0xFF) << bd) | (((p >> as) & alpha) << ad) | set;
    }
}

void WOS_Convert(SDL_BlitInfo *info)
{
    const SDL_PixelFormat *sf = info->src_fmt, *df = info->dst_fmt;
    const SDL_bool key = (info->flags & SDL_COPY_COLORKEY) != 0;
    const int from_kind = WOS_Kind(sf), to_kind = WOS_Kind(df);
    const Uint32 set = df->Amask && !sf->Amask ? (((Uint32)info->a >> df->Aloss) << df->Ashift) & df->Amask : 0;
    const Uint32 mask = ~sf->Amask, ckey = info->colorkey & mask;
    const Uint8 *src = info->src;
    Uint8 *dst = info->dst;
    int h;

    for (h = info->dst_h; h > 0; h--) {
        if (from_kind == WOS_RGB32 && to_kind == WOS_RGB32) {
            WOS_Reorder((Uint32 *)dst, (const Uint32 *)src, info->dst_w, sf, df, set);
        } else {
            const Uint8 *from = src;
            Uint8 *to = dst;
            int n = info->dst_w;

            while (n > 0) {
                Uint32 line[WOS_STRIP];
                const int count = SDL_min(n, WOS_STRIP);

                if (key) {
                    WOS_FetchStripKey(line, from, count, from_kind, sf, mask, ckey);
                    WOS_StoreStripKey(to, line, count, to_kind, df, set);
                } else {
                    WOS_FetchStrip(line, from, count, from_kind, sf);
                    WOS_StoreStrip(to, line, count, to_kind, df, set);
                }
                from += count * sf->BytesPerPixel;
                to += count * df->BytesPerPixel;
                n -= count;
            }
        }
        src += info->src_pitch;
        dst += info->dst_pitch;
    }
}

#define WOS_FILL_TABLE 64

SDL_FORCE_INLINE void WOS_TableLoop(Uint16 *table, const Uint32 *part, Uint32 rest, const SDL_BlendMode mode)
{
    int i, k;

    for (k = 0; k < 3; k++) {
        const Uint8 *expand = SDL_expand_byte[k == 1 ? 2 : 3];
        const int down = k == 1 ? 2 : 3, up = k == 0 ? 11 : k == 1 ? 5 : 0;
        const Uint32 p = part[k];
        for (i = k == 1 ? 64 : 32; i > 0; i--) {
            const Uint32 old = *expand++;
            Uint32 v;
            if (mode == SDL_BLENDMODE_BLEND) {
                v = WOS_DivOne(old * rest) + p;
            } else if (mode == SDL_BLENDMODE_ADD) {
                v = SDL_min(old + p, 255);
            } else if (mode == SDL_BLENDMODE_MOD) {
                v = WOS_DivOne(old * p);
            } else {
                v = SDL_min(WOS_DivOne(old * p) + WOS_DivOne(old * rest), 255);
            }
            *table++ = (Uint16)((v >> down) << up);
        }
    }
}

static __attribute__((noinline)) void WOS_FillTable(Uint16 *table, SDL_BlendMode mode, const Uint32 *part, Uint32 rest)
{
    switch (mode) {
    case SDL_BLENDMODE_BLEND:
        WOS_TableLoop(table, part, rest, SDL_BLENDMODE_BLEND);
        break;
    case SDL_BLENDMODE_ADD:
        WOS_TableLoop(table, part, rest, SDL_BLENDMODE_ADD);
        break;
    case SDL_BLENDMODE_MOD:
        WOS_TableLoop(table, part, rest, SDL_BLENDMODE_MOD);
        break;
    default:
        WOS_TableLoop(table, part, rest, SDL_BLENDMODE_MUL);
        break;
    }
}

static void WOS_FillBlend16(Uint8 *dst, int pitch, int w, int h, const Uint16 *table)
{
    const Uint16 *r = table, *g = r + 32, *b = r + 96;
    int i;

    for (; h > 0; h--) {
        Uint16 *to = (Uint16 *)dst;
        int n = w;
        while (n > 0) {
            __builtin_prefetch(to + 32);
            for (i = SDL_min(n, 16); i > 0; i--) {
                const Uint32 p = *to;
                *to++ = r[p >> 11] | g[(p >> 5) & 63] | b[p & 31];
            }
            n -= 16;
        }
        dst += pitch;
    }
}

SDL_FORCE_INLINE void WOS_FillPixel32(Uint32 *to, Uint32 r, Uint32 g, Uint32 b, Uint32 rb, Uint32 ag, Uint32 rest, Uint32 keep, const SDL_BlendMode mode)
{
    const Uint32 old = *to, old_rb = old & WOS_PAIR, old_ag = (old >> 8) & WOS_PAIR;
    Uint32 new_rb, new_ag;

    switch (mode) {
    case SDL_BLENDMODE_BLEND:
        new_rb = WOS_DivPair(old_rb * rest) + rb;
        new_ag = WOS_DivPair(old_ag * rest) + ag;
        break;
    case SDL_BLENDMODE_ADD:
        new_rb = WOS_FullPair(old_rb + rb);
        new_ag = WOS_FullPair(old_ag + (ag & 0xFF));
        break;
    case SDL_BLENDMODE_MOD:
        new_rb = WOS_DivPair(WOS_Times(r, old_rb >> 16) + (old_rb & 0xFF) * b);
        new_ag = WOS_DivOne((old_ag & 0xFF) * g) | (old_ag & 0x00FF0000);
        break;
    default:
        new_rb = WOS_FullPair(WOS_DivPair(WOS_Times(r, old_rb >> 16) + (old_rb & 0xFF) * b) + WOS_DivPair(old_rb * rest));
        new_ag = WOS_FullPair(WOS_DivOne((old_ag & 0xFF) * g) + WOS_DivOne((old_ag & 0xFF) * rest)) | (old_ag & 0x00FF0000);
        break;
    }
    *to = (new_rb | (new_ag << 8)) & keep;
}

#define WOS_FILL(name, mode)                                                                                                  \
static void name(Uint8 *dst, int pitch, int w, int h, const Uint32 *part, Uint32 a, Uint32 keep)                              \
{                                                                                                                             \
    const Uint32 r = part[0] << 16, g = part[1], b = part[2], rest = 255 - a;                                                 \
    const Uint32 rb = r | b, ag = (a << 16) | g;                                                                              \
    for (; h > 0; h--) {                                                                                                      \
        Uint32 *to = (Uint32 *)dst;                                                                                           \
        int i, n;                                                                                                             \
        for (n = w; n >= WOS_GROUP; n -= WOS_GROUP) {                                                                         \
            __builtin_prefetch(to + 16);                                                                                      \
            for (i = WOS_GROUP; i > 0; i--) {                                                                                 \
                WOS_FillPixel32(to++, r, g, b, rb, ag, rest, keep, mode);                                                     \
            }                                                                                                                 \
        }                                                                                                                     \
        for (; n > 0; n--) {                                                                                                  \
            WOS_FillPixel32(to++, r, g, b, rb, ag, rest, keep, mode);                                                         \
        }                                                                                                                     \
        dst += pitch;                                                                                                         \
    }                                                                                                                         \
}

WOS_FILL(WOS_FillBlend32, SDL_BLENDMODE_BLEND)
WOS_FILL(WOS_FillAdd32, SDL_BLENDMODE_ADD)
WOS_FILL(WOS_FillMod32, SDL_BLENDMODE_MOD)
WOS_FILL(WOS_FillMul32, SDL_BLENDMODE_MUL)

typedef struct
{
    int n;
    int d;
    int down;
    int up;
    int both;
    int back;
} WOS_Line;

static void WOS_Line16(Uint8 *dst, const WOS_Line *line, SDL_BlendMode mode, const Uint32 *part, Uint32 rest)
{
    Uint16 table[128];
    const Uint16 *r = table, *g = r + 32, *b = r + 96;
    const int down = line->down, up = line->up, both = line->both, back = line->back;
    int d = line->d, n;

    WOS_FillTable(table, mode, part, rest);
    for (n = line->n; n > 0; n--) {
        const int same = d >> 31;
        const Uint32 p = *(const Uint16 *)dst;

        *(Uint16 *)dst = r[p >> 11] | g[(p >> 5) & 63] | b[p & 31];
        dst += both + (back & same);
        d += down + (up & same);
    }
}

#define WOS_LINE32(name, mode)                                                                                \
static void name(Uint8 *dst, const WOS_Line *line, const Uint32 *part, Uint32 a, Uint32 keep)                \
{                                                                                                             \
    const Uint32 r = part[0] << 16, g = part[1], b = part[2], rest = 255 - a;                                 \
    const Uint32 rb = r | b, ag = (a << 16) | g;                                                              \
    const int down = line->down, up = line->up, both = line->both, back = line->back;                         \
    int d = line->d, n;                                                                                       \
    for (n = line->n; n > 0; n--) {                                                                           \
        const int same = d >> 31;                                                                             \
        WOS_FillPixel32((Uint32 *)dst, r, g, b, rb, ag, rest, keep, mode);                                    \
        dst += both + (back & same);                                                                          \
        d += down + (up & same);                                                                              \
    }                                                                                                         \
}

WOS_LINE32(WOS_LineBlend32, SDL_BLENDMODE_BLEND)
WOS_LINE32(WOS_LineMod32, SDL_BLENDMODE_MOD)
WOS_LINE32(WOS_LineMul32, SDL_BLENDMODE_MUL)

SDL_bool WOS_BlendLine(SDL_Surface *dst, int x1, int y1, int x2, int y2, SDL_BlendMode mode, Uint8 r, Uint8 g, Uint8 b, Uint8 a, SDL_bool draw_end)
{
    const SDL_PixelFormat *f = dst->format;
    const int put = f->BytesPerPixel;
    const int dx = SDL_abs(x2 - x1), dy = SDL_abs(y2 - y1), most = SDL_max(dx, dy), least = SDL_min(dx, dy);
    const int side = x2 < x1 ? -put : put, below = y2 < y1 ? -dst->pitch : dst->pitch;
    Uint8 *to = (Uint8 *)dst->pixels + y1 * dst->pitch + x1 * put;
    Uint32 part[3];
    WOS_Line line;

    if (mode != SDL_BLENDMODE_BLEND && mode != SDL_BLENDMODE_MOD && mode != SDL_BLENDMODE_MUL) {
        return SDL_FALSE;
    }
    line.n = most + (draw_end ? 1 : 0);
    line.d = 2 * least - most;
    line.down = 2 * (least - most);
    line.up = 2 * most;
    line.both = side + below;
    line.back = dx >= dy ? -below : -side;
    part[0] = r;
    part[1] = g;
    part[2] = b;
    if (f->format == SDL_PIXELFORMAT_RGB565) {
        if (line.n < WOS_FILL_TABLE) {
            return SDL_FALSE;
        }
        WOS_Line16(to, &line, mode, part, 255 - (Uint32)a);
        return SDL_TRUE;
    }
    if (f->format == SDL_PIXELFORMAT_ARGB8888 || f->format == SDL_PIXELFORMAT_RGB888) {
        const Uint32 keep = f->Amask | 0x00FFFFFF;
        if (mode == SDL_BLENDMODE_BLEND) {
            WOS_LineBlend32(to, &line, part, a, keep);
        } else if (mode == SDL_BLENDMODE_MOD) {
            WOS_LineMod32(to, &line, part, a, keep);
        } else {
            WOS_LineMul32(to, &line, part, a, keep);
        }
        return SDL_TRUE;
    }
    return SDL_FALSE;
}

#define WOS_EACH_POINT(type, action)                                                              \
    for (; n > 0; n--, points++) {                                                                \
        const Uint32 x = (Uint32)points->x - left, y = (Uint32)points->y - top;                   \
        if (x < w && y < h) {                                                                     \
            type *to = (type *)(base + (int)y * pitch + (int)x * (int)sizeof(type));              \
            action;                                                                               \
        }                                                                                         \
    }

#define WOS_POINT_AREA                                                                            \
    const Uint32 left = (Uint32)dst->clip_rect.x, top = (Uint32)dst->clip_rect.y;                 \
    const Uint32 w = (Uint32)dst->clip_rect.w, h = (Uint32)dst->clip_rect.h;                      \
    const int pitch = dst->pitch;                                                                 \
    Uint8 *base = (Uint8 *)dst->pixels + dst->clip_rect.y * pitch + dst->clip_rect.x * dst->format->BytesPerPixel;

SDL_bool WOS_DrawPoints(SDL_Surface *dst, const SDL_Point *points, int n, Uint32 color)
{
    WOS_POINT_AREA

    if (dst->clip_rect.w <= 0 || dst->clip_rect.h <= 0) {
        return SDL_TRUE;
    }
    if (dst->format->BytesPerPixel == 2) {
        WOS_EACH_POINT(Uint16, *to = (Uint16)color)
        return SDL_TRUE;
    }
    if (dst->format->BytesPerPixel == 4) {
        WOS_EACH_POINT(Uint32, *to = color)
        return SDL_TRUE;
    }
    return SDL_FALSE;
}

static __attribute__((noinline)) void WOS_Points16(const SDL_Surface *dst, const SDL_Point *points, int n, SDL_BlendMode mode, const Uint32 *part, Uint32 rest)
{
    Uint16 table[128];
    const Uint16 *r = table, *g = r + 32, *b = r + 96;
    WOS_POINT_AREA

    WOS_FillTable(table, mode, part, rest);
    WOS_EACH_POINT(Uint16, const Uint32 p = *to; *to = r[p >> 11] | g[(p >> 5) & 63] | b[p & 31])
}

#define WOS_POINTS32(name, mode)                                                                  \
static void name(const SDL_Surface *dst, const SDL_Point *points, int n, const Uint32 *part, Uint32 a) \
{                                                                                                 \
    const Uint32 r = part[0] << 16, g = part[1], b = part[2], rest = 255 - a;                     \
    const Uint32 rb = r | b, ag = (a << 16) | g, keep = dst->format->Amask | 0x00FFFFFF;          \
    WOS_POINT_AREA                                                                                \
                                                                                                  \
    WOS_EACH_POINT(Uint32, WOS_FillPixel32(to, r, g, b, rb, ag, rest, keep, mode))                \
}

WOS_POINTS32(WOS_PointsBlend32, SDL_BLENDMODE_BLEND)
WOS_POINTS32(WOS_PointsAdd32, SDL_BLENDMODE_ADD)
WOS_POINTS32(WOS_PointsMod32, SDL_BLENDMODE_MOD)
WOS_POINTS32(WOS_PointsMul32, SDL_BLENDMODE_MUL)

SDL_bool WOS_BlendPoints(SDL_Surface *dst, const SDL_Point *points, int count, SDL_BlendMode mode, Uint8 r, Uint8 g, Uint8 b, Uint8 a)
{
    const Uint32 format = dst->format->format;
    Uint32 part[3];

    if (mode != SDL_BLENDMODE_BLEND && mode != SDL_BLENDMODE_ADD && mode != SDL_BLENDMODE_MOD && mode != SDL_BLENDMODE_MUL) {
        return SDL_FALSE;
    }
    if (dst->clip_rect.w <= 0 || dst->clip_rect.h <= 0) {
        return SDL_TRUE;
    }
    part[0] = r;
    part[1] = g;
    part[2] = b;
    if (format == SDL_PIXELFORMAT_RGB565 && count >= WOS_FILL_TABLE) {
        WOS_Points16(dst, points, count, mode, part, 255 - (Uint32)a);
        return SDL_TRUE;
    }
    if (format == SDL_PIXELFORMAT_ARGB8888 || format == SDL_PIXELFORMAT_RGB888) {
        if (mode == SDL_BLENDMODE_BLEND) {
            WOS_PointsBlend32(dst, points, count, part, a);
        } else if (mode == SDL_BLENDMODE_ADD) {
            WOS_PointsAdd32(dst, points, count, part, a);
        } else if (mode == SDL_BLENDMODE_MOD) {
            WOS_PointsMod32(dst, points, count, part, a);
        } else {
            WOS_PointsMul32(dst, points, count, part, a);
        }
        return SDL_TRUE;
    }
    return SDL_FALSE;
}

SDL_bool WOS_BlendFill(SDL_Surface *dst, const SDL_Rect *rect, SDL_BlendMode mode, Uint8 r, Uint8 g, Uint8 b, Uint8 a)
{
    WOS_Table table;

    table.ready = SDL_FALSE;
    table.left = 1;
    return WOS_BlendFillNext(&table, dst, rect, mode, r, g, b, a);
}

SDL_bool WOS_BlendFillNext(WOS_Table *table, SDL_Surface *dst, const SDL_Rect *rect, SDL_BlendMode mode, Uint8 r, Uint8 g, Uint8 b, Uint8 a)
{
    const SDL_PixelFormat *f = dst->format;
    Uint8 *to = (Uint8 *)dst->pixels + rect->y * dst->pitch + rect->x * f->BytesPerPixel;
    Uint32 part[3];

    if ((mode != SDL_BLENDMODE_BLEND && mode != SDL_BLENDMODE_ADD && mode != SDL_BLENDMODE_MOD && mode != SDL_BLENDMODE_MUL) ||
        rect->w <= 0 || rect->h <= 0) {
        return SDL_FALSE;
    }
    part[0] = r;
    part[1] = g;
    part[2] = b;
    if (f->format == SDL_PIXELFORMAT_RGB565) {
        if (!table->ready) {
            const int area = rect->w * rect->h;
            if (area < WOS_FILL_TABLE && area * SDL_min(table->left, WOS_FILL_TABLE) < WOS_FILL_TABLE) {
                return SDL_FALSE;
            }
            WOS_FillTable(table->entry, mode, part, 255 - (Uint32)a);
            table->ready = SDL_TRUE;
        }
        WOS_FillBlend16(to, dst->pitch, rect->w, rect->h, table->entry);
        return SDL_TRUE;
    }
    if (f->format == SDL_PIXELFORMAT_ARGB8888 || f->format == SDL_PIXELFORMAT_RGB888) {
        const Uint32 keep = f->Amask | 0x00FFFFFF;
        if (mode == SDL_BLENDMODE_BLEND) {
            WOS_FillBlend32(to, dst->pitch, rect->w, rect->h, part, a, keep);
        } else if (mode == SDL_BLENDMODE_ADD) {
            WOS_FillAdd32(to, dst->pitch, rect->w, rect->h, part, a, keep);
        } else if (mode == SDL_BLENDMODE_MOD) {
            WOS_FillMod32(to, dst->pitch, rect->w, rect->h, part, a, keep);
        } else {
            WOS_FillMul32(to, dst->pitch, rect->w, rect->h, part, a, keep);
        }
        return SDL_TRUE;
    }
    return SDL_FALSE;
}

#endif
