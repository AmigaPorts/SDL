#if defined(WARPUP)

#include <exec/types.h>
#include <exec/lists.h>
#include <exec/ports.h>
#include <exec/execbase.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <proto/exec.h>
#include "../amigaos3/SDL_os3keyboard_68k.h"
#include <proto/lowlevel.h>

#include "SDL_wosevents.h"
#include "../../joystick/amigaos3/SDL_os3stickmouse.h"
#include "../amigaos3/SDL_os3mouse_68k.h"

__attribute__((section("startup")))
int WOS_GetInput68k(struct MsgPort *port __asm__("a0"),
                    WOS_InputMsg *msg __asm__("a1"),
                    struct Library *keymap __asm__("a2"),
                    WOS_JoyRead *joy __asm__("a3"),
                    int max __asm__("d0"),
                    OS3_MouseGrab *grab __asm__("d1"),
                    struct MsgPort *drops __asm__("d2"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4L;
    struct IntuiMessage *imsg;
    int n = 0;

    if (grab) {
        grab->Alive = 1;
    }

    while (n < max && (imsg = (struct IntuiMessage *)GetMsg(port)) != NULL) {
        msg->Class    = imsg->Class;
        msg->Code     = imsg->Code;
        msg->MouseX   = imsg->MouseX;
        msg->MouseY   = imsg->MouseY;
        msg->Repeat   = (imsg->Qualifier & IEQUALIFIER_REPEAT) ? 1 : 0;

        if (imsg->Class == IDCMP_CHANGEWINDOW) {
            msg->MouseX = imsg->IDCMPWindow->LeftEdge;
            msg->MouseY = imsg->IDCMPWindow->TopEdge;
        }
        if (imsg->Class == IDCMP_RAWKEY && (imsg->Code & OS3_GRAB_KEY)) {
            msg->Class = IDCMP_MOUSEBUTTONS;
            msg->Code  = imsg->Code & (OS3_GRAB_KEY - 1);
        }

        if (msg->Class == IDCMP_RAWKEY) {
            OS3_MapText(keymap, imsg, &msg->Text);
        }

        ReplyMsg((struct Message *)imsg);
        msg++;
        n++;
    }

    if (joy) {
        struct Library *LowLevelBase = joy->LowLevelBase;
        ULONG i;

        for (i = 0; i < WOS_JOY_PORTS; i++) {
            if (joy->PortMask & (1UL << i)) {
                joy->State[i] = ReadJoyPort(i);
            }
        }
        if (joy->StickMouse && (joy->PortMask & 1UL)) {
            joy->State[0] = OS3_UpdateStickMouse(joy->StickMouse, joy->FocusWindow, joy->State[0]);
        }
    }

    return drops && !IsMsgPortEmpty(drops) ? n | WOS_INPUT_DROP : n;
}

#endif /* WARPUP */
