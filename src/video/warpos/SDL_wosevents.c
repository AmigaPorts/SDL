#include "../../SDL_internal.h"

#if SDL_VIDEO_DRIVER_AMIGAOS3 && defined(WARPUP)

#pragma pack(push,2)
#include <exec/types.h>
#include <exec/ports.h>
#include <proto/exec.h>
#include <powerpc/powerpc.h>
#include <powerpc/powerpc_protos.h>
#pragma pack(pop)

#include "SDL_keyboard.h"
#include "../../events/SDL_keyboard_c.h"
#include "SDL_wosevents.h"

extern void WOS_GetInput68k(void);

static struct Library *keymap_base = NULL;

void WOS_InitInput(void)
{
    if (!keymap_base) {
        keymap_base = OpenLibrary((CONST_STRPTR)"keymap.library", 36UL);
    }
}

void WOS_QuitInput(void)
{
    if (keymap_base) {
        CloseLibrary(keymap_base);
        keymap_base = NULL;
    }
}

static int WOS_FetchInput(struct MsgPort *port, WOS_InputMsg *msgs, int max)
{
    struct PPCArgs args;

    args.PP_Code      = (APTR)WOS_GetInput68k;
    args.PP_Offset    = 0;
    args.PP_Flags     = 0;
    args.PP_Stack     = NULL;
    args.PP_StackSize = 0;
    args.PP_Regs[PPREG_A0] = (ULONG)port;
    args.PP_Regs[PPREG_A1] = (ULONG)msgs;
    args.PP_Regs[PPREG_A2] = SDL_IsTextInputActive() ? (ULONG)keymap_base : 0;
    args.PP_Regs[PPREG_D0] = (ULONG)max;

    if (Run68K(&args) != PPERR_SUCCESS) {
        return 0;
    }
    return (int)args.PP_Regs[PPREG_D0];
}

const WOS_InputMsg *WOS_NextInput(WOS_InputBatch *batch, struct MsgPort *port)
{
    if (batch->next == batch->count) {
        if (batch->count > 0 && batch->count < WOS_INPUT_MAX) {
            return NULL;
        }
        batch->next  = 0;
        batch->count = WOS_FetchInput(port, batch->msgs, WOS_INPUT_MAX);
        if (batch->count == 0) {
            return NULL;
        }
    }
    return &batch->msgs[batch->next++];
}

void WOS_SendText(const WOS_InputMsg *msg)
{
    char text[WOS_INPUT_CHARS * 2 + 1];
    int i, len = 0;

    for (i = 0; i < msg->NumChars; i++) {
        const UBYTE c = msg->Chars[i];

        if (c < 0x20 || (c >= 0x7F && c < 0xA0)) {
            return;
        }
        if (c < 0x80) {
            text[len++] = (char)c;
        } else {
            text[len++] = (char)(0xC0 | (c >> 6));
            text[len++] = (char)(0x80 | (c & 0x3F));
        }
    }
    if (len > 0) {
        text[len] = '\0';
        SDL_SendKeyboardText(text);
    }
}

#endif /* SDL_VIDEO_DRIVER_AMIGAOS3 && WARPUP */
