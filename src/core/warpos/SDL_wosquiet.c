#include "../../SDL_internal.h"

#if defined(WARPUP)

#pragma pack(push,2)
#include <exec/types.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <powerpc/powerpc.h>
#include <powerpc/powerpc_protos.h>
#pragma pack(pop)

#include "SDL_wosquiet.h"

extern void WOS_Quiet68k(void);

static ULONG WOS_CallQuiet(ULONG what, const char *name, APTR arg, ULONG number)
{
    struct PPCArgs args;

    args.PP_Code      = (APTR)WOS_Quiet68k;
    args.PP_Offset    = 0;
    args.PP_Flags     = 0;
    args.PP_Stack     = NULL;
    args.PP_StackSize = 0;
    args.PP_Regs[PPREG_A0] = (ULONG)name;
    args.PP_Regs[PPREG_A1] = (ULONG)arg;
    args.PP_Regs[PPREG_D0] = what;
    args.PP_Regs[PPREG_D1] = number;
    return Run68K(&args) == PPERR_SUCCESS ? args.PP_Regs[PPREG_D0] : 0;
}

struct Library *WOS_OpenLibraryQuiet(const char *name, unsigned long version)
{
    return (struct Library *)WOS_CallQuiet(WOS_QUIET_LIBRARY, name, NULL, version);
}

int WOS_OpenDeviceQuiet(const char *name, unsigned long unit, struct IORequest *request)
{
    return (int)WOS_CallQuiet(WOS_QUIET_DEVICE, name, request, unit);
}

int WOS_CreateDrawerQuiet(const char *name)
{
    return (int)WOS_CallQuiet(WOS_QUIET_DRAWER, name, DOSBase, 0);
}

#endif /* WARPUP */
