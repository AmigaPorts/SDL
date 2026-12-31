#include "../../SDL_internal.h"

#if SDL_THREAD_WARPOS

#pragma pack(push,2)
#include <exec/types.h>
#include <exec/tasks.h>
#include <dos/dos.h>
#include <utility/tagitem.h>
#include <powerpc/powerpc.h>
#include <powerpc/tasksPPC.h>
#include <powerpc/powerpc_protos.h>
#pragma pack(pop)

#include "SDL_thread.h"
#include "../SDL_systhread.h"
#include "../SDL_thread_c.h"

#define WOS_THREAD_STACK_DEFAULT 100000
#define WOS_JOIN_POLL_US         250000

static void WOS_ThreadEntry(SDL_Thread *thread)
{
    WOS_Thread *rec = thread->handle;
    struct TaskPPC *waiter;

    SDL_RunThread(thread);

    rec->exited = 1;
    waiter = rec->waiter;
    if (waiter) {
        SignalPPC(waiter, SIGBREAKF_CTRL_F);
    }
    if (SDL_AtomicDecRef(&rec->refs)) {
        SDL_free(rec);
    }
}

int SDL_SYS_CreateThread(SDL_Thread *thread)
{
    struct TagItem tags[6];
    WOS_Thread *rec;
    ULONG stacksize = thread->stacksize ? (ULONG)thread->stacksize : WOS_THREAD_STACK_DEFAULT;

    rec = (WOS_Thread *)SDL_calloc(1, sizeof(*rec));
    if (!rec) {
        return SDL_OutOfMemory();
    }
    SDL_AtomicSet(&rec->refs, 2);
    thread->handle = rec;

    tags[0].ti_Tag = TASKATTR_CODE;      tags[0].ti_Data = (ULONG)WOS_ThreadEntry;
    tags[1].ti_Tag = TASKATTR_NAME;      tags[1].ti_Data = (ULONG)(thread->name ? thread->name : "SDL thread");
    tags[2].ti_Tag = TASKATTR_STACKSIZE; tags[2].ti_Data = stacksize;
    tags[3].ti_Tag = TASKATTR_R3;        tags[3].ti_Data = (ULONG)thread;
    tags[4].ti_Tag = TASKATTR_INHERITR2; tags[4].ti_Data = TRUE;
    tags[5].ti_Tag = TAG_DONE;           tags[5].ti_Data = 0;

    rec->task = CreateTaskPPC(tags);
    if (!rec->task) {
        thread->handle = NULL;
        SDL_free(rec);
        return SDL_SetError("CreateTaskPPC failed");
    }
    return 0;
}

void SDL_SYS_SetupThread(const char *name)
{
    (void)name;
}

SDL_threadID SDL_ThreadID(void)
{
    return (SDL_threadID)FindTaskPPC(NULL);
}

int SDL_SYS_SetThreadPriority(SDL_ThreadPriority priority)
{
    LONG nice;

    switch (priority) {
    case SDL_THREAD_PRIORITY_LOW:
        nice = 10;
        break;
    case SDL_THREAD_PRIORITY_HIGH:
        nice = -10;
        break;
    case SDL_THREAD_PRIORITY_TIME_CRITICAL:
        nice = -20;
        break;
    default:
        nice = 0;
        break;
    }
    SetNiceValue(FindTaskPPC(NULL), nice);
    return 0;
}

void SDL_SYS_WaitThread(SDL_Thread *thread)
{
    WOS_Thread *rec = thread->handle;

    if (!rec) {
        return;
    }
    rec->waiter = FindTaskPPC(NULL);
    while (!rec->exited) {
        WaitTime(SIGBREAKF_CTRL_F, WOS_JOIN_POLL_US);
    }
    thread->handle = NULL;
    if (SDL_AtomicDecRef(&rec->refs)) {
        SDL_free(rec);
    }
}

void SDL_SYS_DetachThread(SDL_Thread *thread)
{
    WOS_Thread *rec = thread->handle;

    if (rec && SDL_AtomicDecRef(&rec->refs)) {
        SDL_free(rec);
    }
}

#endif
