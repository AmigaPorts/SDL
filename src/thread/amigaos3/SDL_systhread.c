/*
  SDL2 Threading -- AmigaOS 3.x via Exec Tasks / DOS Processes

  Thread creation via CreateNewProc(), synchronization via signals.

  WaitThread design (based on ADCD III-17 SIGF_SINGLE pattern and
  SDL2 OS4 port's signal-based approach):

  - Parent allocates a signal bit and stores it + its task pointer
    in the SDL_Thread struct (accessible to child via tc_UserData).
  - Child calls SDL_RunThread(), then signals the parent before exiting.
  - Parent Wait()s on that signal bit -- no polling, no reading freed memory.
*/

#include "../../SDL_internal.h"

#if SDL_THREAD_AMIGAOS3

#include "SDL_thread.h"
#include "../SDL_systhread.h"
#include "../SDL_thread_c.h"

#ifdef WARPUP
#pragma pack(push,2)
#endif
#include <proto/exec.h>
#include <proto/dos.h>
#include <exec/memory.h>
#include <exec/tasks.h>
#include <dos/dostags.h>
#include <dos/dosextens.h>
#ifdef WARPUP
#pragma pack(pop)
#endif

#include "../../audio/amigaos3/SDL_os3debug.h"

typedef struct {
    struct Task *waiter;
    ULONG waiter_mask;
    SDL_bool finished;
    SDL_bool detached;
} OS3_ThreadData;

static void OS3_ThreadEntry(void)
{
    struct Task *me = FindTask(NULL);
    SDL_Thread *thread = (SDL_Thread *)me->tc_UserData;
    OS3_ThreadData *td = (OS3_ThreadData *)thread->handle;

    SDL_RunThread(thread);

    Forbid();
    if (td->detached) {
        FreeVec(td);
    } else {
        td->finished = SDL_TRUE;
        if (td->waiter) {
            Signal(td->waiter, td->waiter_mask);
        }
    }
}

int SDL_SYS_CreateThread(SDL_Thread *thread)
{
    struct Process *proc;
    OS3_ThreadData *td;
    char name[64];

    td = (OS3_ThreadData *)AllocVec(sizeof(*td), MEMF_PUBLIC | MEMF_CLEAR);
    if (!td) {
        return SDL_OutOfMemory();
    }

    /* Store in thread->handle so both parent and child can access it */
    thread->handle = (SYS_ThreadHandle)td;

    SDL_snprintf(name, sizeof(name), "SDL_%s", thread->name ? thread->name : "thread");

    /* Forbid() prevents task switching so the new process cannot run
       OS3_ThreadEntry before we set tc_UserData. Without this, the new
       process may read tc_UserData as NULL and exit immediately, causing
       SDL2's startup semaphore wait to deadlock.
       See ADCD ch.22: signals are task-relative. */
    Forbid();

    proc = CreateNewProcTags(
        NP_Entry, (ULONG)OS3_ThreadEntry,
        NP_Name, (ULONG)name,
        NP_StackSize, (ULONG)(thread->stacksize ? thread->stacksize : 32768),
        NP_Priority, 0,
        NP_Input, 0,     /* No I/O for threads */
        NP_Output, 0,
        NP_CloseInput, FALSE,
        NP_CloseOutput, FALSE,
        TAG_DONE
    );

    if (proc == NULL) {
        Permit();
        FreeVec(td);
        thread->handle = NULL;
        return SDL_SetError("CreateNewProc failed");
    }

    /* Store SDL_Thread pointer in the new task's tc_UserData
       so OS3_ThreadEntry can retrieve it. */
    proc->pr_Task.tc_UserData = (APTR)thread;

    DLOG("CreateThread: proc=%p name=%s", (void *)proc, name);

    Permit(); /* now the child can run and find tc_UserData set */

    return 0;
}

void SDL_SYS_SetupThread(const char *name)
{
    /* Called inside the new thread after startup.
       On AmigaOS, the process name was already set via NP_Name. */
    (void)name;
}

int SDL_SYS_SetThreadPriority(SDL_ThreadPriority priority)
{
    struct Task *task = FindTask(NULL);
    BYTE pri;

    switch (priority) {
    case SDL_THREAD_PRIORITY_LOW:
        pri = -5;
        break;
    case SDL_THREAD_PRIORITY_NORMAL:
        pri = 0;
        break;
    case SDL_THREAD_PRIORITY_HIGH:
        pri = 5;
        break;
    case SDL_THREAD_PRIORITY_TIME_CRITICAL:
        pri = 10;
        break;
    default:
        pri = 0;
        break;
    }

    SetTaskPri(task, pri);
    return 0;
}

void SDL_SYS_WaitThread(SDL_Thread *thread)
{
    OS3_ThreadData *td = (OS3_ThreadData *)thread->handle;
    BYTE sigbit;

    if (td == NULL) {
        return;
    }

    sigbit = AllocSignal(-1);
    if (sigbit == -1) {
        while (!*(volatile SDL_bool *)&td->finished) {
            Delay(1);
        }
    } else {
        Forbid();
        td->waiter_mask = 1UL << sigbit;
        td->waiter = FindTask(NULL);
        while (!*(volatile SDL_bool *)&td->finished) {
            Wait(td->waiter_mask);
        }
        Permit();
        FreeSignal(sigbit);
    }

    Delay(1);

    FreeVec(td);
    thread->handle = NULL;
}

void SDL_SYS_DetachThread(SDL_Thread *thread)
{
    OS3_ThreadData *td = (OS3_ThreadData *)thread->handle;

    if (td != NULL) {
        Forbid();
        if (td->finished) {
            FreeVec(td);
        } else {
            td->detached = SDL_TRUE;
        }
        Permit();
    }
    thread->handle = NULL;
}

SDL_threadID SDL_ThreadID(void)
{
    /* Return the current task pointer as the thread ID.
       This is unique per task and stable for its lifetime. */
    return (SDL_threadID)(ULONG)FindTask(NULL);
}

#endif /* SDL_THREAD_AMIGAOS3 */
