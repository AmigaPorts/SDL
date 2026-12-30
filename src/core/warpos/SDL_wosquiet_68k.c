#if defined(WARPUP)

#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/io.h>
#include <dos/dosextens.h>
#include <proto/exec.h>
#include <proto/dos.h>

#include "SDL_wosquiet.h"

__attribute__((section("startup")))
ULONG WOS_Quiet68k(CONST_STRPTR name __asm__("a0"),
                   APTR arg __asm__("a1"),
                   ULONG what __asm__("d0"),
                   ULONG number __asm__("d1"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4L;
    struct Process *me = (struct Process *)FindTask(NULL);
    const BOOL process = me->pr_Task.tc_Node.ln_Type == NT_PROCESS;
    APTR window = NULL;
    ULONG result;

    if (process) {
        window = me->pr_WindowPtr;
        me->pr_WindowPtr = (APTR)-1L;
    }
    if (what == WOS_QUIET_LIBRARY) {
        result = (ULONG)OpenLibrary(name, number);
    } else if (what == WOS_QUIET_DEVICE) {
        result = OpenDevice(name, number, (struct IORequest *)arg, 0) == 0;
    } else {
        struct DosLibrary *DOSBase = (struct DosLibrary *)arg;
        const BPTR lock = CreateDir(name);

        result = lock || IoErr() == ERROR_OBJECT_EXISTS;
        if (lock) {
            UnLock(lock);
        }
    }
    if (process) {
        me->pr_WindowPtr = window;
    }
    return result;
}

#endif /* WARPUP */
