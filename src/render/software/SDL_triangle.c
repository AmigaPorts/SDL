/*
  Simple DirectMedia Layer
  Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
*/
#include "../../SDL_internal.h"

#if SDL_VIDEO_RENDER_SW

#include <limits.h>

#include "SDL_surface.h"
#include "SDL_triangle.h"

#include "../../video/SDL_blit.h"
#ifdef WARPUP
#include "../../video/warpos/SDL_wosblit.h"
#endif

/* fixed points bits precision
 * Set to 1, so that it can start rendering wth middle of a pixel precision.
 * It doesn't need to be increased.
 * But, if increased too much, it overflows (srcx, srcy) coordinates used for filling with texture.
 * (which could be turned to int64).
 */
#define FP_BITS 1

#define COLOR_EQ(c1, c2) ((c1).r == (c2).r && (c1).g == (c2).g && (c1).b == (c2).b && (c1).a == (c2).a)

#ifdef WARPUP
__attribute__((noinline))
#endif
static void SDL_BlitTriangle_Slow(SDL_BlitInfo *info,
                                  SDL_Point s2_x_area, SDL_Rect dstrect, int area, int bias_w0, int bias_w1, int bias_w2,
                                  int d2d1_y, int d1d2_x, int d0d2_y, int d2d0_x, int d1d0_y, int d0d1_x,
                                  int s2s0_x, int s2s1_x, int s2s0_y, int s2s1_y, int w0_row, int w1_row, int w2_row,
                                  SDL_Color c0, SDL_Color c1, SDL_Color c2, int is_uniform);

#if 0
int SDL_BlitTriangle(SDL_Surface *src, const SDL_Point srcpoints[3], SDL_Surface *dst, const SDL_Point dstpoints[3])
{
    int i;
    SDL_Point points[6];

    if (src == NULL || dst == NULL) {
        return -1;
    }

    for (i = 0; i < 3; i++) {
        if (srcpoints[i].x < 0 || srcpoints[i].y < 0 || srcpoints[i].x >= src->w || srcpoints[i].y >= src->h) {
            return SDL_SetError("Values of 'srcpoints' out of bounds");
        }
    }

    points[0] = srcpoints[0];
    points[1] = dstpoints[0];
    points[2] = srcpoints[1];
    points[3] = dstpoints[1];
    points[4] = srcpoints[2];
    points[5] = dstpoints[2];
    for (i = 0; i < 3; i++) {
        trianglepoint_2_fixedpoint(&points[2 * i + 1]);
    }
    return SDL_SW_BlitTriangle(src, dst, points);
}

int SDL_FillTriangle(SDL_Surface *dst, const SDL_Point points[3], Uint32 color)
{
    int i;
    SDL_Point points_tmp[3];
    if (dst == NULL) {
        return -1;
    }
    for (i = 0; i < 3; i++) {
        points_tmp[i] = points[i];
        trianglepoint_2_fixedpoint(&points_tmp[i]);
    }
    return SDL_SW_FillTriangle(dst, points_tmp, SDL_BLENDMODE_NONE, color);
}
#endif

/* cross product AB x AC */
static Sint64 cross_product(const SDL_Point *a, const SDL_Point *b, int c_x, int c_y)
{
    return ((Sint64)(b->x - a->x)) * ((Sint64)(c_y - a->y)) - ((Sint64)(b->y - a->y)) * ((Sint64)(c_x - a->x));
}

/* check for top left rules */
static int is_top_left(const SDL_Point *a, const SDL_Point *b, int is_clockwise)
{
    if (is_clockwise) {
        if (a->y == b->y && a->x < b->x) {
            return 1;
        }
        if (b->y < a->y) {
            return 1;
        }
    } else {
        if (a->y == b->y && b->x < a->x) {
            return 1;
        }
        if (a->y < b->y) {
            return 1;
        }
    }
    return 0;
}

/* x = (y << FP_BITS) */
/* prevent runtime error: left shift of negative value */
#define PRECOMP(x, y)               \
        val = y;                    \
        if (val >= 0) {             \
            x = val << FP_BITS;     \
        } else {                    \
            val *= -1;              \
            x = val << FP_BITS;     \
            x *= -1;                \
        }

void trianglepoint_2_fixedpoint(SDL_Point *a)
{
    int val;
    PRECOMP(a->x, a->x);
    PRECOMP(a->y, a->y);
}

/* bounding rect of three points (in fixed point) */
static void bounding_rect_fixedpoint(const SDL_Point *a, const SDL_Point *b, const SDL_Point *c, SDL_Rect *r)
{
    int min_x = SDL_min(a->x, SDL_min(b->x, c->x));
    int max_x = SDL_max(a->x, SDL_max(b->x, c->x));
    int min_y = SDL_min(a->y, SDL_min(b->y, c->y));
    int max_y = SDL_max(a->y, SDL_max(b->y, c->y));
    /* points are in fixed point, shift back */
    r->x = min_x >> FP_BITS;
    r->y = min_y >> FP_BITS;
    r->w = (max_x - min_x) >> FP_BITS;
    r->h = (max_y - min_y) >> FP_BITS;
}

/* bounding rect of three points */
static void bounding_rect(const SDL_Point *a, const SDL_Point *b, const SDL_Point *c, SDL_Rect *r)
{
    int min_x = SDL_min(a->x, SDL_min(b->x, c->x));
    int max_x = SDL_max(a->x, SDL_max(b->x, c->x));
    int min_y = SDL_min(a->y, SDL_min(b->y, c->y));
    int max_y = SDL_max(a->y, SDL_max(b->y, c->y));
    r->x = min_x;
    r->y = min_y;
    r->w = (max_x - min_x);
    r->h = (max_y - min_y);
}

/* Triangle rendering, using Barycentric coordinates (w0, w1, w2)
 *
 * The cross product isn't computed from scratch at each iteration,
 * but optimized using constant step increments
 *
 */

#define TRIANGLE_BEGIN_LOOP                                                        \
    {                                                                              \
        int x, y;                                                                  \
        for (y = 0; y < dstrect.h; y++) {                                          \
            /* y start */                                                          \
            Sint64 w0 = w0_row;                                                    \
            Sint64 w1 = w1_row;                                                    \
            Sint64 w2 = w2_row;                                                    \
            for (x = 0; x < dstrect.w; x++) {                                      \
                /* In triangle */                                                  \
                if (w0 + bias_w0 >= 0 && w1 + bias_w1 >= 0 && w2 + bias_w2 >= 0) { \
                    Uint8 *dptr = (Uint8 *)dst_ptr + x * dstbpp;

/* Use 64 bits precision to prevent overflow when interpolating color / texture with wide triangles */
#define TRIANGLE_GET_TEXTCOORD                                                          \
    int srcx = (int)(((Sint64)w0 * s2s0_x + (Sint64)w1 * s2s1_x + s2_x_area.x) / area); \
    int srcy = (int)(((Sint64)w0 * s2s0_y + (Sint64)w1 * s2s1_y + s2_x_area.y) / area);

#define TRIANGLE_GET_MAPPED_COLOR                                                      \
    int r = (int)(((Sint64)w0 * c0.r + (Sint64)w1 * c1.r + (Sint64)w2 * c2.r) / area); \
    int g = (int)(((Sint64)w0 * c0.g + (Sint64)w1 * c1.g + (Sint64)w2 * c2.g) / area); \
    int b = (int)(((Sint64)w0 * c0.b + (Sint64)w1 * c1.b + (Sint64)w2 * c2.b) / area); \
    int a = (int)(((Sint64)w0 * c0.a + (Sint64)w1 * c1.a + (Sint64)w2 * c2.a) / area); \
    int color = SDL_MapRGBA(format, r, g, b, a);

#define TRIANGLE_GET_COLOR                                                             \
    int r = (int)(((Sint64)w0 * c0.r + (Sint64)w1 * c1.r + (Sint64)w2 * c2.r) / area); \
    int g = (int)(((Sint64)w0 * c0.g + (Sint64)w1 * c1.g + (Sint64)w2 * c2.g) / area); \
    int b = (int)(((Sint64)w0 * c0.b + (Sint64)w1 * c1.b + (Sint64)w2 * c2.b) / area); \
    int a = (int)(((Sint64)w0 * c0.a + (Sint64)w1 * c1.a + (Sint64)w2 * c2.a) / area);

#define TRIANGLE_END_LOOP \
    }                     \
    /* x += 1 */          \
    w0 += d2d1_y;         \
    w1 += d0d2_y;         \
    w2 += d1d0_y;         \
    }                     \
    /* y += 1 */          \
    w0_row += d1d2_x;     \
    w1_row += d2d0_x;     \
    w2_row += d0d1_x;     \
    dst_ptr += dst_pitch; \
    }                     \
    }

#ifdef WARPUP
#define WOS_LIMIT (1 << 29)

typedef struct
{
    int area, w, h;
    int weight[3], bias[3], dx[3], dy[3];
} WOS_Triangle;

typedef struct
{
    int v[3];
    int value, step, rest, step_rest;
} WOS_Ramp;

#define WOS_COLORS 16

typedef struct
{
    WOS_Ramp ramp[4];
    int skip[4], skip_rest[4];
    Uint32 fine[4];
    Uint32 part;
    int shift;
} WOS_Colors;

static SDL_bool WOS_SetTriangle(WOS_Triangle *t, const SDL_Rect *rect, Sint64 area,
                                Sint64 w0, Sint64 w1, Sint64 w2, int bias0, int bias1, int bias2,
                                int dx0, int dx1, int dx2, int dy0, int dy1, int dy2)
{
    Sint64 w[3];
    int i;

    if (rect->w <= 0 || rect->h <= 0 || area >= WOS_LIMIT) {
        return SDL_FALSE;
    }
    w[0] = w0;
    w[1] = w1;
    w[2] = w2;
    t->bias[0] = bias0;
    t->bias[1] = bias1;
    t->bias[2] = bias2;
    t->dx[0] = dx0;
    t->dx[1] = dx1;
    t->dx[2] = dx2;
    t->dy[0] = dy0;
    t->dy[1] = dy1;
    t->dy[2] = dy2;
    for (i = 0; i < 3; i++) {
        const Sint64 right = (Sint64)t->dx[i] * rect->w;
        const Sint64 down = (Sint64)t->dy[i] * rect->h;
        if (w[i] + SDL_min(right, 0) + SDL_min(down, 0) <= -WOS_LIMIT ||
            w[i] + SDL_max(right, 0) + SDL_max(down, 0) >= WOS_LIMIT) {
            return SDL_FALSE;
        }
        t->weight[i] = (int)w[i];
    }
    t->area = (int)area;
    t->w = rect->w;
    t->h = rect->h;
    return SDL_TRUE;
}

static int WOS_Span(const WOS_Triangle *t, int *first)
{
    int from = 0, to = t->w;
    int i;

    for (i = 0; i < 3; i++) {
        const int edge = t->weight[i] + t->bias[i];
        const int d = t->dx[i];
        if (edge >= 0) {
            if (d < 0) {
                const int n = edge / -d + 1;
                to = SDL_min(to, n);
            }
        } else if (d > 0) {
            const int n = (d - 1 - edge) / d;
            from = SDL_max(from, n);
        } else {
            return 0;
        }
    }
    *first = from;
    return to - from;
}

static void WOS_NextRow(WOS_Triangle *t)
{
    t->weight[0] += t->dy[0];
    t->weight[1] += t->dy[1];
    t->weight[2] += t->dy[2];
}

static void WOS_Divide(Sint64 n, int area, int *whole, int *rest)
{
    int q, r;

    if (n == (int)n) {
        q = (int)n / area;
        r = (int)n - q * area;
    } else {
        q = (int)(n / area);
        r = (int)(n - (Sint64)q * area);
    }
    if (r < 0) {
        r += area;
        q--;
    }
    *whole = q;
    *rest = r;
}

static void WOS_SetRamp(WOS_Ramp *r, const WOS_Triangle *t, int v0, int v1, int v2)
{
    r->v[0] = v0;
    r->v[1] = v1;
    r->v[2] = v2;
    WOS_Divide((Sint64)v0 * t->dx[0] + (Sint64)v1 * t->dx[1] + (Sint64)v2 * t->dx[2], t->area, &r->step, &r->step_rest);
}

static void WOS_StartRamp(WOS_Ramp *r, const WOS_Triangle *t, int first)
{
    WOS_Divide((Sint64)r->v[0] * (t->weight[0] + first * t->dx[0]) +
                   (Sint64)r->v[1] * (t->weight[1] + first * t->dx[1]) +
                   (Sint64)r->v[2] * (t->weight[2] + first * t->dx[2]),
               t->area, &r->value, &r->rest);
    r->rest -= t->area;
}

#define WOS_RAMP(n, ramp)                        \
    int n = (ramp).value, n##_rest = (ramp).rest; \
    const int n##_step = (ramp).step, n##_step_rest = (ramp).step_rest;

#define WOS_STEP(n)                              \
    {                                            \
        int carry;                               \
        n##_rest += n##_step_rest;               \
        carry = ~(n##_rest >> 31);               \
        n##_rest -= area & carry;                \
        n += n##_step - carry;                   \
    }

static SDL_bool WOS_Is8888(const SDL_PixelFormat *f)
{
    return f->BytesPerPixel == 4 && f->format != SDL_PIXELFORMAT_ARGB2101010 && !f->palette &&
           !f->Rloss && !f->Gloss && !f->Bloss && (!f->Amask || !f->Aloss);
}

static __attribute__((noinline)) void WOS_FillTriangle(WOS_Triangle *t, Uint8 *dst, int pitch, const SDL_PixelFormat *format,
                             SDL_Color c0, SDL_Color c1, SDL_Color c2)
{
    const int area = t->area;
    const int rs = format->Rshift, gs = format->Gshift, bs = format->Bshift, as = format->Ashift;
    const Uint32 amask = format->Amask;
    int y;

    if (COLOR_EQ(c0, c1) && COLOR_EQ(c1, c2)) {
        const Uint32 color = SDL_MapRGBA(format, c0.r, c0.g, c0.b, c0.a);
        for (y = t->h; y > 0; y--) {
            int first, n = WOS_Span(t, &first);
            if (n > 0) {
                Uint32 *d = (Uint32 *)dst + first;
                for (; n > 0; n--) {
                    *d++ = color;
                }
            }
            WOS_NextRow(t);
            dst += pitch;
        }
    } else {
        const SDL_bool same_alpha = (c0.a == c1.a && c1.a == c2.a);
        WOS_Ramp ramp[4];

        WOS_SetRamp(&ramp[0], t, c0.r, c1.r, c2.r);
        WOS_SetRamp(&ramp[1], t, c0.g, c1.g, c2.g);
        WOS_SetRamp(&ramp[2], t, c0.b, c1.b, c2.b);
        if (!same_alpha) {
            WOS_SetRamp(&ramp[3], t, c0.a, c1.a, c2.a);
        }
        for (y = t->h; y > 0; y--) {
            int first, n = WOS_Span(t, &first);
            if (n > 0) {
                Uint32 *d = (Uint32 *)dst + first;
                WOS_StartRamp(&ramp[0], t, first);
                WOS_StartRamp(&ramp[1], t, first);
                WOS_StartRamp(&ramp[2], t, first);
                if (same_alpha) {
                    const Uint32 alpha = ((Uint32)c0.a << as) & amask;
                    WOS_RAMP(r, ramp[0])
                    WOS_RAMP(g, ramp[1])
                    WOS_RAMP(b, ramp[2])
                    for (; n > 0; n--) {
                        *d++ = ((Uint32)r << rs) | ((Uint32)g << gs) | ((Uint32)b << bs) | alpha;
                        WOS_STEP(r)
                        WOS_STEP(g)
                        WOS_STEP(b)
                    }
                } else {
                    WOS_StartRamp(&ramp[3], t, first);
                    {
                        WOS_RAMP(r, ramp[0])
                        WOS_RAMP(g, ramp[1])
                        WOS_RAMP(b, ramp[2])
                        WOS_RAMP(a, ramp[3])
                        for (; n > 0; n--) {
                            *d++ = ((Uint32)r << rs) | ((Uint32)g << gs) | ((Uint32)b << bs) | (((Uint32)a << as) & amask);
                            WOS_STEP(r)
                            WOS_STEP(g)
                            WOS_STEP(b)
                            WOS_STEP(a)
                        }
                    }
                }
            }
            WOS_NextRow(t);
            dst += pitch;
        }
    }
}

static __attribute__((noinline)) void WOS_CopyTriangle(WOS_Triangle *t, const Uint8 *src, int src_pitch, Uint8 *dst, int dst_pitch,
                             const SDL_Point *s0, const SDL_Point *s1, const SDL_Point *s2)
{
    const int area = t->area;
    WOS_Ramp ramp[2];
    int y;

    WOS_SetRamp(&ramp[0], t, s0->x, s1->x, s2->x);
    WOS_SetRamp(&ramp[1], t, s0->y, s1->y, s2->y);
    for (y = t->h; y > 0; y--) {
        int first, n = WOS_Span(t, &first);
        if (n > 0) {
            Uint32 *d = (Uint32 *)dst + first;
            WOS_StartRamp(&ramp[0], t, first);
            WOS_StartRamp(&ramp[1], t, first);
            {
                WOS_RAMP(srcx, ramp[0])
                WOS_RAMP(srcy, ramp[1])
                for (; n > 0; n--) {
                    *d++ = ((const Uint32 *)(src + srcy * src_pitch))[srcx];
                    WOS_STEP(srcx)
                    WOS_STEP(srcy)
                }
            }
        }
        WOS_NextRow(t);
        dst += dst_pitch;
    }
}

static SDL_INLINE Uint32 WOS_Div255(Uint32 x)
{
    return ((x + 0x00010001 + ((x >> 8) & 0x00FF00FF)) >> 8) & 0x00FF00FF;
}

static __attribute__((noinline)) void WOS_BlendTriangle(WOS_Triangle *t, const Uint8 *src, int src_pitch, Uint8 *dst, int dst_pitch,
                              const SDL_Point *s0, const SDL_Point *s1, const SDL_Point *s2)
{
    const int area = t->area;
    WOS_Ramp ramp[2];
    int y;

    WOS_SetRamp(&ramp[0], t, s0->x, s1->x, s2->x);
    WOS_SetRamp(&ramp[1], t, s0->y, s1->y, s2->y);
    for (y = t->h; y > 0; y--) {
        int first, n = WOS_Span(t, &first);
        if (n > 0) {
            Uint32 *d = (Uint32 *)dst + first;
            WOS_StartRamp(&ramp[0], t, first);
            WOS_StartRamp(&ramp[1], t, first);
            {
                WOS_RAMP(srcx, ramp[0])
                WOS_RAMP(srcy, ramp[1])
                for (; n > 0; n--) {
                    const Uint32 pixel = ((const Uint32 *)(src + srcy * src_pitch))[srcx];
                    const Uint32 alpha = pixel >> 24;
                    if (alpha == 255) {
                        *d = pixel;
                    } else if (alpha) {
                        const Uint32 old = *d, rest = 255 - alpha;
                        const Uint32 low = WOS_Div255((pixel & 0x00FF00FF) * alpha) + WOS_Div255((old & 0x00FF00FF) * rest);
                        const Uint32 high = WOS_Div255((((pixel >> 8) & 0xFF) | 0x00FF0000) * alpha) + WOS_Div255(((old >> 8) & 0x00FF00FF) * rest);
                        *d = low | (high << 8);
                    }
                    d++;
                    WOS_STEP(srcx)
                    WOS_STEP(srcy)
                }
            }
        }
        WOS_NextRow(t);
        dst += dst_pitch;
    }
}

#define WOS_STEP_PICTURE                         \
    WOS_STEP(srcx)                               \
    WOS_STEP(srcy)                               \
    if (!is_uniform) {                           \
        WOS_STEP(r)                              \
        WOS_STEP(g)                              \
        WOS_STEP(b)                              \
        if (step_alpha) {                        \
            WOS_STEP(a)                          \
        }                                        \
    }

static __attribute__((noinline)) void WOS_BlitTriangle(WOS_Triangle *t, const Uint8 *src, int src_pitch, const SDL_PixelFormat *src_fmt,
                             Uint8 *dst, int dst_pitch, const SDL_PixelFormat *dst_fmt,
                             const SDL_Point *s0, const SDL_Point *s1, const SDL_Point *s2,
                             SDL_Color c0, SDL_Color c1, SDL_Color c2, int mode)
{
    const int area = t->area;
    const int srs = src_fmt->Rshift, sgs = src_fmt->Gshift, sbs = src_fmt->Bshift, sas = src_fmt->Ashift;
    const int drs = dst_fmt->Rshift, dgs = dst_fmt->Gshift, dbs = dst_fmt->Bshift, das = dst_fmt->Ashift;
    const SDL_bool src_alpha = src_fmt->Amask != 0, dst_alpha = dst_fmt->Amask != 0;
    const SDL_bool is_uniform = COLOR_EQ(c0, c1) && COLOR_EQ(c1, c2);
    const SDL_bool modulate_color = (c0.r & c0.g & c0.b & c1.r & c1.g & c1.b & c2.r & c2.g & c2.b) != 255;
    const SDL_bool modulate_alpha = (c0.a & c1.a & c2.a) != 255;
    const SDL_bool step_alpha = !(c0.a == c1.a && c1.a == c2.a);
    const int clear = dst_alpha && (mode == SDL_COPY_BLEND || mode == SDL_COPY_ADD) ? 0 : -1;
    const int ramps = is_uniform ? 2 : step_alpha ? 6 : 5;
    WOS_Ramp ramp[6];
    int y;

    SDL_zeroa(ramp);
    WOS_SetRamp(&ramp[0], t, s0->x, s1->x, s2->x);
    WOS_SetRamp(&ramp[1], t, s0->y, s1->y, s2->y);
    if (is_uniform) {
        ramp[2].value = c0.r;
        ramp[3].value = c0.g;
        ramp[4].value = c0.b;
    } else {
        WOS_SetRamp(&ramp[2], t, c0.r, c1.r, c2.r);
        WOS_SetRamp(&ramp[3], t, c0.g, c1.g, c2.g);
        WOS_SetRamp(&ramp[4], t, c0.b, c1.b, c2.b);
    }
    if (step_alpha) {
        WOS_SetRamp(&ramp[5], t, c0.a, c1.a, c2.a);
    } else {
        ramp[5].value = c0.a;
    }
    for (y = t->h; y > 0; y--) {
        int first, n = WOS_Span(t, &first);
        if (n > 0) {
            Uint32 *d = (Uint32 *)dst + first;
            int i;
            for (i = 0; i < ramps; i++) {
                WOS_StartRamp(&ramp[i], t, first);
            }
            {
                WOS_RAMP(srcx, ramp[0])
                WOS_RAMP(srcy, ramp[1])
                WOS_RAMP(r, ramp[2])
                WOS_RAMP(g, ramp[3])
                WOS_RAMP(b, ramp[4])
                WOS_RAMP(a, ramp[5])
                if (!mode) {
                    for (; n > 0; n--) {
                        const Uint32 pixel = ((const Uint32 *)(src + srcy * src_pitch))[srcx];
                        Uint32 srcR = (pixel >> srs) & 0xFF;
                        Uint32 srcG = (pixel >> sgs) & 0xFF;
                        Uint32 srcB = (pixel >> sbs) & 0xFF;
                        Uint32 srcA = src_alpha ? (pixel >> sas) & 0xFF : 0xFF;
                        if (modulate_color) {
                            srcR = (srcR * (Uint32)r) / 255;
                            srcG = (srcG * (Uint32)g) / 255;
                            srcB = (srcB * (Uint32)b) / 255;
                        }
                        if (modulate_alpha) {
                            srcA = (srcA * (Uint32)a) / 255;
                        }
                        *d++ = (srcR << drs) | (srcG << dgs) | (srcB << dbs) | (dst_alpha ? srcA << das : 0);
                        WOS_STEP_PICTURE
                    }
                } else {
                    for (; n > 0; n--) {
                        const Uint32 pixel = ((const Uint32 *)(src + srcy * src_pitch))[srcx];
                        Uint32 srcA = src_alpha ? (pixel >> sas) & 0xFF : 0xFF;
                        if (modulate_alpha) {
                            srcA = (srcA * (Uint32)a) / 255;
                        }
                        if ((int)srcA == clear) {
                            d++;
                        } else {
                            Uint32 srcR = (pixel >> srs) & 0xFF;
                            Uint32 srcG = (pixel >> sgs) & 0xFF;
                            Uint32 srcB = (pixel >> sbs) & 0xFF;
                            Uint32 old, dstR, dstG, dstB, dstA;
                            if (modulate_color) {
                                srcR = (srcR * (Uint32)r) / 255;
                                srcG = (srcG * (Uint32)g) / 255;
                                srcB = (srcB * (Uint32)b) / 255;
                            }
                            old = *d;
                            dstR = (old >> drs) & 0xFF;
                            dstG = (old >> dgs) & 0xFF;
                            dstB = (old >> dbs) & 0xFF;
                            dstA = dst_alpha ? (old >> das) & 0xFF : 0xFF;
                            if ((mode & (SDL_COPY_BLEND | SDL_COPY_ADD)) && srcA < 255) {
                                srcR = (srcR * srcA) / 255;
                                srcG = (srcG * srcA) / 255;
                                srcB = (srcB * srcA) / 255;
                            }
                            switch (mode) {
                            case SDL_COPY_BLEND:
                                if (srcA < 255) {
                                    srcR += ((255 - srcA) * dstR) / 255;
                                    srcG += ((255 - srcA) * dstG) / 255;
                                    srcB += ((255 - srcA) * dstB) / 255;
                                    srcA += ((255 - srcA) * dstA) / 255;
                                }
                                break;
                            case SDL_COPY_ADD:
                                srcR = SDL_min(srcR + dstR, 255);
                                srcG = SDL_min(srcG + dstG, 255);
                                srcB = SDL_min(srcB + dstB, 255);
                                srcA = dstA;
                                break;
                            case SDL_COPY_MOD:
                                srcR = (srcR * dstR) / 255;
                                srcG = (srcG * dstG) / 255;
                                srcB = (srcB * dstB) / 255;
                                srcA = dstA;
                                break;
                            default:
                                srcR = SDL_min((srcR * dstR + dstR * (255 - srcA)) / 255, 255);
                                srcG = SDL_min((srcG * dstG + dstG * (255 - srcA)) / 255, 255);
                                srcB = SDL_min((srcB * dstB + dstB * (255 - srcA)) / 255, 255);
                                srcA = dstA;
                                break;
                            }
                            *d++ = (srcR << drs) | (srcG << dgs) | (srcB << dbs) | (dst_alpha ? srcA << das : 0);
                        }
                        WOS_STEP_PICTURE
                    }
                }
            }
        }
        WOS_NextRow(t);
        dst += dst_pitch;
    }
}

static __attribute__((noinline)) void WOS_FillTriangle565(WOS_Triangle *t, Uint8 *dst, int pitch, SDL_Color c0, SDL_Color c1, SDL_Color c2)
{
    const int area = t->area;
    const SDL_bool is_uniform = COLOR_EQ(c0, c1) && COLOR_EQ(c1, c2);
    const Uint16 color = (Uint16)(((c0.r >> 3) << 11) | ((c0.g >> 2) << 5) | (c0.b >> 3));
    WOS_Ramp ramp[3];
    int y;

    if (!is_uniform) {
        WOS_SetRamp(&ramp[0], t, c0.r, c1.r, c2.r);
        WOS_SetRamp(&ramp[1], t, c0.g, c1.g, c2.g);
        WOS_SetRamp(&ramp[2], t, c0.b, c1.b, c2.b);
    }
    for (y = t->h; y > 0; y--) {
        int first, n = WOS_Span(t, &first);
        if (n > 0) {
            Uint16 *d = (Uint16 *)dst + first;
            if (is_uniform) {
                for (; n > 0; n--) {
                    *d++ = color;
                }
            } else {
                WOS_StartRamp(&ramp[0], t, first);
                WOS_StartRamp(&ramp[1], t, first);
                WOS_StartRamp(&ramp[2], t, first);
                {
                    WOS_RAMP(r, ramp[0])
                    WOS_RAMP(g, ramp[1])
                    WOS_RAMP(b, ramp[2])
                    for (; n > 0; n--) {
                        *d++ = (Uint16)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
                        WOS_STEP(r)
                        WOS_STEP(g)
                        WOS_STEP(b)
                    }
                }
            }
        }
        WOS_NextRow(t);
        dst += pitch;
    }
}

#define WOS_KEEP_RAMP(n, ramp) \
    (ramp).value = n;          \
    (ramp).rest = n##_rest;

typedef union
{
    Uint32 word[WOS_STRIP];
    Uint16 half[WOS_STRIP];
} WOS_Strip;

static __attribute__((noinline)) void WOS_GatherStrip(void *line, const Uint8 *src, int src_pitch, SDL_bool src16, WOS_Ramp *ramp, int area, int n)
{
    WOS_RAMP(srcx, ramp[0])
    WOS_RAMP(srcy, ramp[1])

    if (src16) {
        Uint16 *to = (Uint16 *)line;
        for (; n > 0; n--) {
            *to++ = ((const Uint16 *)(src + srcy * src_pitch))[srcx];
            WOS_STEP(srcx)
            WOS_STEP(srcy)
        }
    } else {
        Uint32 *to = (Uint32 *)line;
        for (; n > 0; n--) {
            *to++ = ((const Uint32 *)(src + srcy * src_pitch))[srcx];
            WOS_STEP(srcx)
            WOS_STEP(srcy)
        }
    }
    WOS_KEEP_RAMP(srcx, ramp[0])
    WOS_KEEP_RAMP(srcy, ramp[1])
}

static __attribute__((noinline)) void WOS_ColorStripBig(Uint32 *to, WOS_Ramp *ramp, int area, int n)
{
    WOS_RAMP(r, ramp[0])
    WOS_RAMP(g, ramp[1])
    WOS_RAMP(b, ramp[2])
    WOS_RAMP(a, ramp[3])

    for (; n > 0; n--) {
        *to++ = ((Uint32)a << 24) | ((Uint32)r << 16) | ((Uint32)g << 8) | (Uint32)b;
        WOS_STEP(r)
        WOS_STEP(g)
        WOS_STEP(b)
        WOS_STEP(a)
    }
    WOS_KEEP_RAMP(r, ramp[0])
    WOS_KEEP_RAMP(g, ramp[1])
    WOS_KEEP_RAMP(b, ramp[2])
    WOS_KEEP_RAMP(a, ramp[3])
}

static __attribute__((noinline)) void WOS_ColorStrip(Uint32 *to, WOS_Colors *c, int area, int n)
{
    Uint32 r, g, b, a, v[4];
    int i;

    if (c->shift < 0) {
        WOS_ColorStripBig(to, c->ramp, area, n);
        return;
    }
    for (i = 0; i < 4; i++) {
        WOS_Ramp *p = &c->ramp[i];
        const Uint32 rest = (Uint32)(p->rest + area) << c->shift;
        int carry;

        v[i] = ((Uint32)p->value << 24) + (Uint32)(((Uint64)rest * c->part) >> 32) + 2;
        p->rest += c->skip_rest[i];
        carry = ~(p->rest >> 31);
        p->rest -= area & carry;
        p->value += c->skip[i] - carry;
    }
    r = v[0];
    g = v[1];
    b = v[2];
    a = v[3];
    {
        const Uint32 step_r = c->fine[0], step_g = c->fine[1], step_b = c->fine[2], step_a = c->fine[3];
        for (; n > 0; n--) {
            *to++ = (a & 0xFF000000) | ((r >> 24) << 16) | ((g >> 24) << 8) | (b >> 24);
            r += step_r;
            g += step_g;
            b += step_b;
            a += step_a;
        }
    }
}

static __attribute__((noinline)) void WOS_ShadeStrip(Uint32 *line, const Uint32 *shade, const void *from, const SDL_PixelFormat *f, int n)
{
    const int rs = f->Rshift, gs = f->Gshift, bs = f->Bshift, as = f->Ashift;
    const Uint32 set = f->Amask ? 0 : 0xFF;

    if (f->BytesPerPixel == 2) {
        const Uint16 *s = (const Uint16 *)from;
        for (; n > 0; n--) {
            const Uint32 p = *s++, c = *shade++;
            const Uint32 pair = WOS_FivePair(p);
            const Uint32 rb = WOS_DivPair(WOS_Times(c & 0x00FF0000, pair >> 16) + (pair & 0xFF) * (c & 0xFF));
            const Uint32 g = WOS_Six(p) * ((c >> 8) & 0xFF);
            *line++ = rb | (WOS_DIV255(g) << 8) | (c & 0xFF000000);
        }
    } else {
        const Uint32 *s = (const Uint32 *)from;
        for (; n > 0; n--) {
            const Uint32 p = *s++, c = *shade++;
            const Uint32 rb = WOS_DivPair(WOS_Times(c & 0x00FF0000, (p >> rs) & 0xFF) + ((p >> bs) & 0xFF) * (c & 0xFF));
            const Uint32 ag = WOS_DivPair(((((p >> as) & 0xFF) | set) * (c >> 24) << 16) + ((p >> gs) & 0xFF) * ((c >> 8) & 0xFF));
            *line++ = rb | (ag << 8);
        }
    }
}

SDL_FORCE_INLINE Uint32 WOS_Pack(Uint32 rb, Uint32 g)
{
    return ((rb >> 8) & 0xF800) | ((g << 3) & 0x07E0) | ((rb >> 3) & 0x001F);
}

static __attribute__((noinline)) void WOS_ShadeStrip16(Uint16 *to, const Uint32 *shade, const void *from, const SDL_PixelFormat *f, int n)
{
    const int rs = f->Rshift, gs = f->Gshift, bs = f->Bshift;

    if (f->BytesPerPixel == 2) {
        const Uint16 *s = (const Uint16 *)from;
        for (; n > 0; n--) {
            const Uint32 p = *s++, c = *shade++;
            const Uint32 pair = WOS_FivePair(p);
            const Uint32 rb = WOS_DivPair(WOS_Times(c & 0x00FF0000, pair >> 16) + (pair & 0xFF) * (c & 0xFF));
            const Uint32 g = WOS_Six(p) * ((c >> 8) & 0xFF);
            *to++ = (Uint16)WOS_Pack(rb, WOS_DIV255(g));
        }
    } else {
        const Uint32 *s = (const Uint32 *)from;
        for (; n > 0; n--) {
            const Uint32 p = *s++, c = *shade++;
            const Uint32 rb = WOS_DivPair(WOS_Times(c & 0x00FF0000, (p >> rs) & 0xFF) + ((p >> bs) & 0xFF) * (c & 0xFF));
            const Uint32 g = ((p >> gs) & 0xFF) * ((c >> 8) & 0xFF);
            *to++ = (Uint16)WOS_Pack(rb, WOS_DIV255(g));
        }
    }
}

static __attribute__((noinline)) void WOS_MixTriangle(WOS_Triangle *t, const WOS_Mix *mix, const Uint8 *src, int src_pitch, Uint8 *dst, int dst_pitch,
                            const SDL_Point *s0, const SDL_Point *s1, const SDL_Point *s2)
{
    WOS_Strip line;
    WOS_Ramp ramp[2];
    int y;

    WOS_SetRamp(&ramp[0], t, s0->x, s1->x, s2->x);
    WOS_SetRamp(&ramp[1], t, s0->y, s1->y, s2->y);
    for (y = t->h; y > 0; y--) {
        int first, n = WOS_Span(t, &first);
        if (n > 0) {
            Uint8 *d = dst + first * mix->put;
            WOS_StartRamp(&ramp[0], t, first);
            WOS_StartRamp(&ramp[1], t, first);
            if (!mix->row) {
                WOS_GatherStrip(d, src, src_pitch, SDL_TRUE, ramp, t->area, n);
            } else {
                while (n > 0) {
                    const int count = SDL_min(n, WOS_STRIP);
                    WOS_GatherStrip(&line, src, src_pitch, mix->src16, ramp, t->area, count);
                    WOS_MixRow(mix, d, &line, count);
                    d += count * mix->put;
                    n -= count;
                }
            }
        }
        WOS_NextRow(t);
        dst += dst_pitch;
    }
}

static void WOS_SetColors(WOS_Colors *c, const WOS_Triangle *t, SDL_Color c0, SDL_Color c1, SDL_Color c2)
{
    const int area = t->area;
    int i;

    WOS_SetRamp(&c->ramp[0], t, c0.r, c1.r, c2.r);
    WOS_SetRamp(&c->ramp[1], t, c0.g, c1.g, c2.g);
    WOS_SetRamp(&c->ramp[2], t, c0.b, c1.b, c2.b);
    WOS_SetRamp(&c->ramp[3], t, c0.a, c1.a, c2.a);
    c->shift = -1;
    if (area < (1 << 24) / (WOS_COLORS + 1)) {
        int bits = 0;
        while ((area << bits) < (1 << 19)) {
            bits++;
        }
        c->part = (Uint32)((((Uint64)1 << 51) - 1) / (Uint32)(area << bits));
        c->shift = bits + 5;
        for (i = 0; i < 4; i++) {
            const WOS_Ramp *p = &c->ramp[i];
            WOS_Divide((Sint64)p->step_rest * WOS_COLORS, area, &c->skip[i], &c->skip_rest[i]);
            c->skip[i] += p->step * WOS_COLORS;
            c->fine[i] = ((Uint32)p->step << 24) + (Uint32)((((Uint64)(Uint32)p->step_rest << 24) + (Uint32)area - 1) / (Uint32)area);
        }
    }
}

static void WOS_StartColors(WOS_Colors *c, const WOS_Triangle *t, int first)
{
    int i;

    for (i = 0; i < 4; i++) {
        WOS_StartRamp(&c->ramp[i], t, first);
    }
}

static __attribute__((noinline)) void WOS_ShadeTriangle(WOS_Triangle *t, const WOS_Mix *mix, const Uint8 *src, int src_pitch, const SDL_PixelFormat *src_fmt, Uint8 *dst, int dst_pitch,
                              const SDL_Point *s0, const SDL_Point *s1, const SDL_Point *s2,
                              SDL_Color c0, SDL_Color c1, SDL_Color c2)
{
    Uint32 shade[WOS_COLORS];
    Uint32 line[WOS_COLORS];
    WOS_Colors colors;
    WOS_Ramp ramp[2];
    int y;

    WOS_SetRamp(&ramp[0], t, s0->x, s1->x, s2->x);
    WOS_SetRamp(&ramp[1], t, s0->y, s1->y, s2->y);
    WOS_SetColors(&colors, t, c0, c1, c2);
    for (y = t->h; y > 0; y--) {
        int first, n = WOS_Span(t, &first);
        if (n > 0) {
            Uint8 *d = dst + first * mix->put;
            WOS_StartRamp(&ramp[0], t, first);
            WOS_StartRamp(&ramp[1], t, first);
            WOS_StartColors(&colors, t, first);
            while (n > 0) {
                const int count = SDL_min(n, WOS_COLORS);
                WOS_GatherStrip(line, src, src_pitch, src_fmt->BytesPerPixel == 2, ramp, t->area, count);
                WOS_ColorStrip(shade, &colors, t->area, count);
                if (mix->put == 2 && !mix->mode) {
                    WOS_ShadeStrip16((Uint16 *)d, shade, line, src_fmt, count);
                } else {
                    WOS_ShadeStrip(shade, shade, line, src_fmt, count);
                    mix->row(mix, d, shade, count);
                }
                d += count * mix->put;
                n -= count;
            }
        }
        WOS_NextRow(t);
        dst += dst_pitch;
    }
}

static __attribute__((noinline)) void WOS_DrawTriangle(WOS_Triangle *t, const SDL_Surface *src, const SDL_Surface *dst, Uint8 *to, int mode,
                                                       const SDL_Point *s0, const SDL_Point *s1, const SDL_Point *s2,
                                                       SDL_Color c0, SDL_Color c1, SDL_Color c2, SDL_bool is_uniform, int pixels)
{
    WOS_Mix mix;

    if (is_uniform) {
        WOS_SetMix(&mix, src->format, dst->format, mode, c0.r, c0.g, c0.b, c0.a, pixels);
        WOS_MixTriangle(t, &mix, (const Uint8 *)src->pixels, src->pitch, to, dst->pitch, s0, s1, s2);
    } else {
        WOS_SetMixARGB(&mix, dst->format, mode);
        WOS_ShadeTriangle(t, &mix, (const Uint8 *)src->pixels, src->pitch, src->format, to, dst->pitch, s0, s1, s2, c0, c1, c2);
    }
}

static __attribute__((noinline)) void WOS_BlendSpans(WOS_Triangle *t, const WOS_Mix *mix, Uint8 *dst, int pitch,
                                                     SDL_Color c0, SDL_Color c1, SDL_Color c2)
{
    const SDL_bool is_uniform = COLOR_EQ(c0, c1) && COLOR_EQ(c1, c2);
    Uint32 line[WOS_COLORS];
    WOS_Colors colors;
    int i, y;

    if (!is_uniform) {
        WOS_SetColors(&colors, t, c0, c1, c2);
    }
    for (i = 0; i < WOS_COLORS; i++) {
        line[i] = ((Uint32)c0.a << 24) | ((Uint32)c0.r << 16) | ((Uint32)c0.g << 8) | c0.b;
    }
    for (y = t->h; y > 0; y--) {
        int first, n = WOS_Span(t, &first);
        if (n > 0) {
            Uint8 *d = dst + first * mix->put;
            if (!is_uniform) {
                WOS_StartColors(&colors, t, first);
            }
            while (n > 0) {
                const int count = SDL_min(n, WOS_COLORS);
                if (!is_uniform) {
                    WOS_ColorStrip(line, &colors, t->area, count);
                }
                mix->row(mix, d, line, count);
                d += count * mix->put;
                n -= count;
            }
        }
        WOS_NextRow(t);
        dst += pitch;
    }
}

static __attribute__((noinline)) void WOS_BlendSurface(WOS_Triangle *t, SDL_Surface *dst, const SDL_Rect *rect, int mode,
                                                       SDL_Color c0, SDL_Color c1, SDL_Color c2)
{
    WOS_Mix mix;

    WOS_SetMixARGB(&mix, dst->format, mode);
    if (mode == SDL_COPY_BLEND) {
        mix.row = mix.put == 2 ? WOS_RowAlpha16 : WOS_RowAlpha32;
    }
    WOS_BlendSpans(t, &mix, (Uint8 *)dst->pixels + rect->y * dst->pitch + rect->x * mix.put, dst->pitch, c0, c1, c2);
}

static __attribute__((noinline)) SDL_bool WOS_BlendTriangleColor(SDL_Surface *dst, const SDL_Rect *rect, const SDL_Point *d0, const SDL_Point *d1, const SDL_Point *d2,
                                       Sint64 area, SDL_BlendMode blend, SDL_Color c0, SDL_Color c1, SDL_Color c2)
{
    const SDL_PixelFormat *f = dst->format;
    const int clockwise = area > 0, sign = clockwise ? 1 << FP_BITS : -(1 << FP_BITS), turn = clockwise ? 1 : -1;
    const int mode = blend == SDL_BLENDMODE_BLEND ? SDL_COPY_BLEND : blend == SDL_BLENDMODE_ADD ? SDL_COPY_ADD :
                     blend == SDL_BLENDMODE_MOD ? SDL_COPY_MOD : blend == SDL_BLENDMODE_MUL ? SDL_COPY_MUL : 0;
    WOS_Triangle t;
    SDL_Point p;

    if (!mode || (f->format != SDL_PIXELFORMAT_RGB565 && f->format != SDL_PIXELFORMAT_ARGB8888 && f->format != SDL_PIXELFORMAT_RGB888)) {
        return SDL_FALSE;
    }
    p.x = rect->x;
    p.y = rect->y;
    trianglepoint_2_fixedpoint(&p);
    p.x += (1 << FP_BITS) / 2;
    p.y += (1 << FP_BITS) / 2;
    if (!WOS_SetTriangle(&t, rect, clockwise ? area : -area,
                         cross_product(d1, d2, p.x, p.y) * turn, cross_product(d2, d0, p.x, p.y) * turn, cross_product(d0, d1, p.x, p.y) * turn,
                         is_top_left(d1, d2, clockwise) ? 0 : -1, is_top_left(d2, d0, clockwise) ? 0 : -1, is_top_left(d0, d1, clockwise) ? 0 : -1,
                         (d1->y - d2->y) * sign, (d2->y - d0->y) * sign, (d0->y - d1->y) * sign,
                         (d2->x - d1->x) * sign, (d0->x - d2->x) * sign, (d1->x - d0->x) * sign)) {
        return SDL_FALSE;
    }
    WOS_BlendSurface(&t, dst, rect, mode, c0, c1, c2);
    return SDL_TRUE;
}
#endif

int SDL_SW_FillTriangle(SDL_Surface *dst, SDL_Point *d0, SDL_Point *d1, SDL_Point *d2, SDL_BlendMode blend, SDL_Color c0, SDL_Color c1, SDL_Color c2)
{
    int ret = 0;
    int dst_locked = 0;

    SDL_Rect dstrect;

    int dstbpp;
    Uint8 *dst_ptr;
    int dst_pitch;

    Sint64 area;
    int is_clockwise;

    int d2d1_y, d1d2_x, d0d2_y, d2d0_x, d1d0_y, d0d1_x;
    Sint64 w0_row, w1_row, w2_row;
    int bias_w0, bias_w1, bias_w2;

    int is_uniform;

    SDL_Surface *tmp = NULL;

    if (!dst) {
        return -1;
    }

    area = cross_product(d0, d1, d2->x, d2->y);

    is_uniform = COLOR_EQ(c0, c1) && COLOR_EQ(c1, c2);

    /* Flat triangle */
    if (area == 0) {
        return 0;
    }

    /* Lock the destination, if needed */
    if (SDL_MUSTLOCK(dst)) {
        if (SDL_LockSurface(dst) < 0) {
            ret = -1;
            goto end;
        } else {
            dst_locked = 1;
        }
    }

    bounding_rect_fixedpoint(d0, d1, d2, &dstrect);

    {
        /* Clip triangle rect with surface rect */
        SDL_Rect rect;
        rect.x = 0;
        rect.y = 0;
        rect.w = dst->w;
        rect.h = dst->h;
        SDL_IntersectRect(&dstrect, &rect, &dstrect);
    }

    {
        /* Clip triangle with surface clip rect */
        SDL_Rect rect;
        SDL_GetClipRect(dst, &rect);
        SDL_IntersectRect(&dstrect, &rect, &dstrect);
    }

#ifdef WARPUP
    if (blend != SDL_BLENDMODE_NONE && WOS_BlendTriangleColor(dst, &dstrect, d0, d1, d2, area, blend, c0, c1, c2)) {
        goto end;
    }
#endif

    if (blend != SDL_BLENDMODE_NONE) {
        int format = dst->format->format;

        /* need an alpha format */
        if (!dst->format->Amask) {
            format = SDL_PIXELFORMAT_ARGB8888;
        }

        /* Use an intermediate surface */
        tmp = SDL_CreateRGBSurfaceWithFormat(0, dstrect.w, dstrect.h, 0, format);
        if (!tmp) {
            ret = -1;
            goto end;
        }

        if (blend == SDL_BLENDMODE_MOD) {
            Uint32 c = SDL_MapRGBA(tmp->format, 255, 255, 255, 255);
            SDL_FillRect(tmp, NULL, c);
        }

        SDL_SetSurfaceBlendMode(tmp, blend);

        dstbpp = tmp->format->BytesPerPixel;
        dst_ptr = tmp->pixels;
        dst_pitch = tmp->pitch;

    } else {
        /* Write directly to destination surface */
        dstbpp = dst->format->BytesPerPixel;
        dst_ptr = (Uint8 *)dst->pixels + dstrect.x * dstbpp + dstrect.y * dst->pitch;
        dst_pitch = dst->pitch;
    }

    is_clockwise = area > 0;
    if (area < 0) {
        area = -area;
    }

    {
        int val;
        PRECOMP(d2d1_y, d1->y - d2->y)
        PRECOMP(d0d2_y, d2->y - d0->y)
        PRECOMP(d1d0_y, d0->y - d1->y)
        PRECOMP(d1d2_x, d2->x - d1->x)
        PRECOMP(d2d0_x, d0->x - d2->x)
        PRECOMP(d0d1_x, d1->x - d0->x)
    }

    /* Starting point for rendering, at the middle of a pixel */
    {
        SDL_Point p;
        p.x = dstrect.x;
        p.y = dstrect.y;
        trianglepoint_2_fixedpoint(&p);
        p.x += (1 << FP_BITS) / 2;
        p.y += (1 << FP_BITS) / 2;
        w0_row = cross_product(d1, d2, p.x, p.y);
        w1_row = cross_product(d2, d0, p.x, p.y);
        w2_row = cross_product(d0, d1, p.x, p.y);
    }

    /* Handle anti-clockwise triangles */
    if (!is_clockwise) {
        d2d1_y *= -1;
        d0d2_y *= -1;
        d1d0_y *= -1;
        d1d2_x *= -1;
        d2d0_x *= -1;
        d0d1_x *= -1;
        w0_row *= -1;
        w1_row *= -1;
        w2_row *= -1;
    }

    /* Add a bias to respect top-left rasterization rule */
    bias_w0 = (is_top_left(d1, d2, is_clockwise) ? 0 : -1);
    bias_w1 = (is_top_left(d2, d0, is_clockwise) ? 0 : -1);
    bias_w2 = (is_top_left(d0, d1, is_clockwise) ? 0 : -1);

#ifdef WARPUP
    {
        const SDL_PixelFormat *format = tmp ? tmp->format : dst->format;
        WOS_Triangle t;
        if (format->format == SDL_PIXELFORMAT_RGB565 &&
            WOS_SetTriangle(&t, &dstrect, area, w0_row, w1_row, w2_row, bias_w0, bias_w1, bias_w2,
                            d2d1_y, d0d2_y, d1d0_y, d1d2_x, d2d0_x, d0d1_x)) {
            WOS_FillTriangle565(&t, dst_ptr, dst_pitch, c0, c1, c2);
            goto drawn;
        }
        if (WOS_Is8888(format) &&
            WOS_SetTriangle(&t, &dstrect, area, w0_row, w1_row, w2_row, bias_w0, bias_w1, bias_w2,
                            d2d1_y, d0d2_y, d1d0_y, d1d2_x, d2d0_x, d0d1_x)) {
            WOS_FillTriangle(&t, dst_ptr, dst_pitch, format, c0, c1, c2);
            goto drawn;
        }
    }
#endif

    if (is_uniform) {
        Uint32 color;
        if (tmp) {
            color = SDL_MapRGBA(tmp->format, c0.r, c0.g, c0.b, c0.a);
        } else {
            color = SDL_MapRGBA(dst->format, c0.r, c0.g, c0.b, c0.a);
        }

        if (dstbpp == 4) {
            TRIANGLE_BEGIN_LOOP
            {
                *(Uint32 *)dptr = color;
            }
            TRIANGLE_END_LOOP
        } else if (dstbpp == 3) {
            TRIANGLE_BEGIN_LOOP
            {
                Uint8 *s = (Uint8 *)&color;
                dptr[0] = s[0];
                dptr[1] = s[1];
                dptr[2] = s[2];
            }
            TRIANGLE_END_LOOP
        } else if (dstbpp == 2) {
            TRIANGLE_BEGIN_LOOP
            {
                *(Uint16 *)dptr = color;
            }
            TRIANGLE_END_LOOP
        } else if (dstbpp == 1) {
            TRIANGLE_BEGIN_LOOP
            {
                *dptr = color;
            }
            TRIANGLE_END_LOOP
        }
    } else {
        SDL_PixelFormat *format = dst->format;
        if (tmp) {
            format = tmp->format;
        }
        if (dstbpp == 4) {
            TRIANGLE_BEGIN_LOOP
            {
                TRIANGLE_GET_MAPPED_COLOR
                *(Uint32 *)dptr = color;
            }
            TRIANGLE_END_LOOP
        } else if (dstbpp == 3) {
            TRIANGLE_BEGIN_LOOP
            {
                TRIANGLE_GET_MAPPED_COLOR
                Uint8 *s = (Uint8 *)&color;
                dptr[0] = s[0];
                dptr[1] = s[1];
                dptr[2] = s[2];
            }
            TRIANGLE_END_LOOP
        } else if (dstbpp == 2) {
            TRIANGLE_BEGIN_LOOP
            {
                TRIANGLE_GET_MAPPED_COLOR
                *(Uint16 *)dptr = color;
            }
            TRIANGLE_END_LOOP
        } else if (dstbpp == 1) {
            TRIANGLE_BEGIN_LOOP
            {
                TRIANGLE_GET_MAPPED_COLOR
                *dptr = color;
            }
            TRIANGLE_END_LOOP
        }
    }

#ifdef WARPUP
drawn:
#endif
    if (tmp) {
        SDL_BlitSurface(tmp, NULL, dst, &dstrect);
        SDL_FreeSurface(tmp);
    }

end:
    if (dst_locked) {
        SDL_UnlockSurface(dst);
    }

    return ret;
}

int SDL_SW_BlitTriangle(
    SDL_Surface *src,
    SDL_Point *s0, SDL_Point *s1, SDL_Point *s2,
    SDL_Surface *dst,
    SDL_Point *d0, SDL_Point *d1, SDL_Point *d2,
    SDL_Color c0, SDL_Color c1, SDL_Color c2)
{
    int ret = 0;
    int src_locked = 0;
    int dst_locked = 0;

    SDL_BlendMode blend;

    SDL_Rect dstrect;

    SDL_Point s2_x_area;

    int dstbpp;
    Uint8 *dst_ptr;
    int dst_pitch;

    int *src_ptr;
    int src_pitch;

    Sint64 area, tmp64;
    int is_clockwise;

    int d2d1_y, d1d2_x, d0d2_y, d2d0_x, d1d0_y, d0d1_x;
    int s2s0_x, s2s1_x, s2s0_y, s2s1_y;

    Sint64 w0_row, w1_row, w2_row;
    int bias_w0, bias_w1, bias_w2;

    int is_uniform;

    int has_modulation;

    if (!src) {
        return SDL_InvalidParamError("src");
    }
    if (!src) {
        return SDL_InvalidParamError("dst");
    }

    area = cross_product(d0, d1, d2->x, d2->y);

    /* Flat triangle */
    if (area == 0) {
        return 0;
    }

    /* Lock the destination, if needed */
    if (SDL_MUSTLOCK(dst)) {
        if (SDL_LockSurface(dst) < 0) {
            ret = -1;
            goto end;
        } else {
            dst_locked = 1;
        }
    }

    /* Lock the source, if needed */
    if (SDL_MUSTLOCK(src)) {
        if (SDL_LockSurface(src) < 0) {
            ret = -1;
            goto end;
        } else {
            src_locked = 1;
        }
    }

    is_uniform = COLOR_EQ(c0, c1) && COLOR_EQ(c1, c2);

    bounding_rect_fixedpoint(d0, d1, d2, &dstrect);

    SDL_GetSurfaceBlendMode(src, &blend);

    /* TRIANGLE_GET_TEXTCOORD interpolates up to the max values included, so reduce by 1 */
    {
        SDL_Rect srcrect;
        int maxx, maxy;
        bounding_rect(s0, s1, s2, &srcrect);
        maxx = srcrect.x + srcrect.w;
        maxy = srcrect.y + srcrect.h;
        if (srcrect.w > 0) {
            if (s0->x == maxx) {
                s0->x--;
            }
            if (s1->x == maxx) {
                s1->x--;
            }
            if (s2->x == maxx) {
                s2->x--;
            }
        }
        if (srcrect.h > 0) {
            if (s0->y == maxy) {
                s0->y--;
            }
            if (s1->y == maxy) {
                s1->y--;
            }
            if (s2->y == maxy) {
                s2->y--;
            }
        }
    }

    if (is_uniform) {
        // SDL_GetSurfaceColorMod(src, &r, &g, &b);
        has_modulation = c0.r != 255 || c0.g != 255 || c0.b != 255 || c0.a != 255;
    } else {
        has_modulation = SDL_TRUE;
    }

    {
        /* Clip triangle rect with surface rect */
        SDL_Rect rect;
        rect.x = 0;
        rect.y = 0;
        rect.w = dst->w;
        rect.h = dst->h;

        SDL_IntersectRect(&dstrect, &rect, &dstrect);
    }

    {
        /* Clip triangle with surface clip rect */
        SDL_Rect rect;
        SDL_GetClipRect(dst, &rect);
        SDL_IntersectRect(&dstrect, &rect, &dstrect);
    }

    /* Set destination pointer */
    dstbpp = dst->format->BytesPerPixel;
    dst_ptr = (Uint8 *)dst->pixels + dstrect.x * dstbpp + dstrect.y * dst->pitch;
    dst_pitch = dst->pitch;

    /* Set source pointer */
    src_ptr = src->pixels;
    src_pitch = src->pitch;

    is_clockwise = area > 0;
    if (area < 0) {
        area = -area;
    }

    {
        int val;
        PRECOMP(d2d1_y, d1->y - d2->y)
        PRECOMP(d0d2_y, d2->y - d0->y)
        PRECOMP(d1d0_y, d0->y - d1->y)
        PRECOMP(d1d2_x, d2->x - d1->x)
        PRECOMP(d2d0_x, d0->x - d2->x)
        PRECOMP(d0d1_x, d1->x - d0->x)
    }

    s2s0_x = s0->x - s2->x;
    s2s1_x = s1->x - s2->x;
    s2s0_y = s0->y - s2->y;
    s2s1_y = s1->y - s2->y;

    /* Starting point for rendering, at the middle of a pixel */
    {
        SDL_Point p;
        p.x = dstrect.x;
        p.y = dstrect.y;
        trianglepoint_2_fixedpoint(&p);
        p.x += (1 << FP_BITS) / 2;
        p.y += (1 << FP_BITS) / 2;
        w0_row = cross_product(d1, d2, p.x, p.y);
        w1_row = cross_product(d2, d0, p.x, p.y);
        w2_row = cross_product(d0, d1, p.x, p.y);
    }

    /* Handle anti-clockwise triangles */
    if (!is_clockwise) {
        d2d1_y *= -1;
        d0d2_y *= -1;
        d1d0_y *= -1;
        d1d2_x *= -1;
        d2d0_x *= -1;
        d0d1_x *= -1;
        w0_row *= -1;
        w1_row *= -1;
        w2_row *= -1;
    }

    /* Add a bias to respect top-left rasterization rule */
    bias_w0 = (is_top_left(d1, d2, is_clockwise) ? 0 : -1);
    bias_w1 = (is_top_left(d2, d0, is_clockwise) ? 0 : -1);
    bias_w2 = (is_top_left(d0, d1, is_clockwise) ? 0 : -1);

    /* precompute constant 's2->x * area' used in TRIANGLE_GET_TEXTCOORD */
    tmp64 = s2->x * area;
    if (tmp64 >= INT_MIN && tmp64 <= INT_MAX) {
        s2_x_area.x = (int)tmp64;
    } else {
        ret = SDL_SetError("triangle area overflow");
        goto end;
    }
    tmp64 = s2->y * area;
    if (tmp64 >= INT_MIN && tmp64 <= INT_MAX) {
        s2_x_area.y = (int)tmp64;
    } else {
        ret = SDL_SetError("triangle area overflow");
        goto end;
    }

#ifdef WARPUP
    {
        const int flags = src->map->info.flags;
        const int mode = flags & (SDL_COPY_BLEND | SDL_COPY_ADD | SDL_COPY_MOD | SDL_COPY_MUL);
        const SDL_bool copy = blend == SDL_BLENDMODE_NONE && src->format->format == dst->format->format && !has_modulation && is_uniform;
        const SDL_bool direct = dst->format->BytesPerPixel == 4 &&
                                (copy || (mode == SDL_COPY_BLEND && !has_modulation && src->format->format == dst->format->format && dst->format->Amask == 0xFF000000));
        WOS_Triangle t;
        if (!direct && WOS_CanDraw(src->format, dst->format, flags) &&
            WOS_SetTriangle(&t, &dstrect, area, w0_row, w1_row, w2_row, bias_w0, bias_w1, bias_w2,
                            d2d1_y, d0d2_y, d1d0_y, d1d2_x, d2d0_x, d0d1_x)) {
            WOS_DrawTriangle(&t, src, dst, dst_ptr, mode, s0, s1, s2, c0, c1, c2, is_uniform, dstrect.w * dstrect.h / 2);
            goto end;
        }
        if (WOS_Is8888(src->format) && WOS_Is8888(dst->format) && (copy || !(flags & SDL_COPY_COLORKEY)) &&
            WOS_SetTriangle(&t, &dstrect, area, w0_row, w1_row, w2_row, bias_w0, bias_w1, bias_w2,
                            d2d1_y, d0d2_y, d1d0_y, d1d2_x, d2d0_x, d0d1_x)) {
            if (copy) {
                WOS_CopyTriangle(&t, (const Uint8 *)src_ptr, src_pitch, dst_ptr, dst_pitch, s0, s1, s2);
            } else if (mode == SDL_COPY_BLEND && !has_modulation && src->format->format == dst->format->format && dst->format->Amask == 0xFF000000) {
                WOS_BlendTriangle(&t, (const Uint8 *)src_ptr, src_pitch, dst_ptr, dst_pitch, s0, s1, s2);
            } else {
                WOS_BlitTriangle(&t, (const Uint8 *)src_ptr, src_pitch, src->format, dst_ptr, dst_pitch, dst->format,
                                 s0, s1, s2, c0, c1, c2, mode);
            }
            goto end;
        }
    }
#endif

    if (blend != SDL_BLENDMODE_NONE || src->format->format != dst->format->format || has_modulation || !is_uniform) {
        /* Use SDL_BlitTriangle_Slow */

        SDL_BlitInfo *info = &src->map->info;
        SDL_BlitInfo tmp_info;

        SDL_zero(tmp_info);

        tmp_info.src_fmt = src->format;
        tmp_info.dst_fmt = dst->format;
        tmp_info.flags = info->flags;
        /*
        tmp_info.r = info->r;
        tmp_info.g = info->g;
        tmp_info.b = info->b;
        tmp_info.a = info->a;
        */
        tmp_info.r = c0.r;
        tmp_info.g = c0.g;
        tmp_info.b = c0.b;
        tmp_info.a = c0.a;

        tmp_info.flags &= ~(SDL_COPY_MODULATE_COLOR | SDL_COPY_MODULATE_ALPHA);

        if (c0.r != 255 || c1.r != 255 || c2.r != 255 ||
            c0.g != 255 || c1.g != 255 || c2.g != 255 ||
            c0.b != 255 || c1.b != 255 || c2.b != 255) {
            tmp_info.flags |= SDL_COPY_MODULATE_COLOR;
        }

        if (c0.a != 255 || c1.a != 255 || c2.a != 255) {
            tmp_info.flags |= SDL_COPY_MODULATE_ALPHA;
        }

        tmp_info.colorkey = info->colorkey;

        /* src */
        tmp_info.src = (Uint8 *)src_ptr;
        tmp_info.src_pitch = src_pitch;

        /* dst */
        tmp_info.dst = dst_ptr;
        tmp_info.dst_pitch = dst_pitch;

#define CHECK_INT_RANGE(X) \
    if ((X) < INT_MIN || (X) > INT_MAX) { \
        ret = SDL_SetError("integer overflow (%s = %" SDL_PRIs64 ")", #X, X); \
        goto end; \
    }
        CHECK_INT_RANGE(area);
        CHECK_INT_RANGE(w0_row);
        CHECK_INT_RANGE(w1_row);
        CHECK_INT_RANGE(w2_row);
        SDL_BlitTriangle_Slow(&tmp_info, s2_x_area, dstrect, (int)area, bias_w0, bias_w1, bias_w2,
                              d2d1_y, d1d2_x, d0d2_y, d2d0_x, d1d0_y, d0d1_x,
                              s2s0_x, s2s1_x, s2s0_y, s2s1_y, (int)w0_row, (int)w1_row, (int)w2_row,
                              c0, c1, c2, is_uniform);

        goto end;
    }

    if (dstbpp == 4) {
        TRIANGLE_BEGIN_LOOP
        {
            TRIANGLE_GET_TEXTCOORD
            Uint32 *sptr = (Uint32 *)((Uint8 *)src_ptr + srcy * src_pitch);
            *(Uint32 *)dptr = sptr[srcx];
        }
        TRIANGLE_END_LOOP
    } else if (dstbpp == 3) {
        TRIANGLE_BEGIN_LOOP
        {
            TRIANGLE_GET_TEXTCOORD
            Uint8 *sptr = (Uint8 *)src_ptr + srcy * src_pitch;
            dptr[0] = sptr[3 * srcx];
            dptr[1] = sptr[3 * srcx + 1];
            dptr[2] = sptr[3 * srcx + 2];
        }
        TRIANGLE_END_LOOP
    } else if (dstbpp == 2) {
        TRIANGLE_BEGIN_LOOP
        {
            TRIANGLE_GET_TEXTCOORD
            Uint16 *sptr = (Uint16 *)((Uint8 *)src_ptr + srcy * src_pitch);
            *(Uint16 *)dptr = sptr[srcx];
        }
        TRIANGLE_END_LOOP
    } else if (dstbpp == 1) {
        TRIANGLE_BEGIN_LOOP
        {
            TRIANGLE_GET_TEXTCOORD
            Uint8 *sptr = (Uint8 *)src_ptr + srcy * src_pitch;
            *dptr = sptr[srcx];
        }
        TRIANGLE_END_LOOP
    }

end:
    if (dst_locked) {
        SDL_UnlockSurface(dst);
    }
    if (src_locked) {
        SDL_UnlockSurface(src);
    }

    return ret;
}

#define FORMAT_ALPHA                0
#define FORMAT_NO_ALPHA             -1
#define FORMAT_2101010              1
#define FORMAT_HAS_ALPHA(format)    format == 0
#define FORMAT_HAS_NO_ALPHA(format) format < 0
static SDL_INLINE int detect_format(SDL_PixelFormat *pf)
{
    if (pf->format == SDL_PIXELFORMAT_ARGB2101010) {
        return FORMAT_2101010;
    } else if (pf->Amask) {
        return FORMAT_ALPHA;
    } else {
        return FORMAT_NO_ALPHA;
    }
}

static void SDL_BlitTriangle_Slow(SDL_BlitInfo *info,
                                  SDL_Point s2_x_area, SDL_Rect dstrect, int area, int bias_w0, int bias_w1, int bias_w2,
                                  int d2d1_y, int d1d2_x, int d0d2_y, int d2d0_x, int d1d0_y, int d0d1_x,
                                  int s2s0_x, int s2s1_x, int s2s0_y, int s2s1_y, int w0_row, int w1_row, int w2_row,
                                  SDL_Color c0, SDL_Color c1, SDL_Color c2, int is_uniform)
{
    const int flags = info->flags;
    Uint32 modulateR = info->r;
    Uint32 modulateG = info->g;
    Uint32 modulateB = info->b;
    Uint32 modulateA = info->a;
    Uint32 srcpixel;
    Uint32 srcR, srcG, srcB, srcA;
    Uint32 dstpixel;
    Uint32 dstR, dstG, dstB, dstA;
    SDL_PixelFormat *src_fmt = info->src_fmt;
    SDL_PixelFormat *dst_fmt = info->dst_fmt;
    int srcbpp = src_fmt->BytesPerPixel;
    int dstbpp = dst_fmt->BytesPerPixel;
    int srcfmt_val;
    int dstfmt_val;
    Uint32 rgbmask = ~src_fmt->Amask;
    Uint32 ckey = info->colorkey & rgbmask;

    Uint8 *dst_ptr = info->dst;
    int dst_pitch = info->dst_pitch;

    srcfmt_val = detect_format(src_fmt);
    dstfmt_val = detect_format(dst_fmt);

    TRIANGLE_BEGIN_LOOP
    {
        Uint8 *src;
        Uint8 *dst = dptr;
        TRIANGLE_GET_TEXTCOORD
        src = (info->src + (srcy * info->src_pitch) + (srcx * srcbpp));
        if (FORMAT_HAS_ALPHA(srcfmt_val)) {
            DISEMBLE_RGBA(src, srcbpp, src_fmt, srcpixel, srcR, srcG, srcB, srcA);
        } else if (FORMAT_HAS_NO_ALPHA(srcfmt_val)) {
            DISEMBLE_RGB(src, srcbpp, src_fmt, srcpixel, srcR, srcG, srcB);
            srcA = 0xFF;
        } else {
            /* SDL_PIXELFORMAT_ARGB2101010 */
            srcpixel = *((Uint32 *)(src));
            RGBA_FROM_ARGB2101010(srcpixel, srcR, srcG, srcB, srcA);
        }
        if (flags & SDL_COPY_COLORKEY) {
            /* srcpixel isn't set for 24 bpp */
            if (srcbpp == 3) {
                srcpixel = (srcR << src_fmt->Rshift) |
                           (srcG << src_fmt->Gshift) | (srcB << src_fmt->Bshift);
            }
            if ((srcpixel & rgbmask) == ckey) {
                continue;
            }
        }
        if ((flags & (SDL_COPY_BLEND | SDL_COPY_ADD | SDL_COPY_MOD | SDL_COPY_MUL))) {
            if (FORMAT_HAS_ALPHA(dstfmt_val)) {
                DISEMBLE_RGBA(dst, dstbpp, dst_fmt, dstpixel, dstR, dstG, dstB, dstA);
            } else if (FORMAT_HAS_NO_ALPHA(dstfmt_val)) {
                DISEMBLE_RGB(dst, dstbpp, dst_fmt, dstpixel, dstR, dstG, dstB);
                dstA = 0xFF;
            } else {
                /* SDL_PIXELFORMAT_ARGB2101010 */
                dstpixel = *((Uint32 *) (dst));
                RGBA_FROM_ARGB2101010(dstpixel, dstR, dstG, dstB, dstA);
            }
        } else {
            /* don't care */
            dstR = dstG = dstB = dstA = 0;
        }

        if (!is_uniform) {
            TRIANGLE_GET_COLOR
            modulateR = r;
            modulateG = g;
            modulateB = b;
            modulateA = a;
        }

        if (flags & SDL_COPY_MODULATE_COLOR) {
            srcR = (srcR * modulateR) / 255;
            srcG = (srcG * modulateG) / 255;
            srcB = (srcB * modulateB) / 255;
        }
        if (flags & SDL_COPY_MODULATE_ALPHA) {
            srcA = (srcA * modulateA) / 255;
        }
        if (flags & (SDL_COPY_BLEND | SDL_COPY_ADD)) {
            /* This goes away if we ever use premultiplied alpha */
            if (srcA < 255) {
                srcR = (srcR * srcA) / 255;
                srcG = (srcG * srcA) / 255;
                srcB = (srcB * srcA) / 255;
            }
        }
        switch (flags & (SDL_COPY_BLEND | SDL_COPY_ADD | SDL_COPY_MOD | SDL_COPY_MUL)) {
        case 0:
            dstR = srcR;
            dstG = srcG;
            dstB = srcB;
            dstA = srcA;
            break;
        case SDL_COPY_BLEND:
            dstR = srcR + ((255 - srcA) * dstR) / 255;
            dstG = srcG + ((255 - srcA) * dstG) / 255;
            dstB = srcB + ((255 - srcA) * dstB) / 255;
            dstA = srcA + ((255 - srcA) * dstA) / 255;
            break;
        case SDL_COPY_ADD:
            dstR = srcR + dstR;
            if (dstR > 255) {
                dstR = 255;
            }
            dstG = srcG + dstG;
            if (dstG > 255) {
                dstG = 255;
            }
            dstB = srcB + dstB;
            if (dstB > 255) {
                dstB = 255;
            }
            break;
        case SDL_COPY_MOD:
            dstR = (srcR * dstR) / 255;
            dstG = (srcG * dstG) / 255;
            dstB = (srcB * dstB) / 255;
            break;
        case SDL_COPY_MUL:
            dstR = ((srcR * dstR) + (dstR * (255 - srcA))) / 255;
            if (dstR > 255) {
                dstR = 255;
            }
            dstG = ((srcG * dstG) + (dstG * (255 - srcA))) / 255;
            if (dstG > 255) {
                dstG = 255;
            }
            dstB = ((srcB * dstB) + (dstB * (255 - srcA))) / 255;
            if (dstB > 255) {
                dstB = 255;
            }
            break;
        }
        if (FORMAT_HAS_ALPHA(dstfmt_val)) {
            ASSEMBLE_RGBA(dst, dstbpp, dst_fmt, dstR, dstG, dstB, dstA);
        } else if (FORMAT_HAS_NO_ALPHA(dstfmt_val)) {
            ASSEMBLE_RGB(dst, dstbpp, dst_fmt, dstR, dstG, dstB);
        } else {
            /* SDL_PIXELFORMAT_ARGB2101010 */
            Uint32 pixel;
            ARGB2101010_FROM_RGBA(pixel, dstR, dstG, dstB, dstA);
            *(Uint32 *)dst = pixel;
        }
    }
    TRIANGLE_END_LOOP
}

#endif /* SDL_VIDEO_RENDER_SW */

/* vi: set ts=4 sw=4 expandtab: */
