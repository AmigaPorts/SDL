#include "../../SDL_internal.h"

#if SDL_VIDEO_DRIVER_AMIGAOS3 && defined(WARPUP)

#pragma pack(push,2)
#include <exec/types.h>
#include <exec/ports.h>
#include <proto/exec.h>
#include <powerpc/powerpc.h>
#include <powerpc/powerpc_protos.h>
#pragma pack(pop)

#include "SDL_joystick.h"
#include "SDL_keyboard.h"
#include "../../events/SDL_keyboard_c.h"
#include "../../joystick/amigaos3/SDL_os3stickmouse.h"
#include "../amigaos3/SDL_os3events.h"
#include "../amigaos3/SDL_os3mouse.h"
#include "SDL_wosevents.h"

extern void WOS_GetInput68k(void);

static struct Library *keymap_base = NULL;

static struct Library *joy_base = NULL;
static ULONG joy_mask = 0;
static ULONG joy_state[WOS_JOY_PORTS];
static SDL_bool joy_fresh = SDL_FALSE;
static struct OS3_StickMouse *stick_mouse = NULL;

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

static int WOS_FetchInput(struct MsgPort *port, WOS_InputMsg *msgs, int max, WOS_InputBatch *batch)
{
    struct PPCArgs args;
    WOS_JoyRead joy;
    const SDL_bool read_joy = (joy_mask && !joy_fresh) ? SDL_TRUE : SDL_FALSE;
    int i, count = 0;

    if (read_joy) {
        SDL_LockJoysticks();
        joy.LowLevelBase = joy_base;
        joy.PortMask     = joy_mask;
        for (i = 0; i < WOS_JOY_PORTS; i++) {
            joy.State[i] = 0;
        }
        joy.StickMouse   = stick_mouse;
        joy.FocusWindow  = stick_mouse ? OS3_GetFocusWindow() : NULL;
    }

    args.PP_Code      = (APTR)WOS_GetInput68k;
    args.PP_Offset    = 0;
    args.PP_Flags     = 0;
    args.PP_Stack     = NULL;
    args.PP_StackSize = 0;
    args.PP_Regs[PPREG_A0] = (ULONG)port;
    args.PP_Regs[PPREG_A1] = (ULONG)msgs;
    args.PP_Regs[PPREG_A2] = SDL_IsTextInputActive() ? (ULONG)keymap_base : 0;
    args.PP_Regs[PPREG_A3] = read_joy ? (ULONG)&joy : 0;
    args.PP_Regs[PPREG_D0] = (ULONG)max;
    args.PP_Regs[PPREG_D1] = (ULONG)OS3_GetMouseGrab();
    args.PP_Regs[PPREG_D2] = batch ? (ULONG)batch->drops : 0;

    if (Run68K(&args) == PPERR_SUCCESS) {
        count = (int)args.PP_Regs[PPREG_D0];
        if (count & WOS_INPUT_DROP) {
            count &= WOS_INPUT_DROP - 1;
            batch->dropped = 1;
        }
    }

    if (read_joy) {
        for (i = 0; i < WOS_JOY_PORTS; i++) {
            joy_state[i] = joy.State[i];
        }
        joy_fresh = SDL_TRUE;
        SDL_UnlockJoysticks();
    }
    return count;
}

void WOS_SetJoyPorts(struct Library *lowlevel, ULONG mask)
{
    joy_base  = lowlevel;
    joy_mask  = mask;
    joy_fresh = SDL_FALSE;
}

static ULONG WOS_CallStickMouse(APTR code, const void *a0, const void *a1, APTR a2, const void *a3)
{
    struct PPCArgs args;

    args.PP_Code      = code;
    args.PP_Offset    = 0;
    args.PP_Flags     = 0;
    args.PP_Stack     = NULL;
    args.PP_StackSize = 0;
    args.PP_Regs[PPREG_A0] = (ULONG)a0;
    args.PP_Regs[PPREG_A1] = (ULONG)a1;
    args.PP_Regs[PPREG_A2] = (ULONG)a2;
    args.PP_Regs[PPREG_A3] = (ULONG)a3;
    return Run68K(&args) == PPERR_SUCCESS ? args.PP_Regs[PPREG_D0] : 0;
}

int WOS_StartStickMouse(void)
{
    if (!stick_mouse) {
        stick_mouse = (struct OS3_StickMouse *)WOS_CallStickMouse((APTR)OS3_AddStickMouse68k,
            "input.device", "intuition.library", (APTR)OS3_StickMouseHandler68k, "SDL2 joystick");
    }
    return stick_mouse != NULL;
}

void WOS_StopStickMouse(void)
{
    struct OS3_StickMouse *sm = stick_mouse;

    if (sm) {
        stick_mouse = NULL;
        WOS_CallStickMouse((APTR)OS3_RemoveStickMouse68k, sm, "input.device", NULL, NULL);
    }
}

ULONG WOS_CallMouse68k(APTR code, struct Window *window, const void *a1, LONG d0, LONG d1)
{
    struct PPCArgs args;

    args.PP_Code      = code;
    args.PP_Offset    = 0;
    args.PP_Flags     = 0;
    args.PP_Stack     = NULL;
    args.PP_StackSize = 0;
    args.PP_Regs[PPREG_A0] = (ULONG)window;
    args.PP_Regs[PPREG_A1] = (ULONG)a1;
    args.PP_Regs[PPREG_D0] = (ULONG)d0;
    args.PP_Regs[PPREG_D1] = (ULONG)d1;
    return Run68K(&args) == PPERR_SUCCESS ? args.PP_Regs[PPREG_D0] : 0;
}

void WOS_NewJoyRound(void)
{
    joy_fresh = SDL_FALSE;
}

ULONG WOS_GetJoyState(int port)
{
    if (!joy_fresh) {
        WOS_FetchInput(NULL, NULL, 0, NULL);
    }
    return joy_state[port];
}

const WOS_InputMsg *WOS_NextInput(WOS_InputBatch *batch, struct MsgPort *port)
{
    if (batch->next == batch->count) {
        if (batch->count > 0 && batch->count < WOS_INPUT_MAX) {
            return NULL;
        }
        batch->next  = 0;
        batch->count = WOS_FetchInput(port, batch->msgs, WOS_INPUT_MAX, batch);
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
