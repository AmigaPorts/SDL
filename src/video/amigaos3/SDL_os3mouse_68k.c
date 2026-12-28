#pragma pack(push,2)
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/io.h>
#include <exec/memory.h>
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

#define OS3_GRAB_PRI     54
#define OS3_GRAB_SPEED   4
#define OS3_GRAB_SECONDS 3

typedef struct OS3_GrabBox {
    LONG MinX;
    LONG MinY;
    LONG MaxX;
    LONG MaxY;
} OS3_GrabBox;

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

OS3_HUNK0
static void OS3_GetGrabBox(const OS3_MouseGrab *grab, const struct Window *window, OS3_GrabBox *box)
{
    box->MinX = window->LeftEdge + window->BorderLeft;
    box->MinY = window->TopEdge + window->BorderTop;
    box->MaxX = window->LeftEdge + window->Width - window->BorderRight - 1;
    box->MaxY = window->TopEdge + window->Height - window->BorderBottom - 1;

    if (grab->Width > 0 && grab->Height > 0) {
        const LONG left   = box->MinX + grab->Left;
        const LONG top    = box->MinY + grab->Top;
        const LONG right  = left + grab->Width - 1;
        const LONG bottom = top + grab->Height - 1;

        if (left <= box->MaxX && right >= box->MinX && top <= box->MaxY && bottom >= box->MinY) {
            if (left > box->MinX) {
                box->MinX = left;
            }
            if (top > box->MinY) {
                box->MinY = top;
            }
            if (right < box->MaxX) {
                box->MaxX = right;
            }
            if (bottom < box->MaxY) {
                box->MaxY = bottom;
            }
        }
    }
}

OS3_HUNK0
static LONG OS3_KeepBetween(LONG value, LONG min, LONG max)
{
    if (value > max) {
        value = max;
    }
    return value < min ? min : value;
}

OS3_HUNK0
struct InputEvent *OS3_GrabHandler68k(struct InputEvent *list __asm__("a0"),
                                      OS3_MouseGrab *grab __asm__("a1"))
{
    const struct Window *window = grab->Window;
    int on = window && grab->Intuition->ActiveWindow == window;
    int area = 0, extras = 0, places = 0;
    struct InputEvent *ie, *next;
    OS3_GrabBox box;
    LONG x = 0, y = 0;

    if (on && list) {
        const ULONG now = list->ie_TimeStamp.tv_secs;

        if (grab->Alive) {
            grab->Alive   = 0;
            grab->Seconds = now;
        } else if ((LONG)(now - grab->Seconds) > OS3_GRAB_SECONDS) {
            on = 0;
        }
    }

    if (on && (grab->What & OS3_GRAB_AREA)) {
        LONG reach_x = 0, reach_y = 0;

        for (ie = list; ie; ie = ie->ie_NextEvent) {
            if (ie->ie_Class == IECLASS_RAWMOUSE && (ie->ie_Qualifier & IEQUALIFIER_RELATIVEMOUSE)) {
                reach_x += ie->ie_X < 0 ? -(LONG)ie->ie_X : ie->ie_X;
                reach_y += ie->ie_Y < 0 ? -(LONG)ie->ie_Y : ie->ie_Y;
            }
        }
        reach_x *= OS3_GRAB_SPEED;
        reach_y *= OS3_GRAB_SPEED;

        OS3_GetGrabBox(grab, window, &box);
        x = window->WScreen->MouseX;
        y = window->WScreen->MouseY;
        area = x - reach_x < box.MinX || x + reach_x > box.MaxX ||
               y - reach_y < box.MinY || y + reach_y > box.MaxY;
    }

    for (ie = list; ie; ie = next) {
        const UWORD code = ie->ie_Code;
        int moves;

        next = ie->ie_NextEvent;
        if (ie->ie_Class != IECLASS_RAWMOUSE) {
            continue;
        }
        moves = (ie->ie_Qualifier & IEQUALIFIER_RELATIVEMOUSE) && (area || ie->ie_X || ie->ie_Y);

        if (code != IECODE_NOBUTTON) {
            const UWORD button = (UWORD)(1 << (code & 3));
            struct InputEvent *click = ie;
            int as_key;

            if (code & IECODE_UP_PREFIX) {
                as_key = (grab->Held & button) != 0;
                grab->Held &= (UWORD)~button;
            } else {
                as_key = on && (grab->What & OS3_GRAB_BUTTONS);
                if (as_key) {
                    grab->Held |= button;
                }
            }
            if (moves && (as_key || area)) {
                if (extras < OS3_GRAB_EVENTS) {
                    click = &grab->Extra[extras++];
                    *click = *ie;
                    ie->ie_NextEvent = click;
                    ie->ie_Code      = IECODE_NOBUTTON;
                } else {
                    moves = 0;
                }
                click->ie_X = 0;
                click->ie_Y = 0;
            }
            if (as_key) {
                click->ie_Class        = IECLASS_RAWKEY;
                click->ie_SubClass     = 0;
                click->ie_Code         = (UWORD)(OS3_GRAB_KEY | code);
                click->ie_Qualifier   &= (UWORD)~IEQUALIFIER_RELATIVEMOUSE;
                click->ie_EventAddress = NULL;
            }
        }

        if (area && moves) {
            struct IEPointerPixel *place = &grab->Place[places];

            if (places < OS3_GRAB_EVENTS - 1) {
                places++;
            }
            x = OS3_KeepBetween(x + ie->ie_X, box.MinX, box.MaxX);
            y = OS3_KeepBetween(y + ie->ie_Y, box.MinY, box.MaxY);
            place->iepp_Screen     = window->WScreen;
            place->iepp_Position.X = (WORD)x;
            place->iepp_Position.Y = (WORD)y;

            ie->ie_Class        = IECLASS_NEWPOINTERPOS;
            ie->ie_SubClass     = IESUBCLASS_PIXEL;
            ie->ie_Qualifier   &= (UWORD)~IEQUALIFIER_RELATIVEMOUSE;
            ie->ie_EventAddress = (APTR)place;
        }
    }
    return list;
}

OS3_HUNK0
static LONG OS3_GrabCommand(struct ExecBase *SysBase, CONST_STRPTR device, UWORD command, APTR data)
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
ULONG OS3_GrabMouse68k(OS3_GrabJob *job __asm__("a0"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4L;
    struct Window *window = job->Window;
    OS3_MouseGrab *grab = job->Grab;

    if (!job->What) {
        if (grab) {
            grab->Window = NULL;
            if (OS3_GrabCommand(SysBase, job->Device, IND_REMHANDLER, &grab->Handler) == 0) {
                CloseLibrary((struct Library *)grab->Intuition);
                FreeVec(grab);
                grab = NULL;
            }
        }
        return (ULONG)grab;
    }

    if (!grab) {
        grab = (OS3_MouseGrab *)AllocVec(sizeof(*grab), MEMF_PUBLIC | MEMF_CLEAR);
        if (!grab) {
            return 0;
        }
        grab->Intuition = (struct IntuitionBase *)OpenLibrary(job->IntuitionLibrary, 37);
        grab->Handler.is_Node.ln_Type = NT_INTERRUPT;
        grab->Handler.is_Node.ln_Pri  = OS3_GRAB_PRI;
        grab->Handler.is_Node.ln_Name = (char *)job->Name;
        grab->Handler.is_Data         = grab;
        grab->Handler.is_Code         = (void (*)())job->Code;
        if (!grab->Intuition || OS3_GrabCommand(SysBase, job->Device, IND_ADDHANDLER, &grab->Handler) != 0) {
            if (grab->Intuition) {
                CloseLibrary((struct Library *)grab->Intuition);
            }
            FreeVec(grab);
            return 0;
        }
    }

    Forbid();
    grab->Window = window;
    grab->Left   = job->Left;
    grab->Top    = job->Top;
    grab->Width  = job->Width;
    grab->Height = job->Height;
    grab->What   = job->What;
    grab->Alive  = 1;
    Permit();

    if (job->What & OS3_GRAB_AREA) {
        const LONG x = window->WScreen->MouseX;
        const LONG y = window->WScreen->MouseY;
        OS3_GrabBox box;
        LONG new_x, new_y;

        OS3_GetGrabBox(grab, window, &box);
        new_x = OS3_KeepBetween(x, box.MinX, box.MaxX);
        new_y = OS3_KeepBetween(y, box.MinY, box.MaxY);
        if (new_x != x || new_y != y) {
            OS3_WarpMouse68k(window, job->Device, new_x - window->LeftEdge - window->BorderLeft,
                             new_y - window->TopEdge - window->BorderTop);
        }
    }
    return (ULONG)grab;
}
