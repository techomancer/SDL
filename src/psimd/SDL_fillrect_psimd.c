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

#include "SDL_psimd.h"
#include "SDL_psimd_c.h"
#include "SDL_psimd_rows.h"

SDL_bool SDL_CanBlendFillRectPSIMD(const SDL_Surface *dst, SDL_BlendMode blendMode)
{
    return (dst->format->BytesPerPixel == 4 && !SDL_ISPIXELFORMAT_FOURCC(dst->format->format) &&
            SDL_PIXELLAYOUT(dst->format->format) == SDL_PACKEDLAYOUT_8888 &&
            (blendMode == SDL_BLENDMODE_BLEND || blendMode == SDL_BLENDMODE_ADD)) ? SDL_TRUE : SDL_FALSE;
}

int SDL_BlendFillRectPSIMD(SDL_Surface *dst, const SDL_Rect *rect,
                           SDL_BlendMode blendMode, Uint8 r, Uint8 g, Uint8 b, Uint8 a)
{
    SDL_PSIMD_CONSTANTS(k);
    const SDL_PixelFormat *fmt = dst->format;
    const psimd_t rgb = (Uint32)r << fmt->Rshift | (Uint32)g << fmt->Gshift | (Uint32)b << fmt->Bshift;
    const psimd_t color = rgb | (fmt->Amask ? (Uint32)a << fmt->Ashift : 0);
    const psimd_t keep = fmt->Rmask | fmt->Gmask | fmt->Bmask | fmt->Amask;
    Uint8 *pixels = (Uint8 *)dst->pixels + rect->y * dst->pitch + rect->x * 4;
    int height = rect->h;

    for (; height > 0; --height, pixels += dst->pitch) {
        if (blendMode == SDL_BLENDMODE_BLEND) {
            psimd_rows_fill_blend(k, (psimd_u32 *)pixels, rect->w, 0xFF - a, PSIMD_TWO(color), PSIMD_TWO(keep));
        } else {
            psimd_rows_fill_add(k, (psimd_u32 *)pixels, rect->w, PSIMD_TWO(rgb));
        }
    }
    return 0;
}

#endif /* SDL_PSEUDO_SIMD */

/* vi: set ts=4 sw=4 expandtab: */
