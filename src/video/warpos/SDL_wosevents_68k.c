#if defined(WARPUP)

#include <exec/types.h>
#include <exec/lists.h>
#include <exec/ports.h>
#include <exec/execbase.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <proto/exec.h>
#include <proto/keymap.h>
#include <proto/lowlevel.h>

#include "SDL_wosevents.h"
#include "../../joystick/amigaos3/SDL_os3stickmouse.h"
#include "../amigaos3/SDL_os3mouse_68k.h"

#define WOS_NO_TEXT_QUALIFIERS (IEQUALIFIER_CONTROL | IEQUALIFIER_LCOMMAND | IEQUALIFIER_RCOMMAND)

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
    struct Library *KeymapBase = keymap;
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
        msg->NumChars = 0;

        if (imsg->Class == IDCMP_CHANGEWINDOW) {
            msg->MouseX = imsg->IDCMPWindow->LeftEdge;
            msg->MouseY = imsg->IDCMPWindow->TopEdge;
        }
        if (imsg->Class == IDCMP_RAWKEY && (imsg->Code & OS3_GRAB_KEY)) {
            msg->Class = IDCMP_MOUSEBUTTONS;
            msg->Code  = imsg->Code & (OS3_GRAB_KEY - 1);
        }

        if (KeymapBase && msg->Class == IDCMP_RAWKEY &&
            !(imsg->Code & IECODE_UP_PREFIX) &&
            !(imsg->Qualifier & WOS_NO_TEXT_QUALIFIERS)) {
            struct InputEvent ie;
            LONG chars;

            ie.ie_NextEvent    = NULL;
            ie.ie_Class        = IECLASS_RAWKEY;
            ie.ie_SubClass     = 0;
            ie.ie_Code         = imsg->Code;
            ie.ie_Qualifier    = imsg->Qualifier;
            ie.ie_EventAddress = imsg->IAddress ? *(APTR *)imsg->IAddress : NULL;

            chars = MapRawKey(&ie, (STRPTR)msg->Chars, WOS_INPUT_CHARS, NULL);
            if (chars > 0) {
                msg->NumChars = (UBYTE)chars;
            }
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
