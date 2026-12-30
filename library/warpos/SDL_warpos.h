#ifndef SDL_warpos_h_
#define SDL_warpos_h_

#pragma pack(push, 2)
#include <exec/libraries.h>
#include <proto/exec.h>
#pragma pack(pop)
#include "SDL.h"
#include "SDL_syswm.h"
#include "SDL_vulkan.h"

typedef struct SDL_WarpOSAPI
{
    Uint32 size;
    void (*start)(struct Library *);
    void (*stop)(void);
#define SDL_DYNAPI_PROC(rc, fn, params, args, ret) rc (*fn) params;
#include "SDL_dynapi_procs.h"
#undef SDL_DYNAPI_PROC
} SDL_WarpOSAPI;

#pragma pack(push, 2)
typedef struct SDL_WarpOSBase
{
    struct Library lib;
    UWORD reserved;
    ULONG segment;
    ULONG magic;
    const SDL_WarpOSAPI *api;
} SDL_WarpOSBase;
#pragma pack(pop)

extern struct Library *PowerPCBase;

static inline SDL_WarpOSBase *SDL_WarpOSOpen(const char *path)
{
    SDL_WarpOSBase *base = (SDL_WarpOSBase *)OpenLibrary((STRPTR)path, SDL_MINOR_VERSION);
    if (base) {
        if (base->lib.lib_PosSize < sizeof(*base) || base->magic != 0x53445043 ||
            !base->api || base->api->size < sizeof(SDL_WarpOSAPI)) {
            CloseLibrary(&base->lib);
            return NULL;
        }
        base->api->start(PowerPCBase);
    }
    return base;
}

static inline void SDL_WarpOSClose(SDL_WarpOSBase *base)
{
    if (base) {
        base->api->stop();
        CloseLibrary(&base->lib);
    }
}

#endif
