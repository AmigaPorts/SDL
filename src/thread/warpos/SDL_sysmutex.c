#include "../../SDL_internal.h"

#if SDL_THREAD_WARPOS

#include "SDL_mutex.h"

#pragma pack(push,2)
#include <exec/types.h>
#include <exec/semaphores.h>
#include <powerpc/powerpc.h>
#include <powerpc/semaphoresPPC.h>
#include <powerpc/powerpc_protos.h>
#pragma pack(pop)

struct SDL_mutex
{
    struct SignalSemaphorePPC sem;
};

SDL_mutex *SDL_CreateMutex(void)
{
    SDL_mutex *mutex = (SDL_mutex *)SDL_calloc(1, sizeof(*mutex));

    if (!mutex) {
        SDL_OutOfMemory();
        return NULL;
    }
    if (!InitSemaphorePPC(&mutex->sem)) {
        SDL_free(mutex);
        SDL_SetError("InitSemaphorePPC failed");
        return NULL;
    }
    return mutex;
}

void SDL_DestroyMutex(SDL_mutex *mutex)
{
    if (mutex) {
        FreeSemaphorePPC(&mutex->sem);
        SDL_free(mutex);
    }
}

int SDL_LockMutex(SDL_mutex *mutex) SDL_NO_THREAD_SAFETY_ANALYSIS
{
    if (!mutex) {
        return SDL_SetError("Passed a NULL mutex");
    }
    ObtainSemaphorePPC(&mutex->sem);
    return 0;
}

int SDL_TryLockMutex(SDL_mutex *mutex)
{
    if (!mutex) {
        return SDL_SetError("Passed a NULL mutex");
    }
    if (AttemptSemaphorePPC(&mutex->sem) == ATTEMPT_SUCCESS) {
        return 0;
    }
    return SDL_MUTEX_TIMEDOUT;
}

int SDL_UnlockMutex(SDL_mutex *mutex) SDL_NO_THREAD_SAFETY_ANALYSIS
{
    if (!mutex) {
        return SDL_SetError("Passed a NULL mutex");
    }
    ReleaseSemaphorePPC(&mutex->sem);
    return 0;
}

#endif
