#ifndef SDL_systhread_c_h_warpos
#define SDL_systhread_c_h_warpos

#include "../../SDL_internal.h"
#include "SDL_atomic.h"

struct TaskPPC;

typedef struct WOS_Thread
{
    struct TaskPPC *task;
    struct TaskPPC *volatile waiter;
    volatile int exited;
    SDL_atomic_t refs;
} WOS_Thread;

typedef WOS_Thread *SYS_ThreadHandle;

#endif
