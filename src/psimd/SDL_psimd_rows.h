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

#ifndef SDL_psimd_rows_h_
#define SDL_psimd_rows_h_

/* Rows of pixels for 64-bit processors without SIMD instructions: the four
   channels of a pixel, or four of the eight bytes of two pixels, are
   calculated side by side in one register. The operations come from
   pseudo_simd.h (https://github.com/kulichbulich/mips-pseudo-simd).

   This file needs only pseudo_simd.h, so the loops can be timed and compared
   without the rest of SDL.

   The file is the same as in the branch `SDL3-irix` of kulichbulich/SDL (SDL 3), but
   for psimd_rows_copy(): programs for SDL 2 may compare the unused byte of a
   format without alpha with a color key, so it has to become 0 as in the C code.
   When pixels are blended it is written as 0xFF or left alone.
*/

#include "pseudo_simd.h"

typedef unsigned int psimd_u32; /* a pixel */

/* How the bytes of a pixel move when it goes from one 8888 format to another */
enum
{
    PSIMD_ORDER_SAME,
    PSIMD_ORDER_SWAP20,  /* ARGB <-> ABGR */
    PSIMD_ORDER_SWAP31,  /* RGBA <-> BGRA */
    PSIMD_ORDER_LEFT,    /* ARGB -> RGBA, ABGR -> BGRA */
    PSIMD_ORDER_RIGHT,   /* RGBA -> ARGB, BGRA -> ABGR */
    PSIMD_ORDER_REVERSE, /* ARGB <-> BGRA, ABGR <-> RGBA */
    PSIMD_ORDER_COUNT
};

/* The pixel at the lower address is in the upper half on a big-endian machine */
#if PSIMD_BIG_ENDIAN
#define PSIMD_FIRST(x)  ((x) >> 32)
#define PSIMD_SECOND(x) ((x) & k->lower)
#define PSIMD_FIRST_SHIFT  32
#define PSIMD_SECOND_SHIFT 0
#else
#define PSIMD_FIRST(x)  ((x) & k->lower)
#define PSIMD_SECOND(x) ((x) >> 32)
#define PSIMD_FIRST_SHIFT  0
#define PSIMD_SECOND_SHIFT 32
#endif

#define PSIMD_TWO(pixel) ((psimd_t)(pixel) << 32 | (pixel))

/* x / 255 rounded down for x up to 65025, the same as MULT_DIV_255 and DRAW_MUL.
   The result is in the upper byte of each lane, the lower one is 0. */
PSIMD_INLINE psimd_t psimd_rows_div255_up(const psimd_k *k, psimd_t x)
{
    x += k->one;
    return (x + ((x >> 8) & k->low)) & k->high;
}

/* The four bytes of a pixel in four lanes, in the order 3 1 2 0. That order
   takes three instructions, and blending does not care about it. */
PSIMD_INLINE psimd_t psimd_rows_open(const psimd_k *k, psimd_t pixel)
{
    return (pixel | (pixel << 24)) & k->low;
}
/* ... and back, from the upper bytes of the lanes */
PSIMD_INLINE psimd_u32 psimd_rows_close_up(psimd_t x)
{
    return (psimd_u32)((x >> 8) | (x >> 32));
}

/* Two pixels at once */
PSIMD_INLINE psimd_t psimd_rows_order(const psimd_k *k, psimd_t x, int order)
{
    const psimd_t byte0 = 0x000000FF000000FFULL;
    switch (order) {
    case PSIMD_ORDER_SWAP20:
        return (x & k->high) | psimd_swap_pairs(k, x & k->low);
    case PSIMD_ORDER_SWAP31:
        return (x & k->low) | psimd_swap_pairs(k, x & k->high);
    case PSIMD_ORDER_LEFT:
        return ((x << 8) & ~byte0) | ((x >> 24) & byte0);
    case PSIMD_ORDER_RIGHT:
        return ((x >> 8) & ~(byte0 << 24)) | ((x & byte0) << 24);
    case PSIMD_ORDER_REVERSE:
        return psimd_swap_pairs(k, psimd_swap_bytes16(k, x));
    default:
        return x;
    }
}

/* ---- copies into another byte order */

/* fill: bits that are set in every pixel, keep: those that may be; for two pixels */

PSIMD_INLINE void psimd_rows_copy(const psimd_k *k, psimd_u32 *dst, const psimd_u32 *src, int n, int order, psimd_t fill, psimd_t keep)
{
    if (n > 0 && ((size_t)dst & 4)) {
        *dst++ = (psimd_u32)((psimd_rows_order(k, *src++, order) | fill) & keep);
        --n;
    }
    if ((size_t)src & 4) {
        for (; n >= 4; n -= 4, dst += 4, src += 4) {
            psimd_t x = PSIMD_LOAD_ANY(src), y = PSIMD_LOAD_ANY(src + 2);
            PSIMD_STORE(dst, (psimd_rows_order(k, x, order) | fill) & keep);
            PSIMD_STORE(dst + 2, (psimd_rows_order(k, y, order) | fill) & keep);
        }
    } else {
        for (; n >= 4; n -= 4, dst += 4, src += 4) {
            psimd_t x = PSIMD_LOAD(src), y = PSIMD_LOAD(src + 2);
            PSIMD_STORE(dst, (psimd_rows_order(k, x, order) | fill) & keep);
            PSIMD_STORE(dst + 2, (psimd_rows_order(k, y, order) | fill) & keep);
        }
    }
    for (; n > 0; --n) {
        *dst++ = (psimd_u32)((psimd_rows_order(k, *src++, order) | fill) & keep);
    }
}

/* ---- alpha of each pixel */

/* s * alpha + d * (255 - alpha), divided by 255. There are two ways in SDL:
   apart = 0: the sum is divided (ALPHA_BLEND_8888). It takes one multiplication.
   apart = 1: both products are divided (SDL_blit_auto.c) */
PSIMD_INLINE psimd_u32 psimd_rows_mix(const psimd_k *k, psimd_t s, psimd_t d, psimd_u32 alpha, int apart)
{
    s = psimd_rows_open(k, s);
    d = psimd_rows_open(k, d);
    if (apart) {
        return psimd_rows_close_up(psimd_rows_div255_up(k, s * (psimd_t)alpha) +
                                   psimd_rows_div255_up(k, d * (psimd_t)(0xFF - alpha)));
    }
    return psimd_rows_close_up(psimd_rows_div255_up(k, (s - d) * (psimd_t)alpha + (d << 8) - d));
}

/* ashift: where the alpha is in a source pixel; amask: its mask, for two pixels
   fill:   mask of the alpha or the unused byte in the destination, for two pixels */
PSIMD_INLINE void psimd_rows_blend(const psimd_k *k, psimd_u32 *dst, const psimd_u32 *src, int n, int order,
                                   int ashift, psimd_t amask, psimd_t fill, int apart)
{
    int one = (n > 0 && ((size_t)src & 4)); /* a single pixel, before or behind the pairs */
    for (;;) {
        for (; one; one = 0, --n, ++dst, ++src) {
            const psimd_t x = *src;
            if (x & amask) {
                *dst = psimd_rows_mix(k, (psimd_rows_order(k, x, order) | fill) & k->lower, *dst, (psimd_u32)(x >> ashift) & 0xFF, apart);
            }
        }
        for (; n >= 2; n -= 2, dst += 2, src += 2) {
            const psimd_t x = PSIMD_LOAD(src), a = x & amask;
            psimd_t y;
            if (a == 0) {
                continue; /* two transparent pixels */
            }
            y = psimd_rows_order(k, x, order) | fill;
            if (a == amask) {
                PSIMD_STORE_ANY(dst, y); /* two opaque ones */
            } else {
                const psimd_u32 d0 = dst[0], d1 = dst[1];
                dst[0] = psimd_rows_mix(k, PSIMD_FIRST(y), d0, (psimd_u32)(x >> (PSIMD_FIRST_SHIFT + ashift)) & 0xFF, apart);
                dst[1] = psimd_rows_mix(k, PSIMD_SECOND(y), d1, (psimd_u32)(x >> (PSIMD_SECOND_SHIFT + ashift)) & 0xFF, apart);
            }
        }
        if (n <= 0) {
            break;
        }
        one = 1;
    }
}

/* dst + src * alpha, limited to 255; the alpha of the destination stays */
PSIMD_INLINE void psimd_rows_add(const psimd_k *k, psimd_u32 *dst, const psimd_u32 *src, int n, int order,
                                 int ashift, psimd_t amask, psimd_t fill)
{
    int one = (n > 0 && ((size_t)src & 4));
    for (;;) {
        for (; one; one = 0, --n, ++dst, ++src) {
            const psimd_t x = *src;
            const psimd_t y = psimd_rows_open(k, (psimd_rows_order(k, x, order) & ~fill) & k->lower);
            *dst = (psimd_u32)psimd_add_sat8(k, *dst, psimd_rows_close_up(psimd_rows_div255_up(k, y * ((x >> ashift) & 0xFF))));
        }
        for (; n >= 2; n -= 2, dst += 2, src += 2) {
            const psimd_t x = PSIMD_LOAD(src), a = x & amask;
            psimd_t y;
            if (a == 0) {
                continue;
            }
            y = psimd_rows_order(k, x, order) & ~fill;
            if (a != amask) {
                const psimd_t u = psimd_rows_div255_up(k, psimd_rows_open(k, y >> 32) * ((x >> (32 + ashift)) & 0xFF));
                const psimd_t v = psimd_rows_div255_up(k, psimd_rows_open(k, y & k->lower) * ((x >> ashift) & 0xFF));
                y = (u >> 8 | u >> 32) << 32 | psimd_rows_close_up(v);
            }
            PSIMD_STORE_ANY(dst, psimd_add_sat8(k, PSIMD_LOAD_ANY(dst), y));
        }
        if (n <= 0) {
            break;
        }
        one = 1;
    }
}

/* ---- one alpha for the whole surface: four of the eight bytes at a time */

PSIMD_INLINE psimd_t psimd_rows_mix2(const psimd_k *k, psimd_t s, psimd_t d, psimd_t alpha)
{
    psimd_t de = psimd_even_bytes(k, d), od = psimd_odd_bytes(k, d);
    psimd_t e = (psimd_even_bytes(k, s) - de) * alpha + (de << 8) - de;
    psimd_t o = (psimd_odd_bytes(k, s) - od) * alpha + (od << 8) - od;
    return (psimd_rows_div255_up(k, e) >> 8) | psimd_rows_div255_up(k, o);
}

/* fill:   mask of the alpha or the unused byte in the destination, for two pixels
   opaque: the same if the destination becomes opaque, or 0 to blend its alpha */
PSIMD_INLINE void psimd_rows_surface_alpha(const psimd_k *k, psimd_u32 *dst, const psimd_u32 *src, int n, int order,
                                           psimd_t alpha, psimd_t fill, psimd_t opaque)
{
    if (n > 0 && ((size_t)dst & 4)) {
        *dst = psimd_rows_mix(k, (psimd_rows_order(k, *src++, order) | fill) & k->lower, *dst, (psimd_u32)alpha, 0) | (psimd_u32)opaque;
        ++dst;
        --n;
    }
    if ((size_t)src & 4) {
        for (; n >= 2; n -= 2, dst += 2, src += 2) {
            psimd_t y = psimd_rows_order(k, PSIMD_LOAD_ANY(src), order) | fill;
            PSIMD_STORE(dst, psimd_rows_mix2(k, y, PSIMD_LOAD(dst), alpha) | opaque);
        }
    } else {
        for (; n >= 2; n -= 2, dst += 2, src += 2) {
            psimd_t y = psimd_rows_order(k, PSIMD_LOAD(src), order) | fill;
            PSIMD_STORE(dst, psimd_rows_mix2(k, y, PSIMD_LOAD(dst), alpha) | opaque);
        }
    }
    if (n > 0) {
        *dst = psimd_rows_mix(k, (psimd_rows_order(k, *src, order) | fill) & k->lower, *dst, (psimd_u32)alpha, 0) | (psimd_u32)opaque;
    }
}

/* The same with one color, in the format of the destination: psimd_rows_blend(..., apart = 0) for an alpha of 1 to 254 */
PSIMD_INLINE void psimd_rows_fill_surface_alpha(const psimd_k *k, psimd_u32 *dst, int n, psimd_u32 color, psimd_t alpha)
{
    const psimd_t two = PSIMD_TWO((psimd_t)color);
    const psimd_t e = psimd_even_bytes(k, two) * alpha, o = psimd_odd_bytes(k, two) * alpha, inva = 0xFF - alpha;

    if (n > 0 && ((size_t)dst & 4)) {
        *dst = psimd_rows_mix(k, color, *dst, (psimd_u32)alpha, 0);
        ++dst;
        --n;
    }
    for (; n >= 2; n -= 2, dst += 2) {
        const psimd_t d = PSIMD_LOAD(dst);
        PSIMD_STORE(dst, (psimd_rows_div255_up(k, psimd_even_bytes(k, d) * inva + e) >> 8) |
                         psimd_rows_div255_up(k, psimd_odd_bytes(k, d) * inva + o));
    }
    if (n > 0) {
        *dst = psimd_rows_mix(k, color, *dst, (psimd_u32)alpha, 0);
    }
}

/* BlitRGBtoRGBSurfaceAlpha128: (s + d) / 2 */
PSIMD_INLINE void psimd_rows_average(const psimd_k *k, psimd_u32 *dst, const psimd_u32 *src, int n, psimd_t fill)
{
    if (n > 0 && ((size_t)dst & 4)) {
        *dst = (psimd_u32)(psimd_avg8(k, *src++, *dst) | fill);
        ++dst;
        --n;
    }
    if ((size_t)src & 4) {
        for (; n >= 2; n -= 2, dst += 2, src += 2) {
            PSIMD_STORE(dst, psimd_avg8(k, PSIMD_LOAD_ANY(src), PSIMD_LOAD(dst)) | fill);
        }
    } else {
        for (; n >= 2; n -= 2, dst += 2, src += 2) {
            PSIMD_STORE(dst, psimd_avg8(k, PSIMD_LOAD(src), PSIMD_LOAD(dst)) | fill);
        }
    }
    if (n > 0) {
        *dst = (psimd_u32)(psimd_avg8(k, *src, *dst) | fill);
    }
}

/* ---- the source multiplied by a color and an alpha, then blended as in SDL_blit_auto.c */

typedef struct
{
    int src_shift[4]; /* R G B A in a source pixel */
    int lane[3];      /* R G B in an opened destination pixel */
    psimd_u32 mod[4]; /* R G B A, 0 to 255 */
    psimd_t fill;     /* mask of the alpha or the unused byte in the destination, two pixels */
} psimd_rows_format;

/* The lane, in bits, where psimd_rows_open puts the byte at `shift` */
PSIMD_INLINE int psimd_rows_lane(int shift)
{
    return (shift & 8) ? 24 + shift : shift;
}

PSIMD_INLINE void psimd_rows_modulate(const psimd_k *k, psimd_u32 *dst, const psimd_u32 *src, int n, int color, const psimd_rows_format *f)
{
    const int rs = f->src_shift[0], gs = f->src_shift[1], bs = f->src_shift[2], as = f->src_shift[3];
    const int rl = f->lane[0], gl = f->lane[1], bl = f->lane[2];
    const psimd_u32 mr = f->mod[0], mg = f->mod[1], mb = f->mod[2], ma = f->mod[3];
    const psimd_t full = psimd_rows_open(k, f->fill & k->lower);

    for (; n > 0; --n, ++dst, ++src) {
        const psimd_u32 p = *src;
        psimd_u32 a = ((p >> as) & 0xFF) * ma + 1;
        psimd_t s;

        a = (a + (a >> 8)) >> 8;
        if (a == 0) {
            continue;
        }
        if (color) {
            /* three products side by side, divided together */
            s = (psimd_t)(((p >> rs) & 0xFF) * mr) << rl |
                (psimd_t)(((p >> gs) & 0xFF) * mg) << gl |
                (psimd_t)(((p >> bs) & 0xFF) * mb) << bl;
            s = (psimd_rows_div255_up(k, s) >> 8) | full;
        } else {
            s = (psimd_t)((p >> rs) & 0xFF) << rl |
                (psimd_t)((p >> gs) & 0xFF) << gl |
                (psimd_t)((p >> bs) & 0xFF) << bl | full;
        }
        if (a == 0xFF) {
            *dst = psimd_rows_close_up(s << 8);
        } else {
            const psimd_t d = psimd_rows_open(k, *dst);
            *dst = psimd_rows_close_up(psimd_rows_div255_up(k, s * (psimd_t)a) +
                                       psimd_rows_div255_up(k, d * (psimd_t)(0xFF - a)));
        }
    }
}

/* ---- rows of a triangle: the pixels have been collected in a buffer (SDL_DrawRowPSIMD) */

/* Every byte of the pixels multiplied by its own number and divided by 255.
   mod: for the bytes 0 to 3, counted from the lowest one
   The buffer is aligned to 8 bytes, and an odd row uses one pixel more of it. */
PSIMD_INLINE void psimd_rows_multiply(const psimd_k *k, psimd_u32 *pixels, int n, const psimd_u32 mod[4])
{
    const psimd_t byte0 = 0x000000FF000000FFULL, byte2 = byte0 << 16;
    const psimd_t m0 = mod[0], m1 = mod[1], m2 = mod[2], m3 = mod[3];

    for (; n > 0; n -= 2, pixels += 2) {
        const psimd_t x = PSIMD_LOAD(pixels), y = x >> 8;
        const psimd_t e = (x & byte0) * m0 + (x & byte2) * m2;
        const psimd_t o = (y & byte0) * m1 + (y & byte2) * m3;
        PSIMD_STORE(pixels, (psimd_rows_div255_up(k, e) >> 8) | psimd_rows_div255_up(k, o));
    }
}

/* The same with numbers that change from pixel to pixel by `step`; they have
   `bits` bits behind the point. Pixels without a bit of `skip` stay as they are. */
PSIMD_INLINE void psimd_rows_multiply_steps(const psimd_k *k, psimd_u32 *pixels, int n, const psimd_t mod[4], const psimd_t step[4], int bits, psimd_u32 skip)
{
    psimd_t m0 = mod[0], m1 = mod[1], m2 = mod[2], m3 = mod[3];
    const psimd_t s0 = step[0], s1 = step[1], s2 = step[2], s3 = step[3];

    for (; n > 0; --n, ++pixels, m0 += s0, m1 += s1, m2 += s2, m3 += s3) {
        const psimd_u32 p = *pixels;
        if (p & skip) {
            /* the lanes of psimd_rows_open: 3 1 2 0 */
            const psimd_t x = (psimd_t)((p & 0xFF) * (psimd_u32)(m0 >> bits)) |
                              (psimd_t)(((p >> 16) & 0xFF) * (psimd_u32)(m2 >> bits)) << 16 |
                              (psimd_t)(((p >> 8) & 0xFF) * (psimd_u32)(m1 >> bits)) << 32 |
                              (psimd_t)((p >> 24) * (psimd_u32)(m3 >> bits)) << 48;
            *pixels = psimd_rows_close_up(psimd_rows_div255_up(k, x));
        }
    }
}

/* Pixels of nothing but these numbers */
PSIMD_INLINE void psimd_rows_steps(psimd_u32 *pixels, int n, const psimd_t mod[4], const psimd_t step[4], int bits)
{
    psimd_t m0 = mod[0], m1 = mod[1], m2 = mod[2], m3 = mod[3];
    const psimd_t s0 = step[0], s1 = step[1], s2 = step[2], s3 = step[3];

    for (; n > 0; --n, ++pixels, m0 += s0, m1 += s1, m2 += s2, m3 += s3) {
        *pixels = (psimd_u32)(m0 >> bits) | (psimd_u32)(m1 >> bits) << 8 |
                  (psimd_u32)(m2 >> bits) << 16 | (psimd_u32)(m3 >> bits) << 24;
    }
}

/* pixels &= keep (two pixels) */
PSIMD_INLINE void psimd_rows_mask(psimd_u32 *dst, int n, psimd_t keep)
{
    if (n > 0 && ((size_t)dst & 4)) {
        *dst++ &= (psimd_u32)keep;
        --n;
    }
    for (; n >= 2; n -= 2, dst += 2) {
        PSIMD_STORE(dst, PSIMD_LOAD(dst) & keep);
    }
    if (n > 0) {
        *dst &= (psimd_u32)keep;
    }
}

/* ---- rectangles (SDL_BlendFillRect) */

/* dst = dst * inva / 255 + color
   color: two pixels, their colors already multiplied by the alpha
   keep:  mask of the bytes that take part, two pixels */
PSIMD_INLINE void psimd_rows_fill_blend(const psimd_k *k, psimd_u32 *dst, int n, psimd_t inva, psimd_t color, psimd_t keep)
{
    int one = (n > 0 && ((size_t)dst & 4));
    for (;;) {
        for (; one; one = 0, --n, ++dst) {
            psimd_t d = psimd_rows_open(k, *dst & keep);
            *dst = psimd_rows_close_up(psimd_rows_div255_up(k, d * inva)) + (psimd_u32)color;
        }
        for (; n >= 2; n -= 2, dst += 2) {
            psimd_t d = PSIMD_LOAD(dst) & keep;
            psimd_t e = psimd_even_bytes(k, d) * inva, o = psimd_odd_bytes(k, d) * inva;
            PSIMD_STORE(dst, ((psimd_rows_div255_up(k, e) >> 8) | psimd_rows_div255_up(k, o)) + color);
        }
        if (n <= 0) {
            break;
        }
        one = 1;
    }
}

/* dst = dst + color, limited to 255 */
PSIMD_INLINE void psimd_rows_fill_add(const psimd_k *k, psimd_u32 *dst, int n, psimd_t color)
{
    if (n > 0 && ((size_t)dst & 4)) {
        *dst = (psimd_u32)psimd_add_sat8(k, *dst, color & k->lower);
        ++dst;
        --n;
    }
    for (; n >= 2; n -= 2, dst += 2) {
        PSIMD_STORE(dst, psimd_add_sat8(k, PSIMD_LOAD(dst), color));
    }
    if (n > 0) {
        *dst = (psimd_u32)psimd_add_sat8(k, *dst, color & k->lower);
    }
}

/* ---- one row of a linearly scaled picture (scale_mat) */

/* (a * (128 - f) + b * f) / 128 */
PSIMD_INLINE psimd_t psimd_rows_between(const psimd_k *k, psimd_t a, psimd_t b, psimd_t f)
{
    return (((a << 7) + (b - a) * f) >> 7) & k->low;
}

/* row0, row1: the two rows of the source, fh: how far the result is between them, 0 to 127
   left, middle, right: pixels before the first column, between columns, behind the last pair
   pos, step: source column as 16.16 number, for the middle */
PSIMD_INLINE void psimd_rows_linear(const psimd_k *k, psimd_u32 *dst, const psimd_u32 *row0, const psimd_u32 *row1, int fh,
                                    int left, int middle, int right, int src_w, psimd_u32 pos, psimd_u32 step)
{
    const psimd_t f = (psimd_t)fh;
    psimd_t a, b; /* two neighbours of the source, already mixed vertically */
    int column = -2;

#define PSIMD_COLUMN(i) (f ? psimd_rows_between(k, psimd_rows_open(k, row0[i]), psimd_rows_open(k, row1[i]), f) : psimd_rows_open(k, row0[i]))
    if (left > 0) {
        psimd_u32 pixel;
        a = PSIMD_COLUMN(0);
        pixel = psimd_rows_close_up(a << 8);
        do {
            *dst++ = pixel;
        } while (--left > 0);
    }
    a = b = 0;
    for (; middle > 0; --middle, pos += step) {
        const int i = (int)(pos >> 16);
        if (i != column) {
            /* enlarging needs one new column at a time */
            a = (i == column + 1) ? b : PSIMD_COLUMN(i);
            b = PSIMD_COLUMN(i + 1);
            column = i;
        }
        /* << 1 puts the seven bits behind the point out of the lower byte */
        *dst++ = psimd_rows_close_up((((a << 7) + (b - a) * (psimd_t)((pos >> 9) & 0x7F)) << 1) & k->high);
    }
    if (right > 0) {
        psimd_u32 pixel;
        a = PSIMD_COLUMN(src_w - 1);
        pixel = psimd_rows_close_up(a << 8);
        do {
            *dst++ = pixel;
        } while (--right > 0);
    }
#undef PSIMD_COLUMN
}

/* ---- two rows of YUV with one U and V for four pixels (yuv2rgb/yuv_rgb_std.c) */

typedef struct
{
    int y_shift, y_factor, v_r, u_g, v_g, u_b; /* YUV2RGBParam: 64 times the number */
} psimd_rows_yuv;

/* Where red, green and blue go */
enum
{
    PSIMD_YUV_ARGB,
    PSIMD_YUV_ABGR,
    PSIMD_YUV_RGBA,
    PSIMD_YUV_BGRA
};

/* The sums go from -18480 (BT.709: -16 * 75 - 128 * 135) to 35070: more than
   a signed lane holds, less than an unsigned one. So the lanes hold the sum +
   384 * 64 from the start, 6096 to 59646, and all of this is in separate form. */
#define PSIMD_YUV_ABOVE 384

/* sum / 64, rounded down, in sum form */
PSIMD_INLINE psimd_t psimd_rows_yuv_shift(psimd_t x)
{
    return ((x >> 6) & PSIMD_ALL4(0x03FF)) - PSIMD_ALL4(PSIMD_YUV_ABOVE);
}

/* Four pixels that are not neighbours: the columns 0 2 4 6 or 1 3 5 7 */
PSIMD_INLINE void psimd_rows_yuv_four(const psimd_k *k, psimd_t y, psimd_t r, psimd_t g, psimd_t b, int format, psimd_t *p31, psimd_t *p20)
{
    psimd_t t;
    r = psimd_rows_yuv_shift(y + r);
    g = psimd_rows_yuv_shift(y + g);
    b = psimd_rows_yuv_shift(y + b);
    if (psimd_outside255(k, r | g | b)) { /* rare in a picture that was RGB once */
        r = psimd_limit(k, r);
        g = psimd_limit(k, g);
        b = psimd_limit(k, b);
    }
    if (format == PSIMD_YUV_ARGB || format == PSIMD_YUV_RGBA) {
        t = r;
        r = b;
        b = t;
    }
    psimd_join_rgb(k, r, g, b, p31, p20); /* b << 16 | g << 8 | r */
    if (format == PSIMD_YUV_RGBA || format == PSIMD_YUV_BGRA) {
        const psimd_t fill = 0x000000FF000000FFULL;
        *p31 = *p31 << 8 | fill;
        *p20 = *p20 << 8 | fill;
    } else {
        const psimd_t fill = 0xFF000000FF000000ULL;
        *p31 |= fill;
        *p20 |= fill;
    }
}

PSIMD_INLINE void psimd_rows_yuv_eight(const psimd_k *k, psimd_u32 *dst, const unsigned char *luma, psimd_t factor, psimd_t r, psimd_t g, psimd_t b, int format)
{
    const psimd_t y = psimd_load_first_up(luma);
    psimd_t p04, p26, p15, p37;
    /* The odd bytes are the pixels 0 2 4 6 here, because pixel 0 is at the upper end */
    psimd_rows_yuv_four(k, psimd_odd_bytes(k, y) * factor, r, g, b, format, &p04, &p26);
    psimd_rows_yuv_four(k, psimd_even_bytes(k, y) * factor, r, g, b, format, &p15, &p37);
#if PSIMD_BIG_ENDIAN
    PSIMD_STORE_ANY(dst, (p04 & ~k->lower) | p15 >> 32);
    PSIMD_STORE_ANY(dst + 2, (p26 & ~k->lower) | p37 >> 32);
    PSIMD_STORE_ANY(dst + 4, p04 << 32 | (p15 & k->lower));
    PSIMD_STORE_ANY(dst + 6, p26 << 32 | (p37 & k->lower));
#else
    PSIMD_STORE_ANY(dst, (p15 & ~k->lower) | p04 >> 32);
    PSIMD_STORE_ANY(dst + 2, (p37 & ~k->lower) | p26 >> 32);
    PSIMD_STORE_ANY(dst + 4, p15 << 32 | (p04 & k->lower));
    PSIMD_STORE_ANY(dst + 6, p37 << 32 | (p26 & k->lower));
#endif
}

/* n pixels of the rows dst0 and dst1; without a second row dst1 and y1 are NULL.
   step is 1 for planes of U and V, and 2 for one plane with both in turn (NV12,
   NV21), where u and v are neighbors. Only whole groups of eight: the return
   value says how many pixels are done. */
PSIMD_INLINE int psimd_rows_yuv420(const psimd_k *k, psimd_u32 *dst0, psimd_u32 *dst1, const unsigned char *y0, const unsigned char *y1,
                                   const unsigned char *u, const unsigned char *v, int step, int n, const psimd_rows_yuv *p, int format)
{
    const psimd_t factor = (psimd_t)p->y_factor;
    const psimd_t vr = (psimd_t)(long long)p->v_r, ug = (psimd_t)(long long)p->u_g, vg = (psimd_t)(long long)p->v_g, ub = (psimd_t)(long long)p->u_b;
    /* What does not depend on the pixel: 384 * 64 - y_shift * y_factor - 128 * (the factors of u and v) */
    const int above = PSIMD_YUV_ABOVE * 64 - p->y_shift * p->y_factor;
    const psimd_t r0 = PSIMD_ALL4(1) * (psimd_t)(above - 128 * p->v_r);
    const psimd_t g0 = PSIMD_ALL4(1) * (psimd_t)(above - 128 * (p->u_g + p->v_g));
    const psimd_t b0 = PSIMD_ALL4(1) * (psimd_t)(above - 128 * p->u_b);
    int i;

    for (i = 0; i + 8 <= n; i += 8, u += 4 * step, v += 4 * step) {
        /* U and V of four pairs of columns: the same lanes for the even and the odd columns */
        psimd_t uu, vv, r, g, b;
        if (step == 1) {
            uu = psimd_bytes_to_lanes(k, PSIMD_FIRST_UP32(PSIMD_LOAD32_ANY(u)));
            vv = psimd_bytes_to_lanes(k, PSIMD_FIRST_UP32(PSIMD_LOAD32_ANY(v)));
        } else if (u < v) {
            const psimd_t both = psimd_load_first_up(u);
            uu = psimd_odd_bytes(k, both);
            vv = psimd_even_bytes(k, both);
        } else {
            const psimd_t both = psimd_load_first_up(v);
            vv = psimd_odd_bytes(k, both);
            uu = psimd_even_bytes(k, both);
        }
        r = vv * vr + r0;
        g = uu * ug + vv * vg + g0;
        b = uu * ub + b0;
        psimd_rows_yuv_eight(k, dst0 + i, y0 + i, factor, r, g, b, format);
        if (dst1) {
            psimd_rows_yuv_eight(k, dst1 + i, y1 + i, factor, r, g, b, format);
        }
    }
    return i;
}

/* ---- 8-bit pixels with a color key */

PSIMD_INLINE void psimd_rows_key8(const psimd_k *k, unsigned char *dst, const unsigned char *src, int n, unsigned int key)
{
    const psimd_t keys = PSIMD_ALL8(key & 0xFF);
    for (; n > 0 && ((size_t)src & 7); --n, ++dst, ++src) {
        if (*src != key) {
            *dst = *src;
        }
    }
    for (; n >= 8; n -= 8, dst += 8, src += 8) {
        const psimd_t s = PSIMD_LOAD(src), other = s ^ keys;
        psimd_t mask;
        if (other == 0) {
            continue; /* eight transparent pixels */
        }
        mask = psimd_nonzero8(k, other);
        if (mask == ~(psimd_t)0) {
            PSIMD_STORE_ANY(dst, s);
        } else {
            PSIMD_STORE_ANY(dst, psimd_select(mask, s, PSIMD_LOAD_ANY(dst)));
        }
    }
    for (; n > 0; --n, ++dst, ++src) {
        if (*src != key) {
            *dst = *src;
        }
    }
}

#endif /* SDL_psimd_rows_h_ */
