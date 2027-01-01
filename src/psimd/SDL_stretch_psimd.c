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

void SDL_StretchRowPSIMD(Uint32 *dst, const Uint32 *row0, const Uint32 *row1, int frac,
                         int left, int middle, int right, int src_w, Uint32 pos, Uint32 step)
{
    SDL_PSIMD_CONSTANTS(k);
    psimd_rows_linear(k, (psimd_u32 *)dst, (const psimd_u32 *)row0, (const psimd_u32 *)row1, frac, left, middle, right, src_w, pos, step);
}

#endif /* SDL_PSEUDO_SIMD */

/* vi: set ts=4 sw=4 expandtab: */
