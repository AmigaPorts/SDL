#pragma pack(push,2)
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/io.h>
#include <exec/memory.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <proto/exec.h>

#include "SDL_os3stickmouse.h"
#pragma pack(pop)

#if defined(WARPUP)
#define OS3_HUNK0 __attribute__((section("startup")))
#else
#define OS3_HUNK0
#endif

#define OS3_HANDLER_PRI 55
#define OS3_STICK_STEPS 4

OS3_HUNK0
struct InputEvent *OS3_StickMouseHandler68k(struct InputEvent *list __asm__("a0"),
                                            OS3_StickMouse *sm __asm__("a1"))
{
    const UWORD counter = OS3_PortCounter();
    const BYTE dx = (BYTE)(counter - sm->Counter);
    const BYTE dy = (BYTE)((counter >> 8) - (sm->Counter >> 8));
    struct InputEvent *ie;
    int on;

    sm->Counter = counter;
    if (dx > OS3_STICK_STEPS || dx < -OS3_STICK_STEPS || dy > OS3_STICK_STEPS || dy < -OS3_STICK_STEPS) {
        if (sm->Fast) {
            sm->IsMouse = 1;
        }
        sm->Fast = 1;
    }
    on = sm->On && !sm->IsMouse && sm->Window && sm->Intuition->ActiveWindow == sm->Window;

    for (ie = list; ie; ie = ie->ie_NextEvent) {
        int eat = on;

        if (ie->ie_Class == IECLASS_TIMER) {
            sm->Fast = 0;
        }
        if (ie->ie_Class != IECLASS_RAWMOUSE) {
            continue;
        }
        if (ie->ie_Code != IECODE_NOBUTTON) {
            const UWORD button = (UWORD)(1 << (ie->ie_Code & 3));

            if (ie->ie_Code & IECODE_UP_PREFIX) {
                eat = (sm->Eaten & button) != 0;
                sm->Eaten &= (UWORD)~button;
            } else if (on) {
                sm->Eaten |= button;
            }
        }
        if (eat) {
            ie->ie_Class = IECLASS_NULL;
        }
    }
    return list;
}

OS3_HUNK0
static LONG OS3_InputCommand(struct ExecBase *SysBase, CONST_STRPTR device, UWORD command, APTR data)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *req = port ? (struct IOStdReq *)CreateIORequest(port, sizeof(struct IOStdReq)) : NULL;
    LONG error = -1;

    if (req && OpenDevice(device, 0, (struct IORequest *)req, 0) == 0) {
        req->io_Command = command;
        req->io_Data    = data;
        error = DoIO((struct IORequest *)req);
        CloseDevice((struct IORequest *)req);
    }
    if (req) {
        DeleteIORequest((struct IORequest *)req);
    }
    if (port) {
        DeleteMsgPort(port);
    }
    return error;
}

OS3_HUNK0
OS3_StickMouse *OS3_AddStickMouse68k(CONST_STRPTR device __asm__("a0"),
                                     CONST_STRPTR intuition __asm__("a1"),
                                     APTR handler __asm__("a2"),
                                     STRPTR name __asm__("a3"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4L;
    OS3_StickMouse *sm = (OS3_StickMouse *)AllocVec(sizeof(*sm), MEMF_PUBLIC | MEMF_CLEAR);

    if (!sm) {
        return NULL;
    }
    sm->Counter = OS3_PortCounter();
    sm->Intuition = (struct IntuitionBase *)OpenLibrary(intuition, 37);
    if (sm->Intuition) {
        sm->Handler.is_Node.ln_Type = NT_INTERRUPT;
        sm->Handler.is_Node.ln_Pri  = OS3_HANDLER_PRI;
        sm->Handler.is_Node.ln_Name = (char *)name;
        sm->Handler.is_Data         = sm;
        sm->Handler.is_Code         = (void (*)())handler;
        if (OS3_InputCommand(SysBase, device, IND_ADDHANDLER, &sm->Handler) == 0) {
            return sm;
        }
        CloseLibrary((struct Library *)sm->Intuition);
    }
    FreeVec(sm);
    return NULL;
}

OS3_HUNK0
void OS3_RemoveStickMouse68k(OS3_StickMouse *sm __asm__("a0"),
                             CONST_STRPTR device __asm__("a1"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4L;

    sm->On = 0;
    if (OS3_InputCommand(SysBase, device, IND_REMHANDLER, &sm->Handler) == 0) {
        CloseLibrary((struct Library *)sm->Intuition);
        FreeVec(sm);
    }
}
