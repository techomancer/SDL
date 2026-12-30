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

#if defined(SDL_PSEUDO_SIMD) && SDL_HAVE_YUV

#include "SDL_pixels.h"
#include "../video/yuv2rgb/yuv_rgb.h"
#include "../video/yuv2rgb/yuv_rgb_internal.h"
#include "SDL_psimd.h"
#include "SDL_psimd_c.h"
#include "SDL_psimd_rows.h"

int SDL_ConvertYUVtoRGB_PSIMD(int width, int height, Uint32 src_format, Uint32 dst_format,
                              const Uint8 *y, const Uint8 *u, const Uint8 *v, Uint32 y_stride, Uint32 uv_stride,
                              Uint8 *rgb, Uint32 rgb_stride, int yuv_type)
{
    SDL_PSIMD_CONSTANTS(k);
    const YUV2RGBParam *const param = &YUV2RGB[yuv_type];
    const int n = width & ~7;
    psimd_rows_yuv f;
    int uv_step, order, row;

    switch (src_format) {
    case SDL_PIXELFORMAT_YV12:
    case SDL_PIXELFORMAT_IYUV:
        uv_step = 1;
        break;
    case SDL_PIXELFORMAT_NV12:
    case SDL_PIXELFORMAT_NV21:
        uv_step = 2;
        break;
    default:
        return 0;
    }

    switch (dst_format) {
    case SDL_PIXELFORMAT_RGB888:
    case SDL_PIXELFORMAT_ARGB8888:
        order = PSIMD_YUV_ARGB;
        break;
    case SDL_PIXELFORMAT_BGR888:
    case SDL_PIXELFORMAT_ABGR8888:
        order = PSIMD_YUV_ABGR;
        break;
    case SDL_PIXELFORMAT_RGBX8888:
    case SDL_PIXELFORMAT_RGBA8888:
        order = PSIMD_YUV_RGBA;
        break;
    case SDL_PIXELFORMAT_BGRX8888:
    case SDL_PIXELFORMAT_BGRA8888:
        order = PSIMD_YUV_BGRA;
        break;
    default:
        return 0;
    }

    f.y_shift = param->y_shift;
    f.y_factor = param->y_factor;
    f.v_r = param->v_r_factor;
    f.u_g = param->u_g_factor;
    f.v_g = param->v_g_factor;
    f.u_b = param->u_b_factor;

    for (row = 0; row < height; row += 2) {
        psimd_u32 *dst0 = (psimd_u32 *)rgb;
        psimd_u32 *dst1 = NULL;
        const Uint8 *y1 = NULL;

        if (row + 1 < height) {
            dst1 = (psimd_u32 *)(rgb + rgb_stride);
            y1 = y + y_stride;
        }

        /* A loop of its own for every format, because the order is a constant inside it */
        switch (order) {
        case PSIMD_YUV_ARGB:
            psimd_rows_yuv420(k, dst0, dst1, y, y1, u, v, uv_step, n, &f, PSIMD_YUV_ARGB);
            break;
        case PSIMD_YUV_ABGR:
            psimd_rows_yuv420(k, dst0, dst1, y, y1, u, v, uv_step, n, &f, PSIMD_YUV_ABGR);
            break;
        case PSIMD_YUV_RGBA:
            psimd_rows_yuv420(k, dst0, dst1, y, y1, u, v, uv_step, n, &f, PSIMD_YUV_RGBA);
            break;
        default:
            psimd_rows_yuv420(k, dst0, dst1, y, y1, u, v, uv_step, n, &f, PSIMD_YUV_BGRA);
            break;
        }

        y += 2 * y_stride;
        u += uv_stride;
        v += uv_stride;
        rgb += 2 * rgb_stride;
    }
    return n;
}

#endif /* SDL_PSEUDO_SIMD && SDL_HAVE_YUV */

/* vi: set ts=4 sw=4 expandtab: */
