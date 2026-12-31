#include "../../SDL_internal.h"

#if SDL_TIMER_WARPOS

#include <signal.h>

#pragma pack(push,2)
#include <exec/types.h>
#include <dos/dos.h>
#include <devices/timer.h>
#include <powerpc/powerpc.h>
#include <powerpc/powerpc_protos.h>
#pragma pack(pop)

#include "SDL_timer.h"
#include "../SDL_timer_c.h"

#define WOS_DELAY_CHUNK_MS 4000

static Uint64 start_us = 0;
static SDL_bool ticks_started = SDL_FALSE;

static Uint64 WOS_NowUS(void)
{
    struct timeval tv;

    GetSysTimePPC(&tv);
    return ((Uint64)tv.tv_secs * 1000000) + tv.tv_micro;
}

void SDL_TicksInit(void)
{
    if (ticks_started) {
        return;
    }
    ticks_started = SDL_TRUE;
    start_us = WOS_NowUS();
}

void SDL_TicksQuit(void)
{
    ticks_started = SDL_FALSE;
}

Uint64 SDL_GetTicks64(void)
{
    if (!ticks_started) {
        SDL_TicksInit();
    }
    return (WOS_NowUS() - start_us) / 1000;
}

Uint64 SDL_GetPerformanceCounter(void)
{
    return WOS_NowUS();
}

Uint64 SDL_GetPerformanceFrequency(void)
{
    return 1000000;
}

void SDL_Delay(Uint32 ms)
{
    while (ms > 0) {
        Uint32 chunk = (ms > WOS_DELAY_CHUNK_MS) ? WOS_DELAY_CHUNK_MS : ms;
        ULONG sigs = WaitTime(SIGBREAKF_CTRL_C, chunk * 1000);

        if (sigs & SIGBREAKF_CTRL_C) {
            raise(SIGINT);
            return;
        }
        ms -= chunk;
    }
}

#endif
