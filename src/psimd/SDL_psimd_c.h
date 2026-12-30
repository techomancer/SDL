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

#ifndef SDL_psimd_c_h_
#define SDL_psimd_c_h_

/* mips-pseudo-simd for SDL: four 16-bit or eight 8-bit numbers in one
   64-bit register, for processors without SIMD instructions. SDL uses only the
   inline functions of the header, so nothing of the library has to be linked.
   Include this file only #ifdef SDL_PSEUDO_SIMD. */

#include "pseudo_simd.h"

/* The masks of the operations. The pointer is volatile so that the compiler
   loads them, instead of building each one with three to six instructions. */
static const psimd_k SDL_psimd_values = PSIMD_VALUES;
static const psimd_k *volatile SDL_psimd_constants = &SDL_psimd_values;

#define SDL_PSIMD_CONSTANTS(k) const psimd_k k##_values = *SDL_psimd_constants, *const k = &k##_values

#endif /* SDL_psimd_c_h_ */
