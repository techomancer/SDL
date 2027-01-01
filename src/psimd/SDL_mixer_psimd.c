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

Uint32 SDL_MixAudioS16PSIMD(Uint8 *dst, const Uint8 *src, Uint32 samples, SDL_bool swap)
{
    SDL_PSIMD_CONSTANTS(k);
    Uint32 i;

    if (swap) {
        for (i = 0; i + 4 <= samples; i += 4, dst += 8, src += 8) {
            const psimd_t a = psimd_swap_bytes16(k, PSIMD_LOAD_ANY(dst)), b = psimd_swap_bytes16(k, PSIMD_LOAD_ANY(src));
            PSIMD_STORE_ANY(dst, psimd_swap_bytes16(k, psimd_add_sat(k, a, b)));
        }
    } else if ((((size_t)dst | (size_t)src) & 7) == 0) {
        for (i = 0; i + 4 <= samples; i += 4, dst += 8, src += 8) {
            PSIMD_STORE(dst, psimd_add_sat(k, PSIMD_LOAD(dst), PSIMD_LOAD(src)));
        }
    } else {
        for (i = 0; i + 4 <= samples; i += 4, dst += 8, src += 8) {
            PSIMD_STORE_ANY(dst, psimd_add_sat(k, PSIMD_LOAD_ANY(dst), PSIMD_LOAD_ANY(src)));
        }
    }
    return i;
}

#endif /* SDL_PSEUDO_SIMD */

/* vi: set ts=4 sw=4 expandtab: */
