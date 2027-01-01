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

#ifndef SDL_psimd_h_
#define SDL_psimd_h_

/* Loops for processors with 64-bit registers and without SIMD instructions
   (MIPS III and IV with the N32 or 64 ABI). They calculate several channels or
   samples side by side in one register.

   SDL_PSEUDO_SIMD in SDL_config.h switches them on. The files of this directory
   need the highest optimization, irix/Makefile has the options. All functions
   leave to the C code what they have no loop for.

   Results are those of the C code, with one exception: blending with alpha
   divides by 255 and rounds down, as SDL3 does. The functions of SDL_blit_A.c
   that divide by 256 or round towards zero can differ by 1 in a channel. */

#ifdef SDL_PSEUDO_SIMD

#include "SDL_surface.h"
#include "../video/SDL_blit.h"

/* A function for the formats and flags in surface->map->info, or NULL */
extern SDL_BlitFunc SDL_CalculateBlitPSIMD(SDL_Surface *surface);

/* One row of SDL_SoftStretchLinear().
   row0, row1: rows of the source, frac: how far the result is between them, 0 to 127
   left, middle, right: pixels before the first column, between columns, behind the last pair
   pos, step: column of the source for the middle, a number with 16 bits behind the point */
extern void SDL_StretchRowPSIMD(Uint32 *dst, const Uint32 *row0, const Uint32 *row1, int frac,
                                int left, int middle, int right, int src_w, Uint32 pos, Uint32 step);

/* YV12, IYUV, NV12 and NV21 to the 8888 formats. Converts all rows, but only the
   columns that make whole groups of eight, and returns their number. */
extern int SDL_ConvertYUVtoRGB_PSIMD(int width, int height, Uint32 src_format, Uint32 dst_format,
                                     const Uint8 *y, const Uint8 *u, const Uint8 *v, Uint32 y_stride, Uint32 uv_stride,
                                     Uint8 *rgb, Uint32 rgb_stride, int yuv_type);

/* SDL_BlendFillRect() after clipping; r, g and b are already multiplied by a */
extern SDL_bool SDL_CanBlendFillRectPSIMD(const SDL_Surface *dst, SDL_BlendMode blendMode);
extern int SDL_BlendFillRectPSIMD(SDL_Surface *dst, const SDL_Rect *rect,
                                  SDL_BlendMode blendMode, Uint8 r, Uint8 g, Uint8 b, Uint8 a);

/* Mixes 16-bit samples at full volume, four at a time. Returns how many are done. */
extern Uint32 SDL_MixAudioS16PSIMD(Uint8 *dst, const Uint8 *src, Uint32 samples, SDL_bool swap);

#endif /* SDL_PSEUDO_SIMD */

#endif /* SDL_psimd_h_ */
