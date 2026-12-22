#if defined(WARPUP)

#include <exec/types.h>
#include <exec/ports.h>
#include <exec/execbase.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <proto/exec.h>
#include <proto/keymap.h>

#include "SDL_wosevents.h"

#define WOS_NO_TEXT_QUALIFIERS (IEQUALIFIER_CONTROL | IEQUALIFIER_LCOMMAND | IEQUALIFIER_RCOMMAND)

__attribute__((section("startup")))
int WOS_GetInput68k(struct MsgPort *port __asm__("a0"),
                    WOS_InputMsg *msg __asm__("a1"),
                    struct Library *keymap __asm__("a2"),
                    int max __asm__("d0"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4L;
    struct Library *KeymapBase = keymap;
    struct IntuiMessage *imsg;
    int n = 0;

    while (n < max && (imsg = (struct IntuiMessage *)GetMsg(port)) != NULL) {
        msg->Class    = imsg->Class;
        msg->Code     = imsg->Code;
        msg->MouseX   = imsg->MouseX;
        msg->MouseY   = imsg->MouseY;
        msg->NumChars = 0;

        if (KeymapBase && imsg->Class == IDCMP_RAWKEY &&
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

    return n;
}

#endif /* WARPUP */
