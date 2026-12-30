#pragma pack(push,2)
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/io.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#pragma pack(pop)

#include "SDL_os3mouse_68k.h"

#if defined(WARPUP)
#define OS3_HUNK0 __attribute__((section("startup")))
#else
#define OS3_HUNK0
#endif

#define OS3_DELTA_QUEUE 100

OS3_HUNK0
ULONG OS3_WarpMouse68k(struct Window *window __asm__("a0"),
                       CONST_STRPTR device __asm__("a1"),
                       LONG x __asm__("d0"),
                       LONG y __asm__("d1"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4L;
    struct MsgPort *port;
    struct IOStdReq *req;
    struct InputEvent event;
    struct IEPointerPixel pos;
    ULONG moved = 0;

    if (!(window->Flags & WFLG_WINDOWACTIVE)) {
        return 0;
    }
    port = CreateMsgPort();
    req = port ? (struct IOStdReq *)CreateIORequest(port, sizeof(struct IOStdReq)) : NULL;
    if (req && OpenDevice(device, 0, (struct IORequest *)req, 0) == 0) {
        pos.iepp_Screen     = window->WScreen;
        pos.iepp_Position.X = (WORD)(window->LeftEdge + window->BorderLeft + x);
        pos.iepp_Position.Y = (WORD)(window->TopEdge + window->BorderTop + y);

        event.ie_NextEvent    = NULL;
        event.ie_Class        = IECLASS_NEWPOINTERPOS;
        event.ie_SubClass     = IESUBCLASS_PIXEL;
        event.ie_Code         = IECODE_NOBUTTON;
        event.ie_Qualifier    = 0;
        event.ie_EventAddress = (APTR)&pos;

        req->io_Command = IND_WRITEEVENT;
        req->io_Data    = (APTR)&event;
        req->io_Length  = sizeof(event);
        moved = DoIO((struct IORequest *)req) == 0;
        CloseDevice((struct IORequest *)req);
    }
    if (req) {
        DeleteIORequest((struct IORequest *)req);
    }
    if (port) {
        DeleteMsgPort(port);
    }
    return moved;
}

OS3_HUNK0
ULONG OS3_SetDeltaMoves68k(struct Window *window __asm__("a0"),
                           APTR intuition __asm__("a1"),
                           LONG on __asm__("d0"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4L;
    struct IntuitionBase *IntuitionBase = (struct IntuitionBase *)intuition;
    struct Node *node, *next;
    ULONG flags, changed;

    if (!window->UserPort) {
        return 0;
    }
    Forbid();
    for (node = window->UserPort->mp_MsgList.lh_Head; (next = node->ln_Succ) != NULL; node = next) {
        const struct IntuiMessage *msg = (const struct IntuiMessage *)node;

        if (msg->Class == IDCMP_MOUSEMOVE && msg->IDCMPWindow == window) {
            Remove(node);
            ReplyMsg((struct Message *)node);
        }
    }
    flags = window->IDCMPFlags & ~(ULONG)IDCMP_DELTAMOVE;
    if (on) {
        flags |= IDCMP_DELTAMOVE;
    }
    SetMouseQueue(window, on ? OS3_DELTA_QUEUE : DEFAULTMOUSEQUEUE);
    changed = ModifyIDCMP(window, flags) ? 1 : 0;
    Permit();
    return changed;
}
