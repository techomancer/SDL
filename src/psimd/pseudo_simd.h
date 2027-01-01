/* SPDX-License-Identifier: MIT

   Copyright (c) 2026 Milan Malich

   Permission is hereby granted, free of charge, to any person obtaining a copy
   of this software and associated documentation files (the "Software"), to deal
   in the Software without restriction, including without limitation the rights
   to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
   copies of the Software, and to permit persons to whom the Software is
   furnished to do so, subject to the following conditions:

   The above copyright notice and this permission notice shall be included in all
   copies or substantial portions of the Software.

   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
   IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
   FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
   AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
   LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
   OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
   SOFTWARE.  */
/* pseudo_simd.h -- several small numbers in one 64-bit register, for MIPS
   processors without integer SIMD (R4000, R5000, R10000; N32 and 64 ABI).

   Plain C: the operations are inline functions on `unsigned long long`.
   doc/pseudo-simd.md explains them, with a picture of the register for each
   step; the comments here only say what each function needs and gives, and
   show one example.

   Two ways to hold four 16-bit numbers ("lanes"; lane 0 is the lowest):

     sum form       the register is a3 * 2^48 + a2 * 2^32 + a1 * 2^16 + a0,
                    each a from -32768 to 32767.  For + - << and multiplying.
     separate form  every lane is a number of its own, 0 to 65535.  For
                    >> & comparing, rearranging and storing.

   `s + bias` turns the sum form into the separate form (each lane then holds
   a + 32768), `u - bias` goes back.  If no number is negative, both forms and
   the bits in memory are the same.

   How to read the comments: a register is written as four groups of four
   hexadecimal digits, lane 3 first.  One group is one number.  Unless a
   comment says otherwise the example holds -7, 300, -1, 5:

     sum form              fff9 012b ffff 0005     012b is 299: the -1 beside it
                                                   has borrowed 1 from the 300
     + bias, separate      7ff9 812c 7fff 8005     every number + 8000
     ^ bias, in memory     fff9 012c ffff 0005     two's complement, as four `short`

   Every function that needs constants takes them from a `psimd_k` that the
   calling function copies once from a table the compiler cannot see through:

     const psimd_k kk = *psimd_constants, *k = &kk;

   GCC then loads each constant it needs once, before the loop, instead of
   building it from three to six instructions.  */
#ifndef PSEUDO_SIMD_H
#define PSEUDO_SIMD_H

#include <stddef.h>
#include "version.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The register.  Never `long`: that has only 32 bits in the N32 ABI.  */
typedef unsigned long long psimd_t;

/* The multiplication copies x into every lane: x * 2^48 + x * 2^32 + ...
   Both are calculated by the compiler if x is a constant.  */
#define PSIMD_ALL4(x) ((psimd_t) (x) * 0x0001000100010001ULL)   /* the same number in four lanes */
#define PSIMD_ALL8(x) ((psimd_t) (x) * 0x0101010101010101ULL)   /* the same byte in eight lanes */

/* O32 has 32-bit registers: everything here still gives the right result
   there, but slowly.  The complete routines use their plain loops then.
   _MIPS_SIM is 1 for O32, 2 for N32 and 3 for the 64 ABI.  */
#if defined(_MIPS_SIM) && _MIPS_SIM == 1
#define PSIMD_FAST 0
#else
#define PSIMD_FAST 1
#endif

/* Byte order: the first `short` in memory is in lane 3 on an SGI and in
   lane 0 on a PC.  The test program checks this macro at run time.  */
#if defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#define PSIMD_BIG_ENDIAN 0
#elif defined(__sgi) || defined(_MIPSEB) || defined(__MIPSEB__) || \
  (defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
#define PSIMD_BIG_ENDIAN 1
#else
#define PSIMD_BIG_ENDIAN 0
#endif

#ifdef __GNUC__
/* always_inline: a call would cost more than most of these functions.  */
#define PSIMD_INLINE static __inline__ __attribute__((always_inline, unused))
/* Hides from GCC where a value came from, at no cost: an empty piece of
   assembler that claims to change x.  Without it GCC knows that a comparison
   gives 0 or 1 and turns `x += -carry & line` back into a jump.  */
#define PSIMD_HIDE(x) __asm__ ("" : "+r" (x))
#else
#define PSIMD_INLINE static __inline
#define PSIMD_HIDE(x)
#endif

/* ---- constants ---------------------------------------------------------- */

/* The masks of all operations.  In a disassembly these numbers are what
   gives pseudo-SIMD code away; the instructions are ordinary ones.  */
typedef struct {
  psimd_t bias;       /* 0x8000 in each lane: changes between the two forms */
  psimd_t one;        /* 1 in each lane: keeps one yes or no per lane */
  psimd_t low;        /* 0x00FF in each lane: the lower byte */
  psimd_t high;       /* 0xFF00 in each lane: the upper byte */
  psimd_t even;       /* lanes 2 and 0: 0x0000FFFF0000FFFF */
  psimd_t odd;        /* lanes 3 and 1: 0xFFFF0000FFFF0000 */
  psimd_t lower;      /* the lower half: 0x00000000FFFFFFFF */
  psimd_t k7f00;      /* 0x7F00 in each lane: + 256 gives 0x8000, see psimd_limit */
  psimd_t k7fff;      /* 0x7FFF in each lane: all bits but the upper one */
  psimd_t k0100;      /* 0x0100 in each lane: bit 8, "above 255" up to 511 */
  psimd_t l7;         /* 0x7F in each byte: all bits but the upper one */
  psimd_t h1;         /* 0x80 in each byte: the upper bit */
  psimd_t one8;       /* 0x01 in each byte: turns 7f into 80, see psimd_full8 */
} psimd_k;

/* The numbers of the table, in the order of the structure.  A program with
   constants of its own puts a psimd_k first in its table and its own numbers
   behind it; one register then reaches them all:

     typedef struct { psimd_k k; psimd_t mine[2]; } table;
     static const table values = { PSIMD_VALUES, { PSIMD_ALL4 (64), PSIMD_ALL4 (1000) } };
     static const table *volatile constants = &values;        volatile, as below
     ...
     const psimd_k *k = &constants->k;               for the functions here
     x += ((const table *) k)->mine[0];              the same register

   Such a program needs nothing of pseudo_simd.c.  */
#define PSIMD_VALUES { \
  PSIMD_ALL4(0x8000), PSIMD_ALL4(1), PSIMD_ALL4(0x00FF), PSIMD_ALL4(0xFF00), \
  0x0000FFFF0000FFFFULL, 0xFFFF0000FFFF0000ULL, 0x00000000FFFFFFFFULL, \
  PSIMD_ALL4(0x7F00), PSIMD_ALL4(0x7FFF), PSIMD_ALL4(0x0100), \
  PSIMD_ALL8(0x7F), PSIMD_ALL8(0x80), PSIMD_ALL8(0x01) }

extern const psimd_k psimd_values;
/* Read this pointer once per function and copy what it points to (see the
   top of this file).  It is volatile so that the compiler cannot know which
   table it gets.  */
extern const psimd_k *volatile psimd_constants;

/* ---- memory ------------------------------------------------------------- */

/* PSIMD_LOAD and PSIMD_STORE need an address that is a multiple of 8 (of 4
   for the 32-bit ones); anything else ends with SIGBUS on MIPS.  The _ANY
   forms take every address and cost two instructions instead of one (ldl and
   ldr, sdl and sdr).
   The types may alias anything, so no -fno-strict-aliasing is needed with
   GCC.  MIPSpro needs -OPT:alias=any.  */
#ifdef __GNUC__
typedef psimd_t __attribute__((may_alias)) psimd_word;
typedef unsigned int __attribute__((may_alias)) psimd_word32;
/* A packed structure has no alignment of its own: that is how the compiler
   learns that the address can be anything.  */
typedef struct { psimd_t v; } __attribute__((packed, may_alias)) psimd_packed;
typedef struct { unsigned int v; } __attribute__((packed, may_alias)) psimd_packed32;
#else
typedef psimd_t psimd_word;
typedef unsigned int psimd_word32;
#pragma pack(1)
typedef struct { psimd_t v; } psimd_packed;
typedef struct { unsigned int v; } psimd_packed32;
#pragma pack(0)
#endif
#define PSIMD_LOAD(p) (*(const psimd_word *) (p))               /* 8 bytes: four short or eight pixels */
#define PSIMD_STORE(p, x) (*(psimd_word *) (p) = (x))
#define PSIMD_LOAD32(p) (*(const psimd_word32 *) (p))           /* 4 bytes, for psimd_bytes_to_lanes */
#define PSIMD_STORE32(p, x) (*(psimd_word32 *) (p) = (x))
#define PSIMD_LOAD_ANY(p) (((const psimd_packed *) (p))->v)     /* 8 bytes from any address */
#define PSIMD_STORE_ANY(p, x) (((psimd_packed *) (p))->v = (x))
#define PSIMD_LOAD32_ANY(p) (((const psimd_packed32 *) (p))->v) /* 4 bytes from any address */
#define PSIMD_STORE32_ANY(p, x) (((psimd_packed32 *) (p))->v = (x))

/* 8 bytes from any address with the first one at the upper end, on both
   byte orders: what a reader of bits wants, because the bits of a file are
   numbered from the upper end of its first byte.  On an SGI this is
   PSIMD_LOAD_ANY.  The bytes 12 34 56 78 9a bc de f0 give
   0x123456789abcdef0.  */
PSIMD_INLINE psimd_t psimd_load_first_up(const void *p)
{
#if PSIMD_BIG_ENDIAN
  return PSIMD_LOAD_ANY(p);
#elif defined(__GNUC__)
  return __builtin_bswap64(PSIMD_LOAD_ANY(p));
#else
  const unsigned char *b = (const unsigned char *) p;
  psimd_t x = 0;
  int i;
  for (i = 0; i < 8; i++) x = x << 8 | b[i];
  return x;
#endif
}

/* Says that the 32 bytes around p will be written soon.  An R10000 then
   fetches that line of the cache while it goes on with other work; a store
   to a line that is not there makes everything behind it wait for about a
   hundred cycles, because the rest of the line has to come from memory
   first.  It is one instruction, `pref`, which came with MIPS IV.  There
   are two ways to give it:

     PSIMD_WILL_WRITE (p)   the instruction itself, in the middle of the
                            code.  Only GCC with -march=mips4 has it; with
                            -march=mips3 or another compiler this is nothing.
     psimd_will_write (p)   a routine of the library that is nothing but the
                            instruction (src/will_write.s, in assembler).
                            For programs built for MIPS III, and for MIPSpro.
                            Call it only where psimd_prefetch_helps () is 1:
                            an R4000 or R4400 does not know `pref` and stops
                            the program at it.

   psimd_prefetch_helps () is 1 on an R10000, R12000, R14000 or R16000.  An
   R5000 treats `pref` as a `nop`, so a call would only cost time there, and
   the answer is 0; it is 0 on a PC too.  The first call asks IRIX for the
   processor, the later ones remember the answer.

     int ahead = psimd_prefetch_helps ();        once, before the loop
     ...
     if (ahead) psimd_will_write (row + 64);     inside it

   Give them out one at a time, between other work, and early enough for
   the line to arrive.  An R10000 has only a few lines under way at once,
   and a `pref` that cannot start its line does nothing.  In a JPEG decoder
   that draws blocks of 16x16 pixels, sixteen of them spread over the work
   on one block, each for a row of the next block, took 20 % off with the
   instruction in the code (GCC), and 15 % as calls of the routine (MIPSpro,
   129 -> 109 ns per pixel).  Thirty-two in a row at the start of each block
   took 2 % off.  */
#ifdef __GNUC__
#define PSIMD_WILL_WRITE(p) __builtin_prefetch((p), 1)
#else
#define PSIMD_WILL_WRITE(p) ((void) 0)
#endif
void psimd_will_write(const void *p);
int psimd_prefetch_helps(void);

/* ---- four numbers in and out -------------------------------------------- */

/* Four variables to the sum form; x0 goes to lane 0.
   psimd_set4 (5, -1, 300, -7) gives the example, fff9 012b ffff 0005.
   Every cast goes through long long, so that a negative int gets its sign in
   all 64 bits: that is what borrows from the lanes above.  */
PSIMD_INLINE psimd_t psimd_set4(int x0, int x1, int x2, int x3)
{
  psimd_t s = (psimd_t) (long long) x3;         /* x3 */
  s = (s << 16) + (psimd_t) (long long) x2;     /* x3 * 2^16 + x2 */
  s = (s << 16) + (psimd_t) (long long) x1;     /* x3 * 2^32 + x2 * 2^16 + x1 */
  return (s << 16) + (psimd_t) (long long) x0;  /* x3 * 2^48 + x2 * 2^32 + x1 * 2^16 + x0 */
}

/* The same number in all lanes, sum form.  -2 gives fffd fffd fffd fffe:
   only lane 0 has nobody below it that borrows.  */
PSIMD_INLINE psimd_t psimd_same4(int x)
{ return PSIMD_ALL4(1) * (psimd_t) (long long) x; }

/* start, start + step, start + 2 * step, start + 3 * step from lane 0 up.
   10 and 3 give 0013 0010 000d 000a: 19, 16, 13, 10.  The first product
   has the start in every lane, the second one 3, 2, 1, 0 steps.  */
PSIMD_INLINE psimd_t psimd_ramp4(int start, int step)
{ return PSIMD_ALL4(1) * (psimd_t) (long long) start + 0x0003000200010000ULL * (psimd_t) (long long) step; }

/* Lane i of the sum form.  The bias makes the lanes separate, the shift and
   the mask take one of them, and 32768 is the bias of that one lane.
   Lane 2 of the example: 812c - 8000 = 012c, 300.  */
PSIMD_INLINE int psimd_get4(psimd_t s, int i)
{ return (int) ((s + PSIMD_ALL4(0x8000)) >> (16 * i) & 0xFFFF) - 32768; }

/* Lane i of the separate form, 0 to 65535.  */
PSIMD_INLINE unsigned int psimd_lane4(psimd_t u, int i)
{ return (unsigned int) (u >> (16 * i) & 0xFFFF); }

/* Four `short` as loaded from memory -> sum form, and back.
   ^ bias flips the upper bit of every lane.  That adds 8000 to a number in
   two's complement, and nothing is carried into the next lane:

     in memory    fff9 012c ffff 0005
     ^ bias       7ff9 812c 7fff 8005    separate form
     - bias       fff9 012b ffff 0005    sum form  */
PSIMD_INLINE psimd_t psimd_from_memory(const psimd_k *k, psimd_t x)
{ return (x ^ k->bias) - k->bias; }
PSIMD_INLINE psimd_t psimd_to_memory(const psimd_k *k, psimd_t s)
{ return (s + k->bias) ^ k->bias; }

/* ---- 16-bit lanes: arithmetic ------------------------------------------- */

/* Add, subtract, shift left, multiply all four by one number: a + b, a - b,
   a << n, psimd_mul (a, f).  Sum form in and out; the results have to fit
   into -32768..32767 when the lanes are next taken apart.

   One multiplication is enough because the register is a sum, and a sum is
   multiplied term by term: (a3 * 2^48 + ...) * f = a3 * f * 2^48 + ...
   The example times -3: 0014 fc7c 0002 fff1, that is 21, -900, 3, -15.  */
PSIMD_INLINE psimd_t psimd_mul(psimd_t s, int f)
{ return s * (psimd_t) (long long) f; }

/* Shift right by n (1 to 15), rounding down like >> on an int.  Sum form.
   With n = 4:

     + bias                7ff9 812c 7fff 8005
     >> 4                  07ff 9812 c7ff f800    the first digit of each lane came from
                                                  the lane above
     & (ffff >> 4) each    07ff 0812 07ff 0800    without it; each lane is result + 0800
     - (8000 >> 4) each    ffff 0011 ffff 0000    -1, 18, -1, 0 in sum form  */
PSIMD_INLINE psimd_t psimd_shr(const psimd_k *k, psimd_t s, int n)
{ return (((s + k->bias) >> n) & PSIMD_ALL4(0xFFFF >> n)) - PSIMD_ALL4(0x8000 >> n); }

/* Negative numbers become 0.  Sum form in; the result is both forms.  */
PSIMD_INLINE psimd_t psimd_positive(const psimd_k *k, psimd_t s)
{
  psimd_t f = s + k->bias,              /* 7ff9 812c 7fff 8005  8000 and more: not negative */
          t = f & k->bias;              /* 0000 8000 0000 8000  that bit alone */
  return f & (t - (t >> 15));           /* 0000 7fff 0000 7fff  8000 - 1 = 7fff: the mask */
}                                       /* 0000 012c 0000 0005  0, 300, 0, 5: the mask took the bias too */

/* Limit to 0..255.  Sum form in, any number.  */
PSIMD_INLINE psimd_t psimd_limit(const psimd_k *k, psimd_t s)
{
  psimd_t f = s + k->bias, t = f & k->bias;
  f &= t - (t >> 15);                   /* 0000 012c 0000 0005  as in psimd_positive: 0, 300, 0, 5 */
  t = (f + k->k7f00) & k->bias;         /* 0000 8000 0000 0000  7f00 + 100 = 8000: set from 256 up */
  return (f | (t - (t >> 15)))          /* 0000 7fff 0000 0005  all lower bits set where it is too large */
         & k->low;                      /* 0000 00ff 0000 0005  0, 255, 0, 5 */
}

/* The same for numbers that are never above 511; one instruction less.
   Up to 511 "above 255" is the same as "bit 8 is set", so that no addition
   is needed to find out.  */
PSIMD_INLINE psimd_t psimd_limit511(const psimd_k *k, psimd_t s)
{
  psimd_t f = s + k->bias, t = f & k->bias;
  f &= t - (t >> 15);                   /* 0000 012c 0000 0005  as in psimd_positive */
  t = f & k->k0100;                     /* 0000 0100 0000 0000  bit 8 alone */
  return (f | (t - (t >> 8)))           /* 0000 01ff 0000 0005  0100 - 1 = 00ff set where it is too large */
         & k->low;                      /* 0000 00ff 0000 0005  0, 255, 0, 5 */
}

/* Not 0 if any of the four numbers is below 0 or above 255.  Sum form.
   Test with it first and limit only then: in most data hardly any number
   needs it.  A number above 255 has a bit set in its upper byte, and so has
   a negative one.  A borrow cannot raise a false alarm, because only a
   negative number borrows.  Several registers can be tested at once with
   psimd_outside255 (k, a | b | c).  */
PSIMD_INLINE psimd_t psimd_outside255(const psimd_k *k, psimd_t s)
{ return s & k->high; }

/* Larger and smaller of a and b.  Sum form; a - b has to fit into a lane.
   P = "a - b where that is positive, otherwise 0", made as in psimd_positive.
   b + P is a where a is larger, and b otherwise; a - P is the other one.  */
PSIMD_INLINE psimd_t psimd_max(const psimd_k *k, psimd_t a, psimd_t b)
{
  psimd_t f = a - b + k->bias, t = f & k->bias;
  return b + (f & (t - (t >> 15)));     /* b + P */
}
PSIMD_INLINE psimd_t psimd_min(const psimd_k *k, psimd_t a, psimd_t b)
{
  psimd_t f = a - b + k->bias, t = f & k->bias;
  return a - (f & (t - (t >> 15)));     /* a - P */
}

/* Absolute value.  Sum form in, separate form out (-32768 gives 32768).  */
PSIMD_INLINE psimd_t psimd_abs(const psimd_k *k, psimd_t s)
{
  psimd_t u = k->k7fff - s,             /* 8006 7ed3 8000 7ffa  32767 - a, separate: 8000 and more if a < 0 */
          n = (u >> 15) & k->one;       /* 0001 0000 0001 0000  1 where a is negative */
  /* k7fff + n is 7fff or 8000.  Not negative: u ^ 7fff = 32767 - u = a.
     Negative: u ^ 8000 = u - 32768 = -a - 1, and + n makes it -a.  */
  return (u ^ (k->k7fff + n)) + n;      /* 0007 012c 0001 0005  7, 300, 1, 5 */
}

/* s * c / 256, rounded down, exact.  Sum form in and out.  c is a constant
   between -32767 and 32767; |s * c / 256| has to stay below 32768.  GCC
   replaces the two multiplications by shifts and additions for some
   constants and takes two `dmult` for others (for 362 with -mtune=r5000).
   psimd_fraction below never does: s + psimd_fraction (k, s, 106) took 75
   ns for four numbers on an R10000, this function with 362 took 110.  With
   MIPSpro the two were level (95 and 96 ns).  Halve an even constant
   yourself if 128 will do as the divisor: that saves two instructions.

   The products are longer than 16 bits, so the four lanes go to two
   registers, where each one has 32 bits of room.  A field then holds
   (a + 32768) * c = a * c + 32768 * c.  After >> 8 exactly one bias, 32768,
   should be left, so the field has to be a * c + 32768 * 256.  `unbias` is
   the difference, 32768 * 256 - 32768 * c, for both fields.  */
PSIMD_INLINE psimd_t psimd_scale(const psimd_k *k, psimd_t s, int c)
{                                                       /* the example with c = 362: */
  const psimd_t unbias = (psimd_t) (long long) ((1 << 23) - c * 32768) * 0x0000000100000001ULL;
  psimd_t u = s + k->bias,                              /* 7ff9 812c 7fff 8005 */
          e = u & k->even,                              /* 0000 812c 0000 8005  lanes 2 and 0 */
          o = (u >> 16) & k->even;                      /* 0000 7ff9 0000 7fff  lanes 3 and 1 */
  e = e * (psimd_t) (long long) c + unbias;             /* 0081a838 00800712    two products */
  o = o * (psimd_t) (long long) c + unbias;             /* 007ff61a 007ffe96    the other two */
  /* The middle 16 bits of each field are the result + 8000.  Those of e move
     down into lanes 2 and 0, those of o up into lanes 3 and 1.  */
  return (((e >> 8) & k->even) | ((o << 8) & k->odd))   /* 7ff6 81a8 7ffe 8007 */
         - k->bias;                                     /* fff6 01a7 fffe 0007  -10, 424, -2, 7 */
}

/* The same with two factors: lanes 3 and 1 times c31 / 256, lanes 2 and 0
   times c20 / 256.  It costs nothing extra, because the two pairs of lanes
   are multiplied one after the other anyway.  In stereo sound one pair is
   the left channel and the other the right one.  The factors may be
   variables; with 0..256 every number from -32768 to 32767 is allowed.
   Two `dmult` for four numbers: on an R10000 that is hardly faster than four
   ordinary multiplications, unless other work in lanes comes with it.  */
PSIMD_INLINE psimd_t psimd_scale2(const psimd_k *k, psimd_t s, int c31, int c20)
{
  const psimd_t unbias31 = (psimd_t) (long long) ((1 << 23) - c31 * 32768) * 0x0000000100000001ULL;
  const psimd_t unbias20 = (psimd_t) (long long) ((1 << 23) - c20 * 32768) * 0x0000000100000001ULL;
  psimd_t u = s + k->bias, e = u & k->even, o = (u >> 16) & k->even;
  e = e * (psimd_t) (long long) c20 + unbias20;         /* lanes 2 and 0 */
  o = o * (psimd_t) (long long) c31 + unbias31;         /* lanes 3 and 1 */
  return (((e >> 8) & k->even) | ((o << 8) & k->odd)) - k->bias;
}

/* x * c for a constant c from 0 to 256, as shifted copies of x that are
   added up: one for each bit of c that is set.  Written out because GCC
   takes `dmult` for many constants (for 106 with -mtune=r5000), and that
   costs 9 to 10 cycles.  The lanes of x have to be 0..255, so that every
   product fits; the compiler removes the terms of the bits that are not set.
   (As one 64-bit number the result is x * c for every x, so numbers in sum
   form may be multiplied too, as long as each result fits into its lane.)

   Three other ways are tried, and the one with the fewest instructions is
   taken (PSIMD_OPS counts them for the plain way):

     x * (c + 1) - x            39 = 40 - 1:   (x << 3) + (x << 5) - x
     x * 256 - x * (256 - c)    224 = 256 - 32: (x << 8) - (x << 5)
     y + (y << n), y = x * m    99 = 33 * 3:   y = x + (x << 5), y + (y << 1)
                                for c = m * (2^n + 1)

   All of them stay within 0..65535 in every lane on the way.  */
#define PSIMD_COPIES(x, c) \
  (((c) & 1 ? (x) : 0) + ((c) & 2 ? (x) << 1 : 0) + ((c) & 4 ? (x) << 2 : 0) + ((c) & 8 ? (x) << 3 : 0) + \
   ((c) & 16 ? (x) << 4 : 0) + ((c) & 32 ? (x) << 5 : 0) + ((c) & 64 ? (x) << 6 : 0) + ((c) & 128 ? (x) << 7 : 0) + \
   ((c) & 256 ? (x) << 8 : 0))
#define PSIMD_BITS(c) \
  (((c) & 1) + ((c) >> 1 & 1) + ((c) >> 2 & 1) + ((c) >> 3 & 1) + ((c) >> 4 & 1) + ((c) >> 5 & 1) + ((c) >> 6 & 1) + \
   ((c) >> 7 & 1) + ((c) >> 8 & 1))
#define PSIMD_OPS(c) (2 * PSIMD_BITS(c) - 1 - ((c) & 1))        /* shifts and additions of PSIMD_COPIES; c from 1 */
#define PSIMD_OPS_BY(c, n) ((c) % ((1 << (n)) + 1) == 0 ? PSIMD_OPS((c) / ((1 << (n)) + 1)) + 2 : 99)
PSIMD_INLINE psimd_t psimd_times(psimd_t x, int c)
{
  /* c is a constant, so the compiler works all of this out and keeps one of the returns.  */
  const int plain = c > 0 ? PSIMD_OPS(c) : 0,
            above = c > 0 && c < 256 ? PSIMD_OPS(c + 1) + 1 : 99,
            below = c > 0 && c < 256 ? PSIMD_OPS(256 - c) + 2 : 99,
            f1 = c > 0 ? PSIMD_OPS_BY(c, 1) : 99, f2 = c > 0 ? PSIMD_OPS_BY(c, 2) : 99,
            f3 = c > 0 ? PSIMD_OPS_BY(c, 3) : 99, f4 = c > 0 ? PSIMD_OPS_BY(c, 4) : 99,
            f5 = c > 0 ? PSIMD_OPS_BY(c, 5) : 99, f6 = c > 0 ? PSIMD_OPS_BY(c, 6) : 99;
  int best = plain;
  psimd_t y;
  if (above < best) best = above;
  if (below < best) best = below;
  if (f1 < best) best = f1;
  if (f2 < best) best = f2;
  if (f3 < best) best = f3;
  if (f4 < best) best = f4;
  if (f5 < best) best = f5;
  if (f6 < best) best = f6;
  if (best == plain) return PSIMD_COPIES(x, c);
  if (best == above) return PSIMD_COPIES(x, c + 1) - x;
  if (best == below) return (x << 8) - PSIMD_COPIES(x, 256 - c);
  if (best == f1) { y = PSIMD_COPIES(x, c / 3); return y + (y << 1); }
  if (best == f2) { y = PSIMD_COPIES(x, c / 5); return y + (y << 2); }
  if (best == f3) { y = PSIMD_COPIES(x, c / 9); return y + (y << 3); }
  if (best == f4) { y = PSIMD_COPIES(x, c / 17); return y + (y << 4); }
  if (best == f5) { y = PSIMD_COPIES(x, c / 33); return y + (y << 5); }
  y = PSIMD_COPIES(x, c / 65); return y + (y << 6);
}

/* s * c / 256, rounded down, exact, for a constant c from -256 to 256.
   Sum form in and out; every s is allowed (only -32768 * -256 / 256 does
   not fit).  All four lanes stay in one register, and there is no `dmult`.

   A lane is taken apart into its two bytes, u = 256 * h + l.  Then
   u * c / 256 is h * c + l * c / 256.  The first term is a whole number, so
   rounding the second one down rounds the whole.  Both products are at most
   255 * 256 and fit into their lanes.  u is s + 32768, which adds 128 * c
   to the result: that is taken off at the end.  The example with c = 106:

     u = s + bias          7ff9 812c 7fff 8005
     h = (u >> 8) & low    007f 0081 007f 0080
     l = u & low           00f9 002c 00ff 0005
     h * c                 3496 356a 3496 3500
     (l * c >> 8) & low    0067 0012 0069 0002    l * c is 671a 1238 6996 0212
     their sum             34fd 357c 34ff 3502
     - 128 * c each        fffd 007b ffff 0002    3500 off: -3, 124, -1, 2

   A negative c rounds the other way before the sign changes: + low makes
   l * c / 256 round up, and 128 * c minus all of it is the result.

   A larger constant is a whole number and a fraction.  The whole part is
   exact anyway, so these are exact as well:

     s * 362 / 256    s + psimd_fraction (k, s, 106)            1.414
     s * 473 / 256    (s << 1) + psimd_fraction (k, s, -39)     1.848
     s * 669 / 256    s * 3 + psimd_fraction (k, s, -99)        2.613

   The results of these have to fit into a lane, as always.

   psimd_fraction_down and psimd_fraction_up are the middle of it alone:
   u * c / 256 for a constant c from 0 to 256, rounded down or up, separate
   form in and out (0..65535).  Use them where the numbers have their bias on
   anyway, or where several corrections come together: then one constant of
   your own takes all of them off.  u = s + bias gives s * c / 256 + 128 * c.
   The inverse DCT of the JPEG decoder keeps its numbers with the bias on,
   and its 1.414 * s is

     psimd_fraction_down (k, u, 106) + u - M362

   with M362 = bias + 128 * 106 in every lane, from its own table: the bias
   of `+ u` and the 128 * 106 go in one subtraction.  */
PSIMD_INLINE psimd_t psimd_fraction_down(const psimd_k *k, psimd_t u, int c)
{
  psimd_t h = (u >> 8) & k->low, l = u & k->low;
  return psimd_times(h, c) + ((psimd_times(l, c) >> 8) & k->low);
}
PSIMD_INLINE psimd_t psimd_fraction_up(const psimd_k *k, psimd_t u, int c)
{
  psimd_t h = (u >> 8) & k->low, l = u & k->low;
  return psimd_times(h, c) + (((psimd_times(l, c) + k->low) >> 8) & k->low);
}
PSIMD_INLINE psimd_t psimd_fraction(const psimd_k *k, psimd_t s, int c)
{
  if (c >= 0)
    return psimd_fraction_down(k, s + k->bias, c) - PSIMD_ALL4(128) * (psimd_t) c;
  return PSIMD_ALL4(128) * (psimd_t) -c - psimd_fraction_up(k, s + k->bias, -c);
}

/* a + b, limited to -32768..32767 (SSE2: paddsw).  Numbers as they are in
   memory, two's complement, in and out: a and b may be any `short`, and
   their sum needs 17 bits.  That is why the usual way, sum form and limiting
   afterwards, does not work here.

     a                    7530 8ad0 03e8 fffb    30000, -30000, 1000, -5
     b                    2710 d8f0 f448 0007    10000, -10000, -3000, 7  */
PSIMD_INLINE psimd_t psimd_add_sat(const psimd_k *k, psimd_t a, psimd_t b)
{
  /* The upper bit of every lane stays out of the addition, so that nothing
     is carried into the next lane; ^ puts it back in, as in psimd_add8.  */
  psimd_t s = ((a & k->k7fff) + (b & k->k7fff))
              ^ ((a ^ b) & k->bias),            /* 9c40 63c0 f830 0002  each lane modulo 65536 */
  /* Too large or too small: the sum has another sign than both a and b.  */
          over = (a ^ s) & (b ^ s) & k->bias;   /* 8000 8000 0000 0000 */
  if (over != 0) {                              /* one test for four numbers; rare in most data */
    psimd_t m = (over - (over >> 15)) | over,   /* ffff ffff 0000 0000  the lanes to replace */
            end = k->k7fff + ((a >> 15) & k->one);
                                                /* 7fff 8000 7fff 8000  7fff, or 8000 where a is negative */
    s ^= (s ^ end) & m;                         /* 7fff 8000 f830 0002  32767, -32768, -2000, 2 */
  }
  return s;
}

/* a - b, limited to -32768..32767 (SSE2: psubsw).  Everything else as in
   psimd_add_sat.  The upper bit of a is set and that of b left out, so that
   no lane borrows from the next one.  */
PSIMD_INLINE psimd_t psimd_sub_sat(const psimd_k *k, psimd_t a, psimd_t b)
{                                               /* a: 7530 8ad0 03e8 fffb, b: d8f0 2710 f448 0007 */
  psimd_t x = a ^ b,
          d = ((a | k->bias) - (b & k->k7fff)) ^ ~(x | k->k7fff),
                                                /* 9c40 63c0 0fa0 fff4  each lane modulo 65536 */
  /* Too large or too small: a and b have different signs, and d has not a's.  */
          over = x & (a ^ d) & k->bias;         /* 8000 8000 0000 0000 */
  if (over != 0) {
    psimd_t m = (over - (over >> 15)) | over,
            end = k->k7fff + ((a >> 15) & k->one);
    d ^= (d ^ end) & m;                         /* 7fff 8000 0fa0 fff4  32767, -32768, 4000, -12 */
  }
  return d;
}

/* a + b and a - b modulo 65536 for four `short` as they are in memory, with
   no limit on the numbers (SSE2: paddw, psubw).  For numbers whose results
   fit the sum form is cheaper, above all where several additions follow each
   other.  */
PSIMD_INLINE psimd_t psimd_add16(const psimd_k *k, psimd_t a, psimd_t b)
{ return ((a & k->k7fff) + (b & k->k7fff)) ^ ((a ^ b) & k->bias); }
PSIMD_INLINE psimd_t psimd_sub16(const psimd_k *k, psimd_t a, psimd_t b)
{ return ((a | k->bias) - (b & k->k7fff)) ^ ~((a ^ b) | k->k7fff); }

/* Sum of the four lanes.  Separate form; the sum has to be below 65536.  */
PSIMD_INLINE unsigned int psimd_total(psimd_t u)
{                                       /* 7, 300, 1, 5: */
  psimd_t t = u + (u >> 32);            /* 0007 012c 0008 0131  lane 1 is 7 + 1, lane 0 is 300 + 5 */
  t += t >> 16;                         /* 0007 0133 0134 0139  lane 0 is the sum of these two */
  return (unsigned int) (t & 0xFFFF);   /* 0139 = 313; the lanes above are leftovers */
}

/* (a + b) / 2, rounded down.  Separate form.
   a & b are the bits both have, a ^ b those only one has.  So a + b is
   2 * (a & b) + (a ^ b), and half of it never needs a 17th bit.  k7fff takes
   away the bit that >> 1 brings in from the lane above.  */
PSIMD_INLINE psimd_t psimd_avg(const psimd_k *k, psimd_t a, psimd_t b)
{ return (a & b) + (((a ^ b) >> 1) & k->k7fff); }

/* (a + b + 1) / 2: the same rounded up (SSE2: pavgw).  a | b is a + b
   without the bits both have; half of the bits only one has is taken off
   again.  */
PSIMD_INLINE psimd_t psimd_avg_up(const psimd_k *k, psimd_t a, psimd_t b)
{ return (a | b) - (((a ^ b) >> 1) & k->k7fff); }

/* x / 255, rounded to the nearest, exact, for x from 0 to 65025 = 255 * 255
   in each lane.  What blending with an alpha of 0..255 needs, for example
   psimd_div255 (k, x * alpha + y * (255 - alpha)).  */
PSIMD_INLINE psimd_t psimd_div255(const psimd_k *k, psimd_t x)
{
  psimd_t t = x + (k->one << 7);                /* + 128 rounds */
  return ((t + ((t >> 8) & k->low)) >> 8) & k->low;     /* t * 257 / 65536 */
}

/* Sums of neighbours: lane 3 + lane 2 in the upper half of the register,
   lane 1 + lane 0 in the lower one, with 32 bits of room each.  Separate
   form.  */
PSIMD_INLINE psimd_t psimd_add_pairs(const psimd_k *k, psimd_t u)
{ return (u & k->even) + ((u >> 16) & k->even); }

/* ---- 16-bit lanes: comparing and choosing ------------------------------- */

/* 1 where a >= b, otherwise 0.  Sum form; a - b has to fit into a lane.
   a >= b means that a - b is not negative.  With the bias that is 8000 or
   more, and bit 15 says so.

     the example - 10 + bias   7fef 8122 7ff5 7ffb
     >> 15, & 1                0000 0001 0000 0000    only 300 is >= 10  */
PSIMD_INLINE psimd_t psimd_ge(const psimd_k *k, psimd_t a, psimd_t b)
{ return ((a - b + k->bias) >> 15) & k->one; }

/* 0x8000 where a >= b, otherwise 0, for any four `short` as they are in
   memory: a - b does not have to fit.  psimd_mask15 makes 0xFFFF of the
   0x8000.  How it works is at psimd_any_ge, below.  */
PSIMD_INLINE psimd_t psimd_ge16(const psimd_k *k, psimd_t a, psimd_t b)
{
  psimd_t t = (a | k->bias) - (b & k->k7fff);
  return (t ^ ((t ^ b) & (a ^ b))) & k->bias;
}

/* Larger and smaller of any two `short` as they are in memory (SSE2:
   pmaxsw, pminsw).  psimd_max and psimd_min are shorter, but a - b has to
   fit into a lane there.  */
PSIMD_INLINE psimd_t psimd_max16(const psimd_k *k, psimd_t a, psimd_t b)
{ psimd_t f = psimd_ge16(k, a, b); return b ^ ((a ^ b) & ((f << 1) - (f >> 15))); }
PSIMD_INLINE psimd_t psimd_min16(const psimd_k *k, psimd_t a, psimd_t b)
{ psimd_t f = psimd_ge16(k, a, b); return a ^ ((a ^ b) & ((f << 1) - (f >> 15))); }

/* 1 where a differs from b, otherwise 0.  Separate form.  */
PSIMD_INLINE psimd_t psimd_ne(const psimd_k *k, psimd_t a, psimd_t b)
{
  psimd_t d = a ^ b;                    /* 0 where they are equal */
  /* (d | 8000) - 1 keeps bit 15 unless the lower 15 bits of d are all 0;
     d itself covers the case that only bit 15 differs.  With 8000 set first
     the subtraction never borrows from the lane above.  */
  return ((d | ((d | k->bias) - k->one)) >> 15) & k->one;
}

/* 1 or 0 in each lane -> 0xFFFF or 0: 10000 - 1 = ffff in the lane itself,
   and the 1 that went to the lane above is borrowed back.
   0000 0001 0000 0000 becomes 0000 ffff 0000 0000.  */
PSIMD_INLINE psimd_t psimd_mask(psimd_t m)
{ return (m << 16) - m; }

/* 0xFFFF where bit 15 of a lane is set, otherwise 0.  Separate form.  */
PSIMD_INLINE psimd_t psimd_mask15(const psimd_k *k, psimd_t u)
{
  psimd_t t = u & k->bias;              /* 8000 or 0 */
  return (t - (t >> 15)) | t;           /* 7fff | 8000 = ffff, or 0 */
}

/* Bit 15 of the four lanes -> four bits; lane 3 gives bit 3.  The other bits
   of the lanes have to be 0, as after psimd_ge16.  */
PSIMD_INLINE unsigned int psimd_movemask4(psimd_t f)
{
  f >>= 15;                             /* bit 0 of each lane */
  f |= f >> 15;                         /* bits 0 and 1 of lanes 0 and 2 */
  f |= f >> 30;                         /* bits 0 to 3 of lane 0 */
  return (unsigned int) (f & 15);
}

/* a where the mask has ones, b where it has zeros.  Any lane width.
   b ^ (a ^ b) is a, and b ^ 0 is b.  It moves bits from one register to the
   other, so signed numbers have to be in separate form.  */
PSIMD_INLINE psimd_t psimd_select(psimd_t mask, psimd_t a, psimd_t b)
{ return b ^ ((a ^ b) & mask); }

/* ---- 16-bit lanes: rearranging ------------------------------------------ */

/* Transposes 4x4.  a, b, c, d are rows, the upper end of a register is
   column 0; afterwards they are the columns 0 to 3.  Separate form.

   Every line exchanges a part of one register with a part of another: t has
   the bits in which the two parts differ, and ^ t on both sides exchanges
   them.  a0 is column 0 of row a, and so on:

     before           after two lines     at the end
     a0 a1 a2 a3      a0 b0 a2 b2         a0 b0 c0 d0
     b0 b1 b2 b3      a1 b1 a3 b3         a1 b1 c1 d1
     c0 c1 c2 c3      c0 d0 c2 d2         a2 b2 c2 d2
     d0 d1 d2 d3      c1 d1 c3 d3         a3 b3 c3 d3  */
PSIMD_INLINE void psimd_transpose(const psimd_k *k, psimd_t *a, psimd_t *b, psimd_t *c, psimd_t *d)
{
  psimd_t A = *a, B = *b, C = *c, D = *d, t;
  t = ((B >> 16) ^ A) & k->even;   A ^= t;  B ^= t << 16;       /* a1 <-> b0, a3 <-> b2 */
  t = ((D >> 16) ^ C) & k->even;   C ^= t;  D ^= t << 16;       /* c1 <-> d0, c3 <-> d2 */
  t = ((C >> 32) ^ A) & k->lower;  A ^= t;  C ^= t << 32;       /* a2 b2 <-> c0 d0 */
  t = ((D >> 32) ^ B) & k->lower;  B ^= t;  D ^= t << 32;       /* a3 b3 <-> c1 d1 */
  *a = A; *b = B; *c = C; *d = D;
}

/* The same for four rows as they were loaded from memory, for both byte
   orders: r0 to r3 become the columns 0 to 3, ready to be stored.
   On a PC column 0 is at the lower end of the register.  Handing over the
   rows in the opposite order turns the picture upside down as well, and the
   two reversals cancel each other.  */
PSIMD_INLINE void psimd_transpose_rows(const psimd_k *k, psimd_t *r0, psimd_t *r1, psimd_t *r2, psimd_t *r3)
{
#if PSIMD_BIG_ENDIAN
  psimd_transpose(k, r0, r1, r2, r3);
#else
  psimd_transpose(k, r3, r2, r1, r0);
#endif
}

/* The four lanes in another order.  Separate form, or as in memory.
     d c b a  ->  psimd_swap_pairs   c d a b
                  psimd_swap_halves  b a d c
                  psimd_reverse4     a b c d  */
PSIMD_INLINE psimd_t psimd_swap_pairs(const psimd_k *k, psimd_t u)
{ return ((u >> 16) & k->even) | ((u & k->even) << 16); }
PSIMD_INLINE psimd_t psimd_swap_halves(psimd_t u)
{ return (u << 32) | (u >> 32); }
PSIMD_INLINE psimd_t psimd_reverse4(const psimd_k *k, psimd_t u)
{ return psimd_swap_pairs(k, psimd_swap_halves(u)); }

/* The two bytes of each lane exchanged: 16-bit samples of the other byte
   order, as in a WAV file on an SGI.  */
PSIMD_INLINE psimd_t psimd_swap_bytes16(const psimd_k *k, psimd_t x)
{ return ((x >> 8) & k->low) | ((x & k->low) << 8); }

/* ---- bytes and pixels --------------------------------------------------- */

/* Four bytes in a 32-bit word -> 0..255 in four lanes, and back.  The byte
   at the upper end goes to lane 3.  Copies are moved to the right places,
   and masks remove what is too much.  */
PSIMD_INLINE psimd_t psimd_bytes_to_lanes(const psimd_k *k, unsigned int bytes)
{
  psimd_t x = bytes;                    /* 00 00 00 00 3c 00 5a 0a */
  x = (x | (x << 16)) & k->even;        /* 00 00 3c 00 00 00 5a 0a  two bytes in each half */
  return (x | (x << 8)) & k->low;       /* 00 3c 00 00 00 5a 00 0a  one byte in each lane */
}
PSIMD_INLINE unsigned int psimd_lanes_to_bytes(const psimd_k *k, psimd_t x)
{                                       /* 00 3c 00 00 00 5a 00 0a */
  x = (x | (x >> 8)) & k->even;         /* 00 00 3c 00 00 00 5a 0a */
  return (unsigned int) (x | (x >> 16));        /* 00 00 3c 00 3c 00 5a 0a: the lower half counts */
}

/* Eight bytes need no unpacking: the even ones and the odd ones are four
   lanes each.  Calculate with both and join them again.

     x                        3c 00 5a 0a 80 ff 28 c8    eight pixels
     psimd_even_bytes (x)     00 00 00 0a 00 ff 00 c8
     psimd_odd_bytes (x)      00 3c 00 5a 00 80 00 28  */
PSIMD_INLINE psimd_t psimd_even_bytes(const psimd_k *k, psimd_t x)
{ return x & k->low; }
PSIMD_INLINE psimd_t psimd_odd_bytes(const psimd_k *k, psimd_t x)
{ return (x >> 8) & k->low; }
PSIMD_INLINE psimd_t psimd_join_bytes(psimd_t even, psimd_t odd)
{ return (odd << 8) | even; }

/* Pixels 0..255 in four lanes times t / 256, t from 0 to 256.  A product is
   at most 255 * 256 = 65280.  That needs all 16 bits of the lane, and has
   them, because no number is negative.  / 256 takes the upper byte.  */
PSIMD_INLINE psimd_t psimd_scale_pixels(const psimd_k *k, psimd_t x, int t)
{ return ((x * (psimd_t) (long long) t) >> 8) & k->low; }

/* (a * t + b * (256 - t)) / 256 for pixels in four lanes, with one
   multiplication; t from 0 to 256.  The sum is written as b * 256 +
   (a - b) * t.  (a - b) * t alone can be -65280 and does not fit into a
   lane, but it is never taken apart.  Only the whole is, and that is between
   0 and 65280.  */
PSIMD_INLINE psimd_t psimd_mix_pixels(const psimd_k *k, psimd_t a, psimd_t b, int t)
{ return (((b << 8) + (a - b) * (psimd_t) (long long) t) >> 8) & k->low; }

/* Red, green and blue as 0..255 in four lanes each -> four pixels
   blue << 16 | green << 8 | red.  *p31 gets the pixels of lanes 3 and 1,
   *p20 those of lanes 2 and 0, one in each 32-bit half.  */
PSIMD_INLINE void psimd_join_rgb(const psimd_k *k, psimd_t r, psimd_t g, psimd_t b, psimd_t *p31, psimd_t *p20)
{                                       /* r is 00 R3 00 R2 00 R1 00 R0, g and b the same */
  psimd_t t;
  r |= g << 8;                          /* G3 R3 G2 R2 G1 R1 G0 R0 */
  t = ((r >> 16) ^ b) & k->even;        /* exchanges two lanes of each, as in psimd_transpose */
  *p31 = b ^ t;                         /* 00 B3 G3 R3 00 B1 G1 R1 */
  *p20 = r ^ (t << 16);                 /* 00 B2 G2 R2 00 B0 G0 R0 */
}

/* Eight pixels with 24 bits each, red, green and blue in this order in
   memory, 24 bytes.  All numbers are 0..255 in lanes, the first pixel in
   lane 3: r0246 holds the red of the pixels 0, 2, 4 and 6, and r1357 that of
   the other four.  That is how psimd_odd_bytes and psimd_even_bytes take
   apart eight bytes from psimd_load_first_up.  For blue, green, red exchange
   the arguments.  `out` has to be a multiple of 4; the _any form takes every
   address and costs six instructions more.

     re, ge, be: the colours of 0 2 4 6;  ro, go, bo: of 1 3 5 7
     a = re << 8 | ge     r0 g0 r2 g2 r4 g4 r6 g6
     b = be << 8 | ro     b0 r1 b2 r3 b4 r5 b6 r7
     c = go << 8 | bo     g1 b1 g3 b3 g5 b5 g7 b7

   The words of the picture are r0 g0 b0 r1 | g1 b1 r2 g2 | b2 r3 g3 b3, and
   the same for the pixels 4 to 7: three registers with a word in each half.  */
#if PSIMD_BIG_ENDIAN
#define PSIMD_FIRST_UP32(x) ((unsigned int) (x))
#elif defined(__GNUC__)
#define PSIMD_FIRST_UP32(x) __builtin_bswap32((unsigned int) (x))
#else
#define PSIMD_FIRST_UP32(x) ((unsigned int) ((x) >> 24 & 0xFF) | (unsigned int) ((x) >> 8 & 0xFF00) | \
  ((unsigned int) (x) & 0xFF00) << 8 | (unsigned int) (x) << 24)
#endif
PSIMD_INLINE void psimd_rgb24_words(const psimd_k *k, psimd_t *p, psimd_t *q, psimd_t *r, psimd_t re, psimd_t ge,
                                    psimd_t be, psimd_t ro, psimd_t go, psimd_t bo)
{
  psimd_t a = re << 8 | ge, b = be << 8 | ro, c = go << 8 | bo;
  *p = (a & k->odd) | ((b >> 16) & k->even);    /* r0 g0 b0 r1 r4 g4 b4 r5 */
  *q = (c & k->odd) | (a & k->even);            /* g1 b1 r2 g2 g5 b5 r6 g6 */
  *r = ((b << 16) & k->odd) | (c & k->even);    /* b2 r3 g3 b3 b6 r7 g7 b7 */
}
PSIMD_INLINE void psimd_store_rgb24(const psimd_k *k, unsigned char *out, psimd_t r0246, psimd_t g0246, psimd_t b0246,
                                    psimd_t r1357, psimd_t g1357, psimd_t b1357)
{
  psimd_t p, q, r;
  psimd_rgb24_words(k, &p, &q, &r, r0246, g0246, b0246, r1357, g1357, b1357);
  PSIMD_STORE32(out, PSIMD_FIRST_UP32(p >> 32)); PSIMD_STORE32(out + 4, PSIMD_FIRST_UP32(q >> 32));
  PSIMD_STORE32(out + 8, PSIMD_FIRST_UP32(r >> 32)); PSIMD_STORE32(out + 12, PSIMD_FIRST_UP32(p));
  PSIMD_STORE32(out + 16, PSIMD_FIRST_UP32(q)); PSIMD_STORE32(out + 20, PSIMD_FIRST_UP32(r));
}
PSIMD_INLINE void psimd_store_rgb24_any(const psimd_k *k, unsigned char *out, psimd_t r0246, psimd_t g0246, psimd_t b0246,
                                        psimd_t r1357, psimd_t g1357, psimd_t b1357)
{
  psimd_t p, q, r;
  psimd_rgb24_words(k, &p, &q, &r, r0246, g0246, b0246, r1357, g1357, b1357);
  PSIMD_STORE32_ANY(out, PSIMD_FIRST_UP32(p >> 32)); PSIMD_STORE32_ANY(out + 4, PSIMD_FIRST_UP32(q >> 32));
  PSIMD_STORE32_ANY(out + 8, PSIMD_FIRST_UP32(r >> 32)); PSIMD_STORE32_ANY(out + 12, PSIMD_FIRST_UP32(p));
  PSIMD_STORE32_ANY(out + 16, PSIMD_FIRST_UP32(q)); PSIMD_STORE32_ANY(out + 20, PSIMD_FIRST_UP32(r));
}

/* ---- lanes that are full: the bit that has no room ---------------------- */

/* Adding two full lanes needs one bit more than a lane has, and so does the
   question which of them is larger.  That bit can be worked out from three
   others.  H is the upper bit of every lane and L all its other bits: for
   bytes k->h1 and k->l7, for 16 bits k->bias and k->k7fff.

     s = (a & L) + (b & L)    nothing leaves a lane.  Its upper bit says
                              whether the lower bits have carried into it.
     t = (a | H) - (b & L)    nothing is borrowed from the next lane.  The
                              upper bit is 1 if the lower bits of a are not
                              smaller than those of b.

   Carry out of the lane: if the upper bits of a and b are the same, that bit
   decides (1 + 1 carries, 0 + 0 cannot).  If they differ, the carry from
   below decides, which is s.
   a >= b: if the upper bits differ, a's decides.  If they are the same, the
   lower bits do, which is t.

   "x where m is 0 and y where it is 1" is x ^ ((x ^ y) & m), and a ^ b says
   where the upper bits differ.  That gives the two functions here.  */
PSIMD_INLINE psimd_t psimd_any_carry(psimd_t H, psimd_t a, psimd_t b, psimd_t s)
{ return (a ^ ((a ^ s) & (a ^ b))) & H; }
PSIMD_INLINE psimd_t psimd_any_ge(psimd_t H, psimd_t a, psimd_t b, psimd_t t)
{ return (t ^ ((t ^ a) & (a ^ b))) & H; }
/* With signs only one thing changes: where the upper bits differ, a is the
   larger one exactly if b is negative, so b's bit decides.  */
PSIMD_INLINE psimd_t psimd_any_ge_signed(psimd_t H, psimd_t a, psimd_t b, psimd_t t)
{ return (t ^ ((t ^ b) & (a ^ b))) & H; }

/* ---- eight lanes of 8 bits ---------------------------------------------- */

/* Bytes are 0..255 as they are in memory, unless a name ends with _signed:
   then they are -128..127.  The examples hold

     a      c8 10 80 ff 00 64 7f 3c     200  16 128 255   0 100 127  60
     b      64 20 80 01 05 c8 01 3c     100  32 128   1   5 200   1  60  */

/* a + b modulo 256 in each byte.  The upper bit of every byte stays out of
   the addition, so that no carry can leave the byte.  ^ puts it back in:
   adding single bits without a carry is an exclusive or.  */
PSIMD_INLINE psimd_t psimd_add8(const psimd_k *k, psimd_t a, psimd_t b)
{ return ((a & k->l7) + (b & k->l7)) ^ ((a ^ b) & k->h1); }

/* a - b modulo 256 in each byte (SSE2: psubb).  The upper bit of a is set and
   that of b left out, so that no byte borrows from the next one, and the
   last ^ puts it right: ~((a ^ b) | l7) is the upper bit where a and b have
   the same one.  */
PSIMD_INLINE psimd_t psimd_sub8(const psimd_k *k, psimd_t a, psimd_t b)
{ return ((a | k->h1) - (b & k->l7)) ^ ~((a ^ b) | k->l7); }

/* (a + b) / 2, rounded down, in each byte.  See psimd_avg.  */
PSIMD_INLINE psimd_t psimd_avg8(const psimd_k *k, psimd_t a, psimd_t b)
{ return (a & b) + (((a ^ b) >> 1) & k->l7); }

/* (a + b + 1) / 2 (SSE2: pavgb).  See psimd_avg_up.  Video decoders and the
   scaling of pictures want this one.  */
PSIMD_INLINE psimd_t psimd_avg8_up(const psimd_k *k, psimd_t a, psimd_t b)
{ return (a | b) - (((a ^ b) >> 1) & k->l7); }

/* (a + b + c + d + 2) / 4 in each byte, exact: a pixel of a picture half as
   large, or a place between four pixels.  The sum needs ten bits.  So every
   byte is taken apart: the upper six bits add up to 252 at most, the lower
   two with the rounding to 14.  psimd_avg8_up of two psimd_avg8_up is
   shorter, but one too large for some numbers.  */
PSIMD_INLINE psimd_t psimd_avg8_of4(const psimd_k *k, psimd_t a, psimd_t b, psimd_t c, psimd_t d)
{
  const psimd_t two = k->one8 << 1, l2 = two | k->one8,         /* 02 and 03 in each byte */
                l6 = k->l7 ^ (k->one8 << 6);                    /* 3f in each byte */
  psimd_t upper = ((a >> 2) & l6) + ((b >> 2) & l6) + ((c >> 2) & l6) + ((d >> 2) & l6),
          lower = (a & l2) + (b & l2) + (c & l2) + (d & l2) + two;
  return upper + ((lower >> 2) & l2);
}

/* (3 * a + b + round) / 4 in each byte, exact, in the same way.  round is the
   same for all bytes, PSIMD_ALL8 (0) to PSIMD_ALL8 (3): what makes a colour
   picture of half the width smooth again.  */
PSIMD_INLINE psimd_t psimd_avg8_3to1(const psimd_k *k, psimd_t a, psimd_t b, psimd_t round)
{
  const psimd_t l2 = (k->one8 << 1) | k->one8, l6 = k->l7 ^ (k->one8 << 6);
  psimd_t au = (a >> 2) & l6, al = a & l2,
          upper = au + (au << 1) + ((b >> 2) & l6),             /* at most 4 * 63 */
          lower = al + (al << 1) + (b & l2) + round;            /* at most 9 + 3 + 3 */
  return upper + ((lower >> 2) & l2);
}

/* 0xFF for each 0x80 of psimd_zero8, psimd_ge8 and so on, for choosing with
   psimd_select.  80 << 1 is the bit above the byte, 80 >> 7 its lowest one,
   and their difference is every bit between.  All other bits have to be 0.  */
PSIMD_INLINE psimd_t psimd_mask8(psimd_t f)
{ return (f << 1) - (f >> 7); }

/* 0x80 for each byte with a >= b, otherwise 0.  a > b is the opposite of
   psimd_ge8 (k, b, a): that ^ k->h1.  */
PSIMD_INLINE psimd_t psimd_ge8(const psimd_k *k, psimd_t a, psimd_t b)
{ return psimd_any_ge(k->h1, a, b, (a | k->h1) - (b & k->l7)); }        /* 80 00 80 80 00 00 80 80 */
PSIMD_INLINE psimd_t psimd_ge8_signed(const psimd_k *k, psimd_t a, psimd_t b)
{ return psimd_any_ge_signed(k->h1, a, b, (a | k->h1) - (b & k->l7)); }

/* Larger and smaller of a and b (SSE2: pmaxub, pminub).  */
PSIMD_INLINE psimd_t psimd_max8(const psimd_k *k, psimd_t a, psimd_t b)
{ return psimd_select(psimd_mask8(psimd_ge8(k, a, b)), a, b); }         /* c8 20 80 ff 05 c8 7f 3c */
PSIMD_INLINE psimd_t psimd_min8(const psimd_k *k, psimd_t a, psimd_t b)
{ return psimd_select(psimd_mask8(psimd_ge8(k, a, b)), b, a); }         /* 64 10 80 01 00 64 01 3c */

/* |a - b|: the larger one minus the smaller one, so that no byte borrows and
   the subtraction needs no masks.  The larger ^ (a ^ b) is the smaller.  */
PSIMD_INLINE psimd_t psimd_absdiff8(const psimd_k *k, psimd_t a, psimd_t b)
{
  psimd_t x = a ^ b, larger = b ^ (x & psimd_mask8(psimd_ge8(k, a, b)));
  return larger - (larger ^ x);                                         /* 64 10 00 fe 05 64 7e 00 */
}

/* a + b, but 255 where the sum is larger (SSE2: paddusb): light on a picture.  */
PSIMD_INLINE psimd_t psimd_add_sat8(const psimd_k *k, psimd_t a, psimd_t b)
{
  psimd_t s = (a & k->l7) + (b & k->l7);                /* ac 30 00 80 05 ac 80 78  without the upper bits */
  return (s ^ ((a ^ b) & k->h1))                        /* 2c 30 00 00 05 2c 80 78  the sum modulo 256 */
         | psimd_mask8(psimd_any_carry(k->h1, a, b, s));/* ff 00 ff ff 00 ff 00 00  where it went over */
}                                                       /* ff 30 ff ff 05 ff 80 78 */

/* a - b, but 0 where b is larger (SSE2: psubusb): shadow.  */
PSIMD_INLINE psimd_t psimd_sub_sat8(const psimd_k *k, psimd_t a, psimd_t b)
{
  psimd_t t = (a | k->h1) - (b & k->l7);                /* 64 70 80 fe 7b 9c fe 80 */
  return (t ^ ~((a ^ b) | k->l7))                       /* 64 f0 00 fe fb 9c 7e 00  the difference modulo 256 */
         & psimd_mask8(psimd_any_ge(k->h1, a, b, t));   /* ff 00 ff ff 00 00 ff ff  where a >= b */
}                                                       /* 64 00 00 fe 00 00 7e 00 */

/* a + b and a - b for bytes -128..127, limited to that (SSE2: paddsb,
   psubsb): the filters that smooth the edges of the blocks in video.  See
   psimd_add_sat; the limit is 7f, or 80 where a is negative.  */
PSIMD_INLINE psimd_t psimd_add_sat8_signed(const psimd_k *k, psimd_t a, psimd_t b)
{
  psimd_t s = psimd_add8(k, a, b), over = (a ^ s) & (b ^ s) & k->h1;
  return psimd_select(psimd_mask8(over), k->l7 + ((a >> 7) & k->one8), s);
}
PSIMD_INLINE psimd_t psimd_sub_sat8_signed(const psimd_k *k, psimd_t a, psimd_t b)
{
  psimd_t d = psimd_sub8(k, a, b), over = (a ^ b) & (a ^ d) & k->h1;
  return psimd_select(psimd_mask8(over), k->l7 + ((a >> 7) & k->one8), d);
}

/* Each byte shifted by a constant n from 0 to 7: to the left, to the right,
   and to the right for bytes with a sign, rounding down.  The mask removes
   what came from the neighbour.  */
PSIMD_INLINE psimd_t psimd_shl8(psimd_t x, int n)
{ return (x << n) & PSIMD_ALL8((0xFF << n) & 0xFF); }
PSIMD_INLINE psimd_t psimd_shr8(psimd_t x, int n)
{ return (x >> n) & PSIMD_ALL8(0xFF >> n); }
PSIMD_INLINE psimd_t psimd_shr8_signed(const psimd_k *k, psimd_t x, int n)
{
  psimd_t sign = x & k->h1;                             /* 80 or 00 */
  /* 80 - (80 >> n) is n ones below bit 7, and << 1 moves them to the top.  */
  return ((x >> n) & PSIMD_ALL8(0xFF >> n)) | ((sign - (sign >> n)) << 1);
}

/* The sum of the eight bytes, 0 to 2040.  */
PSIMD_INLINE unsigned int psimd_total8(const psimd_k *k, psimd_t x)
{ return psimd_total((x & k->low) + ((x >> 8) & k->low)); }

/* 0xFF for each byte that is not 0, otherwise 0.  */
PSIMD_INLINE psimd_t psimd_nonzero8(const psimd_k *k, psimd_t s)
{                                       /* 00 41 00 00 00 ff 01 00 */
  /* The lower 7 bits + 7f reach 80 unless they are all 0; | s covers a byte
     that is just 80.  */
  psimd_t m = (((s & k->l7) + k->l7) | s) & k->h1;      /* 00 80 00 00 00 80 80 00 */
  return (m - (m >> 7)) | m;            /* 00 ff 00 00 00 ff ff 00  80 - 1 = 7f, | 80 = ff */
}

/* 0x80 for each byte that is 0, otherwise 0.  Two instructions less than
   the full mask of psimd_nonzero8, and enough for "is any byte 0?".
   psimd_mask8 makes 0xFF of every 0x80 if a mask is needed.  */
PSIMD_INLINE psimd_t psimd_zero8(const psimd_k *k, psimd_t s)
{                                       /* 00 41 00 00 00 ff 01 00 */
  return ~(((s & k->l7) + k->l7) | s)   /* 7f c1 7f 7f 7f ff 81 7f  below 80 only where the byte is 0 */
         & k->h1;                       /* 80 00 80 80 80 00 00 80  ~ turns that into the bit */
}

/* 0x80 for each byte in which a and b are equal, otherwise 0 (SSE2:
   pcmpeqb, which gives 0xFF).  Looking for one value in eight bytes at a
   time: psimd_equal8 (k, x, PSIMD_ALL8 (value)).  */
PSIMD_INLINE psimd_t psimd_equal8(const psimd_k *k, psimd_t a, psimd_t b)
{ return psimd_zero8(k, a ^ b); }

/* 0x80 for each byte that is 255, otherwise 0.  One instruction less than
   psimd_equal8 with 255.  A JPEG file marks everything that is not picture
   data with a byte 255, so `psimd_full8 (k, x) == 0` says that all eight
   bytes can go into the bit buffer at once.  */
PSIMD_INLINE psimd_t psimd_full8(const psimd_k *k, psimd_t s)
{                                       /* 00 41 7f ff 80 ff fe ff */
  return ((s & k->l7) + k->one8)        /* 01 42 80 80 01 80 7f 80  80 where the lower 7 bits are all set */
         & s & k->h1;                   /* 00 00 00 80 00 80 00 80  and the upper one as well */
}

/* What the flags 0x80 of psimd_zero8, psimd_equal8, psimd_full8 and psimd_ge8
   say, as a number.  All other bits have to be 0.

   psimd_movemask8: eight bits, the byte at the upper end gives bit 7 (SSE2:
   pmovmskb).  For a table with 256 entries.
   psimd_count8: how many flags are set, 0 to 8.
   psimd_first8: which byte in the order of the memory is the first one with
   its flag set, 0 to 7, and 8 if there is none.  MIPS III and IV cannot count
   zeros at the upper end of a register, so the flag is copied to all bytes
   behind it, and these are counted.  */
PSIMD_INLINE unsigned int psimd_movemask8(psimd_t f)
{
  f >>= 7;                              /* bit 0 of each byte */
  f |= f >> 7;                          /* two flags together in the bytes 0, 2, 4, 6 */
  f |= f >> 14;                         /* four in the bytes 0 and 4 */
  f |= f >> 28;                         /* eight in byte 0 */
  return (unsigned int) (f & 0xFF);
}
PSIMD_INLINE unsigned int psimd_count8(psimd_t f)
{
  f >>= 7;
  f += f >> 8; f += f >> 16; f += f >> 32;
  return (unsigned int) (f & 15);
}
PSIMD_INLINE unsigned int psimd_first8(const psimd_k *k, psimd_t f)
{
#if PSIMD_BIG_ENDIAN
  (void) k;
  f |= f >> 8; f |= f >> 16; f |= f >> 32;      /* the first flag and every byte behind it */
  return 8 - psimd_count8(f);
#else
  return psimd_count8((f - 1) & ~f & k->h1);    /* the bytes in front of it */
#endif
}

/* ---- two lanes of 32 bits ----------------------------------------------- */

/* Two non-negative 32-bit numbers in one register.  */
PSIMD_INLINE psimd_t psimd_pair(unsigned int upper, unsigned int lower)
{ return (psimd_t) upper << 32 | lower; }

/* The same number, which may be negative, in both halves; sum form.  As a
   step it moves both numbers of a pair with one addition.  */
PSIMD_INLINE psimd_t psimd_same2(int x)
{ return ((psimd_t) (long long) x << 32) + (psimd_t) (long long) x; }

/* ---- complete routines (src/pseudo_simd.c) ------------------------------ */

/* Each has a twin with the ordinary loop, for comparing and timing: the
   twin says exactly what the routine calculates.  n is the number of
   elements, 0 is allowed.  No routine needs aligned addresses unless it says
   so; a loop for the first elements, or loads for any address, take care of
   that.  */

/* p[i] = p[i] * t / 256; t from 0 to 256.  */
void psimd_fade(unsigned char *p, int n, int t);
void psimd_fade_plain(unsigned char *p, int n, int t);

/* dst[i] = (a[i] * t + b[i] * (256 - t)) / 256; t from 0 to 256.  dst may
   be a or b, but must not overlap them otherwise.  */
void psimd_mix(unsigned char *dst, const unsigned char *a, const unsigned char *b, int n, int t);
void psimd_mix_plain(unsigned char *dst, const unsigned char *a, const unsigned char *b, int n, int t);

/* dst[i] = (a[i] + b[i]) / 2.  dst may be a or b.  */
void psimd_average(unsigned char *dst, const unsigned char *a, const unsigned char *b, int n);
void psimd_average_plain(unsigned char *dst, const unsigned char *a, const unsigned char *b, int n);

/* Copies the bytes of src that are not 0: a sprite with colour 0 as the
   transparent one.  dst and src must not overlap.  */
void psimd_blit_key(unsigned char *dst, const unsigned char *src, int n);
void psimd_blit_key_plain(unsigned char *dst, const unsigned char *src, int n);

/* a[i] = a[i] + b[i].  Every sum has to be within -32768..32767: a larger
   one also damages its neighbour.  Uses the ordinary loop unless a and b are
   at multiples of 8.  */
void psimd_add_short(short *a, const short *b, int n);
void psimd_add_short_plain(short *a, const short *b, int n);

/* p[i] = p[i] + change[i], limited to 0..255; change from -32000 to 32000.
   What a video decoder does with a predicted block and its differences.
   Uses the ordinary loop unless p is at a multiple of 4 and change at a
   multiple of 8.  */
void psimd_add_limited(unsigned char *p, const short *change, int n);
void psimd_add_limited_plain(unsigned char *p, const short *change, int n);

/* Mixes a stereo voice into a buffer:
     dst[i] = dst[i] + src[i] * volume / 256, limited to -32768..32767,
   with `left` as the volume of the samples 0, 2, 4, ... and `right` as that
   of 1, 3, 5, ...; both from 0 to 256.  n counts single samples, not pairs.
   For mono sound give the same volume twice.  dst and src must not overlap.
   Any address is right.  Full volume (256, 256) is much faster than any
   other, and both arrays should be at multiples of 8.  */
void psimd_mix_audio(short *dst, const short *src, int n, int left, int right);
void psimd_mix_audio_plain(short *dst, const short *src, int n, int left, int right);

/* Sum of |a[i] - b[i]|; n up to 16 million.  */
unsigned int psimd_sad(const unsigned char *a, const unsigned char *b, int n);
unsigned int psimd_sad_plain(const unsigned char *a, const unsigned char *b, int n);

/* out[i] = (z + i * dz) >> 16: a line of a z buffer, 16.16 fixed point.  */
void psimd_slope(short *out, int n, int z, int dz);
void psimd_slope_plain(short *out, int n, int z, int dz);

/* out[i] = texture[(t >> 16) * width + (s >> 16)], with s += ds and
   t += dt after each pixel: a row of a rotated or scaled picture, 16.16
   fixed point.  No multiplication in the loop.  */
void psimd_row(unsigned char *out, int n, const unsigned char *texture, int width, int s, int t, int ds, int dt);
void psimd_row_plain(unsigned char *out, int n, const unsigned char *texture, int width, int s, int t, int ds, int dt);

/* m = transposed m, 4x4.  m at a multiple of 8.  */
void psimd_transpose4x4(short *m);
void psimd_transpose4x4_plain(short *m);

/* m = H * m * H for the 4x4 Hadamard matrix H (rows 1 1 1 1, 1 1 -1 -1,
   1 -1 -1 1, 1 -1 1 -1).  Doing it twice gives 16 * m.  The numbers have to
   be within -2047..2047; m at a multiple of 8.  */
void psimd_hadamard4x4(short *m);
void psimd_hadamard4x4_plain(short *m);

#ifdef __cplusplus
}
#endif

#endif
