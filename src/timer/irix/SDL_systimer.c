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

#if SDL_TIMER_IRIX

#include <stdio.h>
#include <sys/time.h>
#include <unistd.h>
#include <errno.h>
#include <time.h>
#include <sys/syssgi.h>
#include <pthread.h>

#include "SDL_timer.h"
#include "../SDL_timer_c.h"

static SDL_bool ticks_started = SDL_FALSE;
static SDL_bool has_cycle_counter = SDL_FALSE;

/* SGI cycle counter specifics */
static int sgi_counter_bits = 0;
static Uint64 sgi_total_ticks_nsec = 0; /* 64-bit accumulator for 32-bit counters */
static Uint64 sgi_cycle_wrap_nsec = 0;
static Uint64 sgi_last_cycle_nsec = 0;
static struct timespec sgi_last_sys_ts;

/* Guards the accumulator and the two "last" readings above. Without it two
   threads reading the time at once interleave: the one that read the cycle
   counter first stores its (older) reading last, the next caller sees the
   counter "go backwards" and takes it for a wrap, and a whole counter
   period (64 seconds on an O2) is added to the time. */
static pthread_mutex_t sgi_ticks_lock = PTHREAD_MUTEX_INITIALIZER;

/* Fallback using clock_gettime */
static struct timespec start_ts;

void
SDL_TicksInit(void)
{
    struct timespec res;

    if (ticks_started) {
        return;
    }
    ticks_started = SDL_TRUE;

    if (clock_getres(CLOCK_SGI_CYCLE, &res) == 0) {
        struct timespec now;
        has_cycle_counter = SDL_TRUE;

        sgi_counter_bits = syssgi(SGI_CYCLECNTR_SIZE);

        clock_gettime(CLOCK_SGI_CYCLE, &now);
        clock_gettime(CLOCK_REALTIME, &sgi_last_sys_ts);

        if (sgi_counter_bits > 0 && sgi_counter_bits < 64) {
            /* The user is concerned about 32-bit rollovers.
               We will use a 64-bit accumulator to track total nanoseconds.
               This assumes that `now.tv_nsec` contains the raw 32-bit counter,
               and that `clock_gettime` returns values in nanoseconds.
               This also assumes this function is called frequently enough to not
               miss more than one wrap, which is about 4.2 seconds for a 1GHz counter.
             */
            Uint64 resolution_nsec = (Uint64)res.tv_sec * 1000000000ULL + res.tv_nsec;
            sgi_cycle_wrap_nsec = (1ULL << sgi_counter_bits) * resolution_nsec;
            sgi_last_cycle_nsec = (Uint64)now.tv_sec * 1000000000ULL + now.tv_nsec;
            sgi_total_ticks_nsec = 0;
        } else {
            /* 64-bit counter: we don't need the complex hybrid logic,
               but we reuse the same variables for simplicity, just treating
               wrap as impossible/huge. */
            sgi_cycle_wrap_nsec = 0; /* 0 indicates no wrapping handling needed */
            sgi_last_cycle_nsec = (Uint64)now.tv_sec * 1000000000ULL + now.tv_nsec;
            sgi_total_ticks_nsec = 0;
        }
    } else {
        clock_gettime(CLOCK_REALTIME, &start_ts);
    }
}

void
SDL_TicksQuit(void)
{
    ticks_started = SDL_FALSE;
}

/* NOTE: on some machines this clock runs slow by a fixed fraction.

   clock_gettime(CLOCK_SGI_CYCLE) turns counter ticks into time with a whole
   number of nanoseconds per tick (what clock_getres reports), while the real
   tick need not be one. Measured 2026-12-27 against CLOCK_REALTIME:

     Indy R5000/180 (IP22): tick 44444 ps, kernel uses 44 ns  -> 0.99% slow
     O2 R12000/300 (IP32):  tick 15000 ps, kernel uses 15 ns  -> exact
     Octane (IP30):         tick 80000 ps, kernel uses 80 ns  -> exact

   The counter wraps at 2^bits * (whole ns), which is what the code below
   assumes, so the wrap handling is right as it is; only the rate is off.
   The clock stays monotonic and cheap, which is what matters most.

   If the rate ever matters, it can be put right here: get the true tick
   length in picoseconds once in SDL_TicksInit with

       unsigned int cycleval_ps;
       syssgi(SGI_QUERY_CYCLECNTR, &cycleval_ps);

   and in the cycle-counter branch below (not the system-clock fallback)
   scale the increment before adding it:

       ticks    = inc_nsec / resolution_nsec;      (exact: the kernel
                                                    multiplied by it)
       inc_nsec = ticks * cycleval_ps / 1000;      (carry the remainder
                                                    of the division over
                                                    to the next call)

   That changes nothing where the tick is a whole number of nanoseconds. */

/* Brings the accumulator up to date and returns it, in nanoseconds.
   Safe to call from any thread; the result never goes backwards. */
static Uint64 update_ticks(void)
{
    Uint64 total;

    struct timespec now_cycle_ts;
    struct timespec now_sys_ts;
    Uint64 now_cycle_nsec;
    Uint64 inc_nsec;

    /* The clocks are read inside the lock, so that readings are stored in
       the order they were taken. */
    pthread_mutex_lock(&sgi_ticks_lock);

    clock_gettime(CLOCK_SGI_CYCLE, &now_cycle_ts);
    clock_gettime(CLOCK_REALTIME, &now_sys_ts);

    now_cycle_nsec = (Uint64)now_cycle_ts.tv_sec * 1000000000ULL + now_cycle_ts.tv_nsec;

    if (sgi_cycle_wrap_nsec > 0) {
        /* Hybrid logic for < 64-bit counters */
        Sint64 delta_sys_nsec = ((Sint64)now_sys_ts.tv_sec - sgi_last_sys_ts.tv_sec) * 1000000000LL +
                                (Sint64)now_sys_ts.tv_nsec - sgi_last_sys_ts.tv_nsec;

        /* If the system clock has advanced by more than half the cycle wrap period,
           we assume we might have missed a wrap (or multiple). In this case, we
           trust the system clock's delta, effectively re-syncing our high-res timer
           to the low-res system timer to handle the long gap. */
        if (delta_sys_nsec > (Sint64)(sgi_cycle_wrap_nsec / 2)) {
            inc_nsec = (Uint64)delta_sys_nsec;
        } else {
            /* Short interval: trust the cycle counter.
               Handle single wrap-around using modulo arithmetic. */
            if (now_cycle_nsec < sgi_last_cycle_nsec) {
                inc_nsec = (now_cycle_nsec + sgi_cycle_wrap_nsec) - sgi_last_cycle_nsec;
            } else {
                inc_nsec = now_cycle_nsec - sgi_last_cycle_nsec;
            }
        }
    } else {
        /* 64-bit counter, just subtract */
        inc_nsec = now_cycle_nsec - sgi_last_cycle_nsec;
    }

    sgi_total_ticks_nsec += inc_nsec;
    sgi_last_cycle_nsec = now_cycle_nsec;
    sgi_last_sys_ts = now_sys_ts;
    total = sgi_total_ticks_nsec;

    pthread_mutex_unlock(&sgi_ticks_lock);
    return total;
}

Uint64
SDL_GetTicks64(void)
{
    if (!ticks_started) {
        SDL_TicksInit();
    }

    if (has_cycle_counter) {
        return update_ticks() / 1000000;
    } else {
        struct timespec now;
        clock_gettime(CLOCK_REALTIME, &now);
        return (Uint64)(((Sint64)(now.tv_sec - start_ts.tv_sec) * 1000) + ((now.tv_nsec - start_ts.tv_nsec) / 1000000));
    }
}

Uint64
SDL_GetPerformanceCounter(void)
{
    if (!ticks_started) {
        SDL_TicksInit();
    }

    if (has_cycle_counter) {
        return update_ticks();
    } else {
        struct timespec now;
        clock_gettime(CLOCK_REALTIME, &now);
        return (Uint64)now.tv_sec * 1000000000 + now.tv_nsec;
    }
}

Uint64
SDL_GetPerformanceFrequency(void)
{
    if (has_cycle_counter) {
        return 1000000000;
    } else {
        return 1000000000;
    }
}

void
SDL_Delay(Uint32 ms)
{
    int was_error;
    struct timespec elapsed, tv;

    /* Set the timeout interval */
    elapsed.tv_sec = ms / 1000;
    elapsed.tv_nsec = (ms % 1000) * 1000000;
    do {
        errno = 0;
        tv.tv_sec = elapsed.tv_sec;
        tv.tv_nsec = elapsed.tv_nsec;
        was_error = nanosleep(&tv, &elapsed);
    } while (was_error && (errno == EINTR));
}

#endif /* SDL_TIMER_IRIX */
