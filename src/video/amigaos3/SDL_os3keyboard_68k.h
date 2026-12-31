#ifndef SDL_os3keyboard_68k_h_
#define SDL_os3keyboard_68k_h_

#include <devices/inputevent.h>
#include <proto/keymap.h>
#include "SDL_os3keyboard.h"

#define OS3_NO_TEXT_QUALIFIERS (IEQUALIFIER_CONTROL | IEQUALIFIER_LCOMMAND | IEQUALIFIER_RCOMMAND)

/* Intuition owns the dead-key history in IAddress until ReplyMsg. */
static inline __attribute__((always_inline)) void OS3_MapText(struct Library *KeymapBase,
                                                             const struct IntuiMessage *imsg,
                                                             OS3_KeyText *msg)
{
    msg->NumChars = 0;
    if (KeymapBase &&
        !(imsg->Code & IECODE_UP_PREFIX) &&
        !(imsg->Qualifier & OS3_NO_TEXT_QUALIFIERS)) {
        struct InputEvent ie;
        LONG chars;

        ie.ie_NextEvent    = NULL;
        ie.ie_Class        = IECLASS_RAWKEY;
        ie.ie_SubClass     = 0;
        ie.ie_Code         = imsg->Code;
        ie.ie_Qualifier    = imsg->Qualifier;
        ie.ie_EventAddress = imsg->IAddress ? *(APTR *)imsg->IAddress : NULL;

        chars = MapRawKey(&ie, (STRPTR)msg->Chars, OS3_INPUT_CHARS, NULL);
        if (chars > 0) {
            msg->NumChars = (UBYTE)chars;
        }
    }
}

#endif /* SDL_os3keyboard_68k_h_ */
