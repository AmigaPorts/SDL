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
#include "SDL_internal.h"

#if SDL_THREAD_AMIGAOS4

#include <SDL3/SDL_thread.h>
#include "../SDL_thread_c.h"
#include "../SDL_systhread.h"
#include "SDL_systhread_c.h"

#include "../../main/amigaos4/SDL_os4debug.h"
#include "../../video/amigaos4/SDL_os4library.h"

#include <proto/exec.h>
#include <proto/dos.h>

#define CHILD_SIGNAL SIGBREAKF_CTRL_D

typedef struct OS4_SafeList
{
    APTR mutex;
    struct MinList list;
} OS4_SafeList;

typedef struct OS4_ThreadNode
{
    struct MinNode node;
    struct Task *task;
    SDL_Thread *thread;
} OS4_ThreadNode;

typedef struct OS4_WaiterNode
{
    struct MinNode node;
    struct Task *task;
} OS4_WaiterNode;

typedef struct OS4_ThreadControl
{
    struct Task *mainTask;
    OS4_SafeList children;
    OS4_SafeList waiters;
} OS4_ThreadControl;

static OS4_TimerInstance* mainTimer; // For cleanup without SDL_Quit()
static OS4_ThreadControl control;

static SDL_TLSID tlsId;

static void OS4_TimerTLSDestructorCallback(void *value)
{
    if (!value) {
        dprintf("nullptr value\n");
        return;
    }

    if (value == mainTimer) {
        mainTimer = NULL;
    }

    OS4_TimerDestroy((OS4_TimerInstance *)value);

    SDL_free(value);
}

// Called from AMIGAOS4_INIT() constructor.
void OS4_InitThreadSubSystem(void)
{
    control.mainTask = IExec->FindTask(NULL);

    dprintf("Main task %p\n", control.mainTask);

    control.children.mutex = IExec->AllocSysObjectTags(ASOT_MUTEX, TAG_DONE);
    control.waiters.mutex = IExec->AllocSysObjectTags(ASOT_MUTEX, TAG_DONE);

    dprintf("Children mutex %p, waiters mutex %p\n", control.children.mutex, control.waiters.mutex);

    IExec->NewMinList((struct MinList *)&control.children.list);
    IExec->NewMinList((struct MinList *)&control.waiters.list);

    OS4_InitTimerSubSystem();
}

static bool OS4_WaitForChildThreads(void)
{
    // Signal known SDL threads
    IExec->MutexObtain(control.children.mutex);

    for (struct MinNode *iter = control.children.list.mlh_Head; iter->mln_Succ; iter = iter->mln_Succ) {
        OS4_ThreadNode *node = (OS4_ThreadNode *)iter;
        dprintf("Sending CTRL-C to %s\n", ((struct Node *)node->task)->ln_Name);
        IExec->Signal(node->task, SIGBREAKF_CTRL_C);
    }

    IExec->MutexRelease(control.children.mutex);

    // Wait 2 seconds for threads to quit
    int i;
    for (i = 0; i < 100; i++) {
        IExec->MutexObtain(control.children.mutex);

        if (IsMinListEmpty(&control.children.list)) {
            dprintf("No child threads left - proceed with SDL3 shutdown\n");
            IExec->MutexRelease(control.children.mutex);
            break;
        }

        IExec->MutexRelease(control.children.mutex);
        IDOS->Delay(1);
    }

    // Log hanging threads. They may crash when SDL is gone but at least user
    // should get a crash log then
    if (i == 100) {
#ifdef DEBUG
        IExec->MutexObtain(control.children.mutex);

        for (struct MinNode *iter = control.children.list.mlh_Head; iter->mln_Succ; iter = iter->mln_Succ) {
            OS4_ThreadNode *node = (OS4_ThreadNode *)iter;
            dprintf("%s didn't exit on time\n", ((struct Node *)node->task)->ln_Name);
        }

        IExec->MutexRelease(control.children.mutex);
#endif
        return false;
    }

    return true;
}

// Called from AMIGAOS4_QUIT() destructor function.
void OS4_QuitThreadSubSystem(void)
{
    struct Task *task = IExec->FindTask(NULL);

    dprintf("Called from task %p\n", task);

    const bool success = OS4_WaitForChildThreads();

    if (mainTimer && control.mainTask == task) {
        dprintf("Destroy main task's timer\n");
        OS4_TimerDestroy(mainTimer);
        SDL_free(mainTimer);
        mainTimer = NULL;
    }

    OS4_QuitTimerSubSystem();

    if (!success) {
        dprintf("Thread control mutexes will not be freed\n");
        return;
    }

    dprintf("Freeing mutexes\n");

    IExec->FreeSysObject(ASOT_MUTEX, control.children.mutex);
    IExec->FreeSysObject(ASOT_MUTEX, control.waiters.mutex);

    control.children.mutex = NULL;
    control.waiters.mutex = NULL;

    dprintf("All done\n");
}

static LONG
OS4_RunThread(STRPTR args, int32 length, APTR execbase)
{
#ifdef DEBUG
    struct Task *thisTask = IExec->FindTask(NULL);
#endif

    OS4_ThreadNode *node = (OS4_ThreadNode *)IDOS->GetEntryData();

    dprintf("Entry data %p\n", node);

    if (!node) {
        dprintf("Failed to get thread node\n");
        return RETURN_ERROR;
    }

    dprintf("This task %p, node %p, SDL_Thread %p\n", thisTask, node, node->thread);

    SDL_RunThread(node->thread);

    return RETURN_OK;
}

static void
OS4_ExitThread(int32 returnCode, int32 finalData)
{
#ifdef DEBUG
    struct Task *thisTask = IExec->FindTask(NULL);
#endif

    dprintf("Called from task %p, finalData %p\n", thisTask, (void *)finalData);

    // Find task node for removal

    OS4_ThreadNode *target = (OS4_ThreadNode *)finalData;
    OS4_ThreadNode *node = NULL;

    IExec->MutexObtain(control.children.mutex);

    if (IsMinListEmpty(&control.children.list)) {
        // This should never happen
        dprintf("Children list is empty\n");
    } else {
        for (struct MinNode *iter = control.children.list.mlh_Head; iter->mln_Succ; iter = iter->mln_Succ) {
            if (target == (OS4_ThreadNode *)iter) {
                node = (OS4_ThreadNode *)iter;
                break;
            }
        }
    }

    dprintf("Removing node %p from children list\n", node);

    if (!node) {
        IExec->MutexRelease(control.children.mutex);
        return;
    }

    IExec->Remove((struct Node *)node);

    dprintf("Signalling waiters\n");

    IExec->MutexObtain(control.waiters.mutex);

    if (IsMinListEmpty(&control.waiters.list)) {
        dprintf("Waiters list is empty\n");
    } else {
        for (struct MinNode *iter = control.waiters.list.mlh_Head; iter->mln_Succ; iter = iter->mln_Succ) {
            // dprintf("iter %p, sending CHILD_SIGNAL\n", iter);
            IExec->Signal(((OS4_WaiterNode *)iter)->task, CHILD_SIGNAL);
        }
    }

    IExec->MutexRelease(control.waiters.mutex);

    IExec->FreeVec(node);

    dprintf("Exiting\n");

    // Hold the mutex until end, to prevent parent task shutting down the thread subsystem
    IExec->MutexRelease(control.children.mutex);
}

bool SDL_SYS_CreateThread(SDL_Thread *thread,
                          SDL_FunctionPointer pfnBeginThread,
                          SDL_FunctionPointer pfnEndThread)
{
    if (!control.children.mutex) {
        // Workaround for potential calls after SDL_Quit() (testautomation_subsystems)
        return SDL_SetError("Thread subsystem not initialized");
    }

    char nameBuffer[128];
    struct Task *thisTask = IExec->FindTask(NULL);

    OS4_ThreadNode *node = IExec->AllocVecTags(sizeof(OS4_ThreadNode),
                                               AVT_ClearWithValue, 0,
                                               TAG_DONE);

    if (!node) {
        return SDL_SetError("Failed to allocate thread node");
    }

    dprintf("Node %p\n", node);

    BPTR inputStream = IDOS->DupFileHandle(IDOS->Input());
    BPTR outputStream = IDOS->DupFileHandle(IDOS->Output());
    BPTR errorStream = IDOS->DupFileHandle(IDOS->ErrorOutput());

    SDL_snprintf(nameBuffer, sizeof(nameBuffer), "SDL thread %s (%p)", thread->name, thread);

    node->thread = thread;

    const int32 stackSize = thread->stacksize ? thread->stacksize : 64 * 1024;

    IExec->MutexObtain(control.children.mutex);

    struct Process *child = IDOS->CreateNewProcTags(
        NP_Child, TRUE,
        NP_Entry, OS4_RunThread,
        NP_EntryData, node,
        NP_FinalCode, OS4_ExitThread,
        NP_FinalData, node,
        NP_Input, inputStream,
        NP_CloseInput, inputStream != ZERO,
        NP_Output, outputStream,
        NP_CloseOutput, outputStream != ZERO,
        NP_Error, errorStream,
        NP_CloseError, errorStream != ZERO,
        NP_Name, nameBuffer,
        NP_Priority, thisTask->tc_Node.ln_Pri,
        NP_StackSize, stackSize,
        TAG_DONE);

    if (!child) {
        IExec->MutexRelease(control.children.mutex);
        IExec->FreeVec(node);
        IDOS->Close(inputStream);
        IDOS->Close(outputStream);
        IDOS->Close(errorStream);
        return SDL_SetError("Failed to create a new thread '%s'", thread->name);
    }

    node->task = (struct Task *)child;

    dprintf("Node %p, SDL_Thread %p, task %p\n", node, node->thread, node->task);

    IExec->AddTail((struct List *)&control.children.list, (struct Node *)node);
    IExec->MutexRelease(control.children.mutex);

    dprintf("Created new thread '%s' (task %p, stack size %ld)\n", thread->name, child, stackSize);

    return true;
}

void SDL_SYS_SetupThread(const char *name)
{
    // dprintf("Called for '%s'\n", name);
}

SDL_ThreadID
SDL_GetCurrentThreadID(void)
{
    return (SDL_ThreadID)(Uint32)IExec->FindTask(NULL);
}

bool SDL_SYS_SetThreadPriority(SDL_ThreadPriority priority)
{
    int value;

    switch (priority) {
    case SDL_THREAD_PRIORITY_LOW:
        value = -5;
        break;
    case SDL_THREAD_PRIORITY_HIGH:
        value = 5;
        break;
    case SDL_THREAD_PRIORITY_TIME_CRITICAL:
        value = 10;
        break;
    default:
        value = 0;
        break;
    }

    struct Task *task = IExec->FindTask(NULL);
#ifdef DEBUG
    const BYTE old =
#endif
        IExec->SetTaskPri(task, value);

    dprintf("Changed task %p priority from %d to %d\n", task, old, value);

    return true;
}

static bool
OS4_StartJoining(OS4_WaiterNode *waiterNode, SDL_Thread *thread)
{
    bool found = false;

    // dprintf("Start\n");

    IExec->MutexObtain(control.children.mutex);

    if (IsMinListEmpty(&control.children.list)) {
        dprintf("Children list is empty\n");
    } else {
        for (struct MinNode *iter = control.children.list.mlh_Head; iter->mln_Succ; iter = iter->mln_Succ) {
            if (((OS4_ThreadNode *)iter)->thread == thread) {
                found = true;
                IExec->MutexObtain(control.waiters.mutex);
                IExec->AddTail((struct List *)&control.waiters.list, (struct Node *)waiterNode);
                IExec->MutexRelease(control.waiters.mutex);
                break;
            }
        }
    }

    IExec->MutexRelease(control.children.mutex);

    // dprintf("End\n");

    return found;
}

static void
OS4_StopJoining(OS4_WaiterNode *node)
{
    // dprintf("Start\n");
    IExec->MutexObtain(control.waiters.mutex);
    IExec->Remove((struct Node *)node);
    IExec->MutexRelease(control.waiters.mutex);
    // dprintf("End\n");
}

void SDL_SYS_WaitThread(SDL_Thread *thread)
{
    dprintf("Waiting for '%s'\n", thread->name);

    OS4_WaiterNode node;
    node.task = IExec->FindTask(NULL);

    while (true) {
        const bool found = OS4_StartJoining(&node, thread);

        if (found) {
            IExec->Wait(CHILD_SIGNAL);

            OS4_StopJoining(&node);

            dprintf("Some child thread terminated\n");
        } else {
            dprintf("Thread '%s' doesn't exist\n", thread->name);
            return;
        }
    }
}

void SDL_SYS_DetachThread(SDL_Thread *thread)
{
    dprintf("Called for '%s'\n", thread->name);

    // NOTE: not removing from child thread list because child tasks should exit
    // before their parent (NP_Child, TRUE)
}

OS4_TimerInstance *
OS4_ThreadGetTimer(void)
{
    struct Task *task = IExec->FindTask(NULL);

    // Check if we have a timer already

    OS4_TimerInstance *timer = (OS4_TimerInstance *)SDL_GetTLS(&tlsId);

    if (timer && timer->port) {
        if (timer->port->mp_SigTask == task) {
            // dprintf("Timer %p\n", timer);
            return timer;
        }

        dprintf("Task mismatch\n");
        return NULL;
    }

    // Identify running task

    bool sdlThread = false;

    if (task == control.mainTask) {
        sdlThread = true;
    } else {
        IExec->MutexObtain(control.children.mutex);

        if (IsMinListEmpty(&control.children.list)) {
            dprintf("Children list is empty\n");
        } else {
            for (struct MinNode *iter = control.children.list.mlh_Head; iter->mln_Succ; iter = iter->mln_Succ) {
                OS4_ThreadNode *node = (OS4_ThreadNode *)iter;
                if (node->task == task) {
                    sdlThread = true;
                    break;
                }
            }
        }

        IExec->MutexRelease(control.children.mutex);
    }

    // Create timer for each SDL thread

    if (sdlThread) {
        timer = SDL_calloc(1, sizeof(OS4_TimerInstance));

        if (!timer) {
            dprintf("Failed to allocate timer\n");
            return NULL;
        }

        if (!OS4_TimerCreate(timer)) {
            SDL_free(timer);
            return NULL;
        }

        if (!SDL_SetTLS(&tlsId, timer, OS4_TimerTLSDestructorCallback)) {
            dprintf("Failed to set thread-local storage\n");
            OS4_TimerDestroy(timer);
            SDL_free(timer);
            return NULL;
        }

        if (task == control.mainTask) {
            mainTimer = timer;
        }

        return timer;
    }

    // Foreign tasks will get temporary timers

    dprintf("Task %p is not SDL task\n", task);

    return NULL;
}

bool SDL_SYS_GetCurrentThreadName(char *buf, int buflen)
{
    struct Task *me = IExec->FindTask(NULL);
    const char *name = ((struct Node *)me)->ln_Name;

    if (!name || name[0] == '\0') {
        dprintf("Task %p name is NULL or empty\n", me);
        return false;
    }

    SDL_snprintf(buf, buflen, "%s", name);

    dprintf("%s\n", buf);

    return true;
}

#endif // SDL_THREAD_AMIGAOS4
