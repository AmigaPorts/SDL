#include "../../SDL_internal.h"

#if SDL_THREAD_WARPOS

#include "SDL_thread.h"

#pragma pack(push,2)
#include <exec/types.h>
#include <exec/tasks.h>
#include <exec/semaphores.h>
#include <devices/timer.h>
#include <powerpc/powerpc.h>
#include <powerpc/tasksPPC.h>
#include <powerpc/semaphoresPPC.h>
#include <powerpc/powerpc_protos.h>
#pragma pack(pop)

#define WOS_SEM_CHUNK_US 4000000UL

typedef struct WOS_SemWaiter
{
    struct WOS_SemWaiter *next;
    struct TaskPPC *task;
    ULONG sigmask;
    volatile int woken;
} WOS_SemWaiter;

struct SDL_semaphore
{
    struct SignalSemaphorePPC lock;
    Uint32 count;
    WOS_SemWaiter *head;
    WOS_SemWaiter *tail;
};

static Uint64 WOS_NowUS(void)
{
    struct timeval tv;

    GetSysTimePPC(&tv);
    return ((Uint64)tv.tv_secs * 1000000) + tv.tv_micro;
}

static void WOS_Unlink(SDL_sem *sem, WOS_SemWaiter *w)
{
    WOS_SemWaiter *prev = NULL;
    WOS_SemWaiter *cur = sem->head;

    while (cur && cur != w) {
        prev = cur;
        cur = cur->next;
    }
    if (!cur) {
        return;
    }
    if (prev) {
        prev->next = cur->next;
    } else {
        sem->head = cur->next;
    }
    if (sem->tail == cur) {
        sem->tail = prev;
    }
}

SDL_sem *SDL_CreateSemaphore(Uint32 initial_value)
{
    SDL_sem *sem = (SDL_sem *)SDL_calloc(1, sizeof(*sem));

    if (!sem) {
        SDL_OutOfMemory();
        return NULL;
    }
    if (!InitSemaphorePPC(&sem->lock)) {
        SDL_free(sem);
        SDL_SetError("InitSemaphorePPC failed");
        return NULL;
    }
    sem->count = initial_value;
    return sem;
}

void SDL_DestroySemaphore(SDL_sem *sem)
{
    if (sem) {
        FreeSemaphorePPC(&sem->lock);
        SDL_free(sem);
    }
}

int SDL_SemTryWait(SDL_sem *sem)
{
    int result = SDL_MUTEX_TIMEDOUT;

    if (!sem) {
        return SDL_InvalidParamError("sem");
    }
    ObtainSemaphorePPC(&sem->lock);
    if (sem->count > 0) {
        sem->count--;
        result = 0;
    }
    ReleaseSemaphorePPC(&sem->lock);
    return result;
}

int SDL_SemWaitTimeout(SDL_sem *sem, Uint32 timeout)
{
    WOS_SemWaiter w;
    LONG sigbit;
    Uint64 deadline = 0;
    int result;

    if (!sem) {
        return SDL_InvalidParamError("sem");
    }

    ObtainSemaphorePPC(&sem->lock);
    if (sem->count > 0) {
        sem->count--;
        ReleaseSemaphorePPC(&sem->lock);
        return 0;
    }
    if (timeout == 0) {
        ReleaseSemaphorePPC(&sem->lock);
        return SDL_MUTEX_TIMEDOUT;
    }

    sigbit = AllocSignalPPC(-1);
    if (sigbit == -1) {
        ReleaseSemaphorePPC(&sem->lock);
        return SDL_SetError("AllocSignalPPC failed");
    }
    if (timeout != SDL_MUTEX_MAXWAIT) {
        deadline = WOS_NowUS() + ((Uint64)timeout * 1000);
    }

    w.next = NULL;
    w.task = FindTaskPPC(NULL);
    w.sigmask = 1UL << sigbit;
    w.woken = 0;
    if (sem->tail) {
        sem->tail->next = &w;
    } else {
        sem->head = &w;
    }
    sem->tail = &w;

    for (;;) {
        ULONG wait_us = WOS_SEM_CHUNK_US;

        if (w.woken) {
            result = 0;
            break;
        }
        if (timeout != SDL_MUTEX_MAXWAIT) {
            Uint64 now = WOS_NowUS();
            if (now >= deadline) {
                WOS_Unlink(sem, &w);
                result = SDL_MUTEX_TIMEDOUT;
                break;
            }
            if ((deadline - now) < wait_us) {
                wait_us = (ULONG)(deadline - now);
            }
        }
        ReleaseSemaphorePPC(&sem->lock);
        WaitTime(w.sigmask, wait_us);
        ObtainSemaphorePPC(&sem->lock);
    }
    ReleaseSemaphorePPC(&sem->lock);

    SetSignalPPC(0, w.sigmask);
    FreeSignalPPC(sigbit);
    return result;
}

int SDL_SemWait(SDL_sem *sem)
{
    return SDL_SemWaitTimeout(sem, SDL_MUTEX_MAXWAIT);
}

Uint32 SDL_SemValue(SDL_sem *sem)
{
    Uint32 value;

    if (!sem) {
        SDL_InvalidParamError("sem");
        return 0;
    }
    ObtainSemaphorePPC(&sem->lock);
    value = sem->count;
    ReleaseSemaphorePPC(&sem->lock);
    return value;
}

int SDL_SemPost(SDL_sem *sem)
{
    WOS_SemWaiter *w;

    if (!sem) {
        return SDL_InvalidParamError("sem");
    }
    ObtainSemaphorePPC(&sem->lock);
    w = sem->head;
    if (w) {
        sem->head = w->next;
        if (!sem->head) {
            sem->tail = NULL;
        }
        w->woken = 1;
        SignalPPC(w->task, w->sigmask);
    } else {
        sem->count++;
    }
    ReleaseSemaphorePPC(&sem->lock);
    return 0;
}

#endif
