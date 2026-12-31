#include "SDL_warpos.h"
#pragma pack(push, 2)
#include <powerpc/powerpc.h>
#pragma pack(pop)

/* Use the startup object's runtime lists, without running its CLI entry
 * point or exiting the application's PPC task. */
extern struct DosLibrary *DOSBase;
extern APTR __initlist, __exitlist;
extern void callfuncs(APTR list, ULONG flag);

static void StartRuntime(struct Library *powerpc)
{
    struct PPCBase *ppc = (struct PPCBase *)powerpc;
    PowerPCBase = powerpc;
    SysBase = (struct ExecBase *)ppc->PPC_SysLib;
    DOSBase = (struct DosLibrary *)ppc->PPC_DosLib;
    callfuncs(&__initlist, ~0UL);
}

static void StopRuntime(void)
{
    SDL_Quit();
    callfuncs(&__exitlist, 0);
}

/* startupwos.o references main even when its entry point is unused. */
int main(void)
{
    return -1;
}

/* Deprecated entry points still occupy their original ABI slots. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
const SDL_WarpOSAPI SDL_WarpOSTable = {
    sizeof(SDL_WarpOSAPI), StartRuntime, StopRuntime,
#define SDL_DYNAPI_PROC(rc, fn, params, args, ret) fn,
#include "SDL_dynapi_procs.h"
#undef SDL_DYNAPI_PROC
};
#pragma GCC diagnostic pop
