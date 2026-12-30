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
#include "../SDL_internal.h"

#ifdef SDL_PSEUDO_SIMD

/* Blits between the 8888 formats, and 8 bits with a color key, for 64-bit
   processors without SIMD instructions. SDL_psimd_rows.h has the loops. */

#include "SDL_psimd.h"
#include "SDL_psimd_c.h"
#include "SDL_psimd_rows.h"

/* Where a byte goes that is `shift` bits up in the source pixel */
static Uint32 MoveByte(Uint32 shift, int order)
{
    switch (order) {
    case PSIMD_ORDER_SWAP20:
        return (shift & 8) ? shift : (shift ^ 16);
    case PSIMD_ORDER_SWAP31:
        return (shift & 8) ? (shift ^ 16) : shift;
    case PSIMD_ORDER_LEFT:
        return (shift + 8) & 31;
    case PSIMD_ORDER_RIGHT:
        return (shift + 24) & 31;
    case PSIMD_ORDER_REVERSE:
        return 24 - shift;
    default:
        return shift;
    }
}

static int FindOrder(const SDL_PixelFormat *srcfmt, const SDL_PixelFormat *dstfmt)
{
    int order;
    for (order = 0; order < PSIMD_ORDER_COUNT; ++order) {
        if (MoveByte(srcfmt->Rshift, order) == dstfmt->Rshift &&
            MoveByte(srcfmt->Gshift, order) == dstfmt->Gshift &&
            MoveByte(srcfmt->Bshift, order) == dstfmt->Bshift) {
            break;
        }
    }
    return order;
}

/* Where the alpha is, or the byte that is not used */
static int AlphaShift(const SDL_PixelFormat *fmt)
{
    return 48 - fmt->Rshift - fmt->Gshift - fmt->Bshift; /* all four are 0 + 8 + 16 + 24 */
}

/* The mask of it, for two pixels */
static psimd_t AlphaMask(const SDL_PixelFormat *fmt)
{
    return PSIMD_TWO((psimd_t)0xFF << AlphaShift(fmt));
}

/* One loop for every order, because the order is a constant inside it */
#define FOR_THIS_ORDER(order, ROWS)                               \
    switch (order) {                                              \
    case PSIMD_ORDER_SAME:    ROWS(PSIMD_ORDER_SAME);    break;   \
    case PSIMD_ORDER_SWAP20:  ROWS(PSIMD_ORDER_SWAP20);  break;   \
    case PSIMD_ORDER_SWAP31:  ROWS(PSIMD_ORDER_SWAP31);  break;   \
    case PSIMD_ORDER_LEFT:    ROWS(PSIMD_ORDER_LEFT);    break;   \
    case PSIMD_ORDER_RIGHT:   ROWS(PSIMD_ORDER_RIGHT);   break;   \
    case PSIMD_ORDER_REVERSE: ROWS(PSIMD_ORDER_REVERSE); break;   \
    }

static void Blit8888to8888PSIMD(SDL_BlitInfo *info)
{
    SDL_PSIMD_CONSTANTS(k);
    const int width = info->dst_w;
    int height = info->dst_h;
    const Uint8 *src = info->src;
    Uint8 *dst = info->dst;
    const int order = FindOrder(info->src_fmt, info->dst_fmt);

    if (info->dst_fmt->Amask) {
        const psimd_t fill = info->src_fmt->Amask ? 0 : AlphaMask(info->dst_fmt);
#define ROWS(order)                                                                                           \
        for (; height > 0; --height, src += info->src_pitch, dst += info->dst_pitch) {                        \
            psimd_rows_copy(k, (psimd_u32 *)dst, (const psimd_u32 *)src, width, order, fill, ~(psimd_t)0);    \
        }
        FOR_THIS_ORDER(order, ROWS)
#undef ROWS
    } else {
        const psimd_t keep = ~AlphaMask(info->dst_fmt);
#define ROWS(order)                                                                                           \
        for (; height > 0; --height, src += info->src_pitch, dst += info->dst_pitch) {                        \
            psimd_rows_copy(k, (psimd_u32 *)dst, (const psimd_u32 *)src, width, order, 0, keep);              \
        }
        FOR_THIS_ORDER(order, ROWS)
#undef ROWS
    }
}

static void Blit8888to8888PixelAlphaPSIMD(SDL_BlitInfo *info)
{
    SDL_PSIMD_CONSTANTS(k);
    const int width = info->dst_w;
    int height = info->dst_h;
    const Uint8 *src = info->src;
    Uint8 *dst = info->dst;
    const int ashift = info->src_fmt->Ashift;
    const psimd_t amask = AlphaMask(info->src_fmt), fill = AlphaMask(info->dst_fmt);

#define ROWS(order)                                                                                           \
    for (; height > 0; --height, src += info->src_pitch, dst += info->dst_pitch) {                            \
        psimd_rows_blend(k, (psimd_u32 *)dst, (const psimd_u32 *)src, width, order, ashift, amask, fill, 0);  \
    }
    FOR_THIS_ORDER(FindOrder(info->src_fmt, info->dst_fmt), ROWS)
#undef ROWS
}

/* The source has no alpha, the surface has one for all pixels */
static void Blit8888to8888SurfaceAlphaPSIMD(SDL_BlitInfo *info)
{
    SDL_PSIMD_CONSTANTS(k);
    const int width = info->dst_w;
    int height = info->dst_h;
    const Uint8 *src = info->src;
    Uint8 *dst = info->dst;
    const Uint32 alpha = info->a;
    const psimd_t fill = AlphaMask(info->dst_fmt);
    const int order = FindOrder(info->src_fmt, info->dst_fmt);

    if (order == PSIMD_ORDER_SAME && !(fill & 0xFFFFFF)) {
        /* BlitRGBtoRGBSurfaceAlpha() makes the destination opaque */
        for (; height > 0; --height, src += info->src_pitch, dst += info->dst_pitch) {
            if (alpha == 128) {
                psimd_rows_average(k, (psimd_u32 *)dst, (const psimd_u32 *)src, width, fill);
            } else {
                psimd_rows_surface_alpha(k, (psimd_u32 *)dst, (const psimd_u32 *)src, width, PSIMD_ORDER_SAME, alpha, fill, fill);
            }
        }
        return;
    }
    if (alpha == 0) {
        return;
    }
#define ROWS(order)                                                                                              \
    for (; height > 0; --height, src += info->src_pitch, dst += info->dst_pitch) {                               \
        psimd_rows_surface_alpha(k, (psimd_u32 *)dst, (const psimd_u32 *)src, width, order, alpha, fill, 0);     \
    }
    FOR_THIS_ORDER(order, ROWS)
#undef ROWS
}

/* The rows of SDL_blit_auto.c: BLEND with modulation or scaling, ADD with or without scaling */
static void Blit8888to8888GeneralPSIMD(SDL_BlitInfo *info)
{
    SDL_PSIMD_CONSTANTS(k);
    const SDL_PixelFormat *srcfmt = info->src_fmt, *dstfmt = info->dst_fmt;
    const int flags = info->flags;
    const int order = FindOrder(srcfmt, dstfmt);
    const int scale = (flags & SDL_COPY_NEAREST) != 0;
    const int collect = scale || !srcfmt->Amask;
    const psimd_t amask = AlphaMask(srcfmt), fill = AlphaMask(dstfmt);
    const Uint32 opaque = srcfmt->Amask ? 0 : (Uint32)amask;
    Uint32 incx = 0, incy = 0, posy = 0;
    const int ashift = AlphaShift(srcfmt);
    Uint8 *dst = info->dst;
    psimd_rows_format f;
    psimd_t buffer[64]; /* 128 pixels */
    int x, y, i;

    f.src_shift[0] = srcfmt->Rshift;
    f.src_shift[1] = srcfmt->Gshift;
    f.src_shift[2] = srcfmt->Bshift;
    f.src_shift[3] = ashift;
    f.lane[0] = psimd_rows_lane(dstfmt->Rshift);
    f.lane[1] = psimd_rows_lane(dstfmt->Gshift);
    f.lane[2] = psimd_rows_lane(dstfmt->Bshift);
    f.mod[0] = info->r;
    f.mod[1] = info->g;
    f.mod[2] = info->b;
    f.mod[3] = (flags & SDL_COPY_MODULATE_ALPHA) ? info->a : 0xFF;
    f.fill = fill;

    if (scale) {
        incy = (Uint32)(((Uint64)info->src_h << 16) / info->dst_h);
        incx = (Uint32)(((Uint64)info->src_w << 16) / info->dst_w);
        posy = incy / 2;
    }
    for (y = 0; y < info->dst_h; ++y, dst += info->dst_pitch, posy += incy) {
        const Uint32 *row = (const Uint32 *)(info->src + (size_t)(scale ? (posy >> 16) : (Uint32)y) * info->src_pitch);
        Uint32 posx = incx / 2;
        int n;

        for (x = 0; x < info->dst_w; x += n) {
            const Uint32 *src = row;
            Uint32 *d = (Uint32 *)dst + x;

            if (collect) {
                /* The pixels one behind the other and with an alpha, as the loops want them */
                psimd_u32 *b = (psimd_u32 *)buffer;
                n = SDL_min(info->dst_w - x, (int)(sizeof(buffer) / 4));
                if (scale) {
                    for (i = 0; i < n; ++i, posx += incx) {
                        b[i] = row[posx >> 16] | opaque;
                    }
                } else {
                    for (i = 0; i < n; ++i) {
                        b[i] = row[x + i] | opaque;
                    }
                }
                src = b;
            } else {
                n = info->dst_w;
            }

            if (flags & SDL_COPY_MODULATE_COLOR) {
                psimd_rows_modulate(k, d, src, n, 1, &f);
            } else if (flags & SDL_COPY_MODULATE_ALPHA) {
                psimd_rows_modulate(k, d, src, n, 0, &f);
            } else if (flags & SDL_COPY_ADD) {
#define ROWS(order) psimd_rows_add(k, d, src, n, order, ashift, amask, fill)
                FOR_THIS_ORDER(order, ROWS)
#undef ROWS
            } else {
#define ROWS(order) psimd_rows_blend(k, d, src, n, order, ashift, amask, fill, 1)
                FOR_THIS_ORDER(order, ROWS)
#undef ROWS
            }
        }
    }
}

static void Blit1to1KeyPSIMD(SDL_BlitInfo *info)
{
    SDL_PSIMD_CONSTANTS(k);
    int height = info->dst_h;
    const Uint8 *src = info->src;
    Uint8 *dst = info->dst;

    for (; height > 0; --height, src += info->src_pitch, dst += info->dst_pitch) {
        psimd_rows_key8(k, dst, src, info->dst_w, info->colorkey);
    }
}

/* SDL_blit_auto.c has functions for these; other formats go through SDL_Blit_Slow() */
static int HasGeneratedBlit(Uint32 format)
{
    switch (format) {
    case SDL_PIXELFORMAT_RGB888:
    case SDL_PIXELFORMAT_BGR888:
    case SDL_PIXELFORMAT_ARGB8888:
    case SDL_PIXELFORMAT_RGBA8888:
    case SDL_PIXELFORMAT_ABGR8888:
    case SDL_PIXELFORMAT_BGRA8888:
        return 1;
    default:
        return 0;
    }
}

static int Is8888(const SDL_PixelFormat *fmt)
{
    return !SDL_ISPIXELFORMAT_FOURCC(fmt->format) && SDL_PIXELLAYOUT(fmt->format) == SDL_PACKEDLAYOUT_8888 && fmt->BytesPerPixel == 4;
}

SDL_BlitFunc SDL_CalculateBlitPSIMD(SDL_Surface *surface)
{
    const SDL_BlitInfo *info = &surface->map->info;
    const SDL_PixelFormat *srcfmt = info->src_fmt, *dstfmt = info->dst_fmt;
    const int flags = info->flags & ~SDL_COPY_RLE_MASK;

    if (srcfmt->format == SDL_PIXELFORMAT_INDEX8 && dstfmt->format == SDL_PIXELFORMAT_INDEX8) {
        if (flags == SDL_COPY_COLORKEY && !info->table && info->colorkey <= 0xFF) {
            return Blit1to1KeyPSIMD;
        }
        return NULL;
    }

    if (!Is8888(srcfmt) || !Is8888(dstfmt)) {
        return NULL;
    }

    if (flags == 0) {
        return Blit8888to8888PSIMD;
    }
    if (flags == SDL_COPY_BLEND && srcfmt->Amask) {
        return Blit8888to8888PixelAlphaPSIMD;
    }
    if (flags == (SDL_COPY_BLEND | SDL_COPY_MODULATE_ALPHA) && !srcfmt->Amask) {
        return Blit8888to8888SurfaceAlphaPSIMD;
    }

    if (HasGeneratedBlit(srcfmt->format) && HasGeneratedBlit(dstfmt->format)) {
        switch (flags) {
        case SDL_COPY_BLEND | SDL_COPY_NEAREST:
        case SDL_COPY_BLEND | SDL_COPY_MODULATE_COLOR:
        case SDL_COPY_BLEND | SDL_COPY_MODULATE_COLOR | SDL_COPY_NEAREST:
        case SDL_COPY_BLEND | SDL_COPY_MODULATE_COLOR | SDL_COPY_MODULATE_ALPHA:
        case SDL_COPY_BLEND | SDL_COPY_MODULATE_COLOR | SDL_COPY_MODULATE_ALPHA | SDL_COPY_NEAREST:
        case SDL_COPY_BLEND | SDL_COPY_MODULATE_ALPHA:
        case SDL_COPY_BLEND | SDL_COPY_MODULATE_ALPHA | SDL_COPY_NEAREST:
        case SDL_COPY_ADD:
        case SDL_COPY_ADD | SDL_COPY_NEAREST:
            return Blit8888to8888GeneralPSIMD;
        default:
            break; /* Modulated ADD gained only 6 % */
        }
    }
    return NULL;
}

#endif /* SDL_PSEUDO_SIMD */

/* vi: set ts=4 sw=4 expandtab: */
