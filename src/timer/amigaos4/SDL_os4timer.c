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

#if defined(SDL_TIMER_AMIGAOS4) || defined(SDL_TIMERS_DISABLED)

#include "SDL_types.h"

#include <proto/exec.h>
#include <proto/timer.h>
#include <exec/execbase.h>
#include <devices/timer.h>
#include <libraries/dos.h>

#include "SDL_os4timer_c.h"

#include "../../thread/amigaos4/SDL_systhread_c.h"

#include "../../main/amigaos4/SDL_os4debug.h"

static struct TimerIFace *SDL2_ITimer;

static Uint64 OS4_StartTicks;
static ULONG OS4_TimerFrequency;

typedef struct OS4_ClockVal
{
    union
    {
        struct EClockVal cv;
        Uint64 ticks;
    } u;
} OS4_ClockVal;

// Initialized with the thread sub system
void OS4_InitTimerSubSystem(void)
{
    dprintf("Called\n");

    struct ExecBase *sysbase = (struct ExecBase *)IExec->Data.LibBase;
    struct Library *timerBase = (struct Library *)IExec->FindName(&sysbase->DeviceList, TIMERNAME);

    SDL2_ITimer = (struct TimerIFace *)IExec->GetInterface(timerBase, "main", 1, NULL);

    dprintf("ITimer %p\n", SDL2_ITimer);

    if (!SDL2_ITimer) {
        dprintf("Failed to get ITimer\n");
        return;
    }

    OS4_ClockVal value;
    OS4_TimerFrequency = SDL2_ITimer->ReadEClock(&value.u.cv);
    OS4_StartTicks = value.u.ticks;

    dprintf("Timer frequency %lu Hz\n", OS4_TimerFrequency);
}

void OS4_QuitTimerSubSystem(void)
{
    dprintf("Called\n");

    IExec->DropInterface((struct Interface *)SDL2_ITimer);
    SDL2_ITimer = NULL;
}

static void
OS4_TimerCleanup(OS4_TimerInstance *timer)
{
    if (!timer) {
        return;
    }

    if (timer->request) {
        if (timer->device == 0) {
            dprintf("Closing timer device\n");
            IExec->CloseDevice((struct IORequest *)timer->request);
            timer->device = -1;
        }

        dprintf("Freeing timer request %p\n", timer->request);
        IExec->FreeSysObject(ASOT_IOREQUEST, timer->request);
        timer->request = NULL;
    }

    if (timer->port) {
        dprintf("Freeing timer port %p\n", timer->port);
        IExec->FreeSysObject(ASOT_PORT, timer->port);
        timer->port = NULL;
    }
}

BOOL OS4_TimerCreate(OS4_TimerInstance *timer)
{
    if (!SDL2_ITimer) {
        dprintf("Timer subsystem not initialized\n");
        return FALSE;
    }

    dprintf("Creating timer %p for task %p\n", timer, IExec->FindTask(NULL));

    if (!timer) {
        return FALSE;
    }

    timer->requestSent = FALSE;
    timer->device = -1;
    timer->port = IExec->AllocSysObject(ASOT_PORT, NULL);

    if (!timer->port) {
        dprintf("Failed to allocate timer port\n");
        return FALSE;
    }

    timer->request = IExec->AllocSysObjectTags(ASOT_IOREQUEST,
                                               ASOIOR_ReplyPort, timer->port,
                                               ASOIOR_Size, sizeof(struct TimeRequest),
                                               TAG_DONE);

    if (!timer->request) {
        dprintf("Failed to allocate timer request\n");
        OS4_TimerCleanup(timer);
        return FALSE;
    }

    timer->device = IExec->OpenDevice(TIMERNAME, UNIT_WAITECLOCK, (struct IORequest *)timer->request, 0);

    if (timer->device) {
        dprintf("Failed to open timer.device\n");
        OS4_TimerCleanup(timer);
        return FALSE;
    }

    return TRUE;
}

void OS4_TimerDestroy(OS4_TimerInstance *timer)
{
    dprintf("Destroying timer %p for task %p\n", timer, IExec->FindTask(NULL));

    if (timer && timer->request && timer->requestSent) {
        if (!IExec->CheckIO((struct IORequest *)timer->request)) {
            IExec->AbortIO((struct IORequest *)timer->request);
        }
        IExec->WaitIO((struct IORequest *)timer->request);
        timer->requestSent = FALSE;
    }

    OS4_TimerCleanup(timer);
}

ULONG
OS4_TimerSetAlarm(OS4_TimerInstance *timer, Uint32 alarmTicks)
{
    if (!SDL2_ITimer) {
        dprintf("Timer subsystem not initialized\n");
        return 0;
    }

    // dprintf("Called for timer %p, ticks %u\n", timer, alarmTicks);

    if (timer && timer->request && timer->port) {
        const Uint64 seconds = alarmTicks / 1000;
        const Uint64 remainder = alarmTicks % 1000;

        OS4_ClockVal clock, now;

        SDL2_ITimer->ReadEClock(&now.u.cv);

        clock.u.ticks = seconds * OS4_TimerFrequency + remainder * OS4_TimerFrequency / 1000;
        clock.u.ticks += now.u.ticks;

        timer->request->Request.io_Command = TR_ADDREQUEST;
        timer->request->Time.Seconds = clock.u.cv.ev_hi;
        timer->request->Time.Microseconds = clock.u.cv.ev_lo;

        IExec->SetSignal(0, 1L << timer->port->mp_SigBit);
        IExec->SendIO((struct IORequest *)timer->request);
        timer->requestSent = TRUE;

        // Return the alarm signal for Wait() use
        return 1L << timer->port->mp_SigBit;
    }

    return 0;
}

void OS4_TimerClearAlarm(OS4_TimerInstance *timer)
{
    if (timer && timer->request && timer->requestSent) {
        if (!IExec->CheckIO((struct IORequest *)timer->request)) {
            IExec->AbortIO((struct IORequest *)timer->request);
        }
        IExec->WaitIO((struct IORequest *)timer->request);
        timer->requestSent = FALSE;
    }
}

BOOL OS4_TimerDelay(Uint32 ticks)
{
    OS4_TimerInstance *timer = OS4_ThreadGetTimer();
    OS4_TimerInstance temp;
    BOOL tempTimer = FALSE;

    if (!timer) {
        // Create timer for foreign threads
        if (!OS4_TimerCreate(&temp)) {
            dprintf("Failed to create timer\n");
            return FALSE;
        }

        timer = &temp;
        tempTimer = TRUE;
    }

    const ULONG alarmSig = OS4_TimerSetAlarm(timer, ticks);

    if (!alarmSig) {
        if (tempTimer) {
            OS4_TimerDestroy(&temp);
        }
        return FALSE;
    }

    const ULONG sigsReceived = IExec->Wait(alarmSig);

    OS4_TimerClearAlarm(timer);

    if (tempTimer) {
        OS4_TimerDestroy(&temp);
    }

    return (sigsReceived & alarmSig) == alarmSig;
}

Uint64
OS4_TimerGetTicks64(void)
{
    if (!SDL2_ITimer) {
        dprintf("Timer subsystem not initialized\n");
        return 0;
    }

    if (OS4_TimerFrequency == 0) {
        dprintf("Timer frequency is zero\n");
        return 0;
    }

    const Uint64 ticks = OS4_TimerGetCounter() - OS4_StartTicks;
    return (ticks / OS4_TimerFrequency) * 1000 + (ticks % OS4_TimerFrequency) * 1000 / OS4_TimerFrequency;
}

Uint64
OS4_TimerGetCounter(void)
{
    OS4_ClockVal value;

    if (!SDL2_ITimer) {
        dprintf("Timer subsystem not initialized\n");
        return 0;
    }

    SDL2_ITimer->ReadEClock(&value.u.cv);

    return value.u.ticks;
}

Uint64
OS4_TimerGetFrequency(void)
{
    if (OS4_TimerFrequency == 0) {
        dprintf("Timer frequency is zero\n");
    }

    return OS4_TimerFrequency;
}

#endif /* (SDL_TIMER_AMIGAOS4) || defined(SDL_TIMERS_DISABLED) */
