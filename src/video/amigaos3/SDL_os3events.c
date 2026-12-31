/*
  SDL2 Video Driver -- AmigaOS 3.x (CyberGraphX)
  IDCMP event pump: translate Intuition messages to SDL events.

  Reference: cybergraphx-reference.md -- IDCMP Event Processing section
             crash-patterns.md -- pitfall #10 (ReplyMsg BEFORE processing)

  CRITICAL: ReplyMsg() must be called before any processing that could
  block or allocate memory. The IntuiMessage is in Intuition's memory
  and must be returned promptly.

  Raw key code table: Amiga rawkey codes 0x00-0x77.
  Source: Amiga Hardware Reference Manual (ADCD 2.1), Appendix B.
*/

#include "../../SDL_internal.h"

#if SDL_VIDEO_DRIVER_AMIGAOS3

#include "SDL_os3video.h"
#include "SDL_os3events.h"
#include "SDL_os3mouse.h"
#include "SDL_os3mouse_68k.h"
#include "SDL_os3window.h"
#if defined(SDL_AMIGAOS3_MINIGL)
#include "SDL_os3opengl.h"
#endif
#if defined(WARPUP)
#include "../warpos/SDL_wosevents.h"
#else
#include "SDL_os3keyboard_68k.h"
#endif
#include "../../events/SDL_events_c.h"
#include "../../events/SDL_keyboard_c.h"
#include "../../events/SDL_mouse_c.h"
#include "../../events/SDL_windowevents_c.h"
#include "SDL_keyboard.h"
#include "SDL_mouse.h"

/* Amiga raw key release flag */
#define AMIGA_KEY_UP  0x80

#define AMIGA_WHEEL_UP    0x7A
#define AMIGA_WHEEL_DOWN  0x7B
#define AMIGA_WHEEL_LEFT  0x7C
#define AMIGA_WHEEL_RIGHT 0x7D

/*
 * Amiga rawkey -> SDL scancode table.
 * Index = rawkey code (0x00 .. 0x77), value = SDL_Scancode.
 * SDL_SCANCODE_UNKNOWN (0) means no mapping.
 *
 * Layout based on Amiga QWERTY keyboard (US layout).
 * Reference: ADCD 2.1 input.device, Appendix B: raw keycodes.
 */
static const SDL_Scancode os3_scancode_table[0x78] = {
    /* 0x00 */ SDL_SCANCODE_GRAVE,       /* ` ~ */
    /* 0x01 */ SDL_SCANCODE_1,
    /* 0x02 */ SDL_SCANCODE_2,
    /* 0x03 */ SDL_SCANCODE_3,
    /* 0x04 */ SDL_SCANCODE_4,
    /* 0x05 */ SDL_SCANCODE_5,
    /* 0x06 */ SDL_SCANCODE_6,
    /* 0x07 */ SDL_SCANCODE_7,
    /* 0x08 */ SDL_SCANCODE_8,
    /* 0x09 */ SDL_SCANCODE_9,
    /* 0x0A */ SDL_SCANCODE_0,
    /* 0x0B */ SDL_SCANCODE_MINUS,
    /* 0x0C */ SDL_SCANCODE_EQUALS,
    /* 0x0D */ SDL_SCANCODE_BACKSLASH,   /* international key left of backspace */
    /* 0x0E */ SDL_SCANCODE_UNKNOWN,     /* (undefined) */
    /* 0x0F */ SDL_SCANCODE_KP_0,

    /* 0x10 */ SDL_SCANCODE_Q,
    /* 0x11 */ SDL_SCANCODE_W,
    /* 0x12 */ SDL_SCANCODE_E,
    /* 0x13 */ SDL_SCANCODE_R,
    /* 0x14 */ SDL_SCANCODE_T,
    /* 0x15 */ SDL_SCANCODE_Y,
    /* 0x16 */ SDL_SCANCODE_U,
    /* 0x17 */ SDL_SCANCODE_I,
    /* 0x18 */ SDL_SCANCODE_O,
    /* 0x19 */ SDL_SCANCODE_P,
    /* 0x1A */ SDL_SCANCODE_LEFTBRACKET,
    /* 0x1B */ SDL_SCANCODE_RIGHTBRACKET,
    /* 0x1C */ SDL_SCANCODE_UNKNOWN,     /* (undefined) */
    /* 0x1D */ SDL_SCANCODE_KP_1,
    /* 0x1E */ SDL_SCANCODE_KP_2,
    /* 0x1F */ SDL_SCANCODE_KP_3,

    /* 0x20 */ SDL_SCANCODE_A,
    /* 0x21 */ SDL_SCANCODE_S,
    /* 0x22 */ SDL_SCANCODE_D,
    /* 0x23 */ SDL_SCANCODE_F,
    /* 0x24 */ SDL_SCANCODE_G,
    /* 0x25 */ SDL_SCANCODE_H,
    /* 0x26 */ SDL_SCANCODE_J,
    /* 0x27 */ SDL_SCANCODE_K,
    /* 0x28 */ SDL_SCANCODE_L,
    /* 0x29 */ SDL_SCANCODE_SEMICOLON,
    /* 0x2A */ SDL_SCANCODE_APOSTROPHE,
    /* 0x2B */ SDL_SCANCODE_NONUSHASH,   /* international (#~ on UK) */
    /* 0x2C */ SDL_SCANCODE_UNKNOWN,     /* (undefined) */
    /* 0x2D */ SDL_SCANCODE_KP_4,
    /* 0x2E */ SDL_SCANCODE_KP_5,
    /* 0x2F */ SDL_SCANCODE_KP_6,

    /* 0x30 */ SDL_SCANCODE_NONUSBACKSLASH, /* international (</> on DE) */
    /* 0x31 */ SDL_SCANCODE_Z,
    /* 0x32 */ SDL_SCANCODE_X,
    /* 0x33 */ SDL_SCANCODE_C,
    /* 0x34 */ SDL_SCANCODE_V,
    /* 0x35 */ SDL_SCANCODE_B,
    /* 0x36 */ SDL_SCANCODE_N,
    /* 0x37 */ SDL_SCANCODE_M,
    /* 0x38 */ SDL_SCANCODE_COMMA,
    /* 0x39 */ SDL_SCANCODE_PERIOD,
    /* 0x3A */ SDL_SCANCODE_SLASH,
    /* 0x3B */ SDL_SCANCODE_UNKNOWN,     /* (undefined) */
    /* 0x3C */ SDL_SCANCODE_KP_PERIOD,
    /* 0x3D */ SDL_SCANCODE_KP_7,
    /* 0x3E */ SDL_SCANCODE_KP_8,
    /* 0x3F */ SDL_SCANCODE_KP_9,

    /* 0x40 */ SDL_SCANCODE_SPACE,
    /* 0x41 */ SDL_SCANCODE_BACKSPACE,
    /* 0x42 */ SDL_SCANCODE_TAB,
    /* 0x43 */ SDL_SCANCODE_KP_ENTER,
    /* 0x44 */ SDL_SCANCODE_RETURN,
    /* 0x45 */ SDL_SCANCODE_ESCAPE,
    /* 0x46 */ SDL_SCANCODE_DELETE,
    /* 0x47 */ SDL_SCANCODE_INSERT,
    /* 0x48 */ SDL_SCANCODE_PAGEUP,
    /* 0x49 */ SDL_SCANCODE_PAGEDOWN,
    /* 0x4A */ SDL_SCANCODE_KP_MINUS,
    /* 0x4B */ SDL_SCANCODE_F11,
    /* 0x4C */ SDL_SCANCODE_UP,
    /* 0x4D */ SDL_SCANCODE_DOWN,
    /* 0x4E */ SDL_SCANCODE_RIGHT,
    /* 0x4F */ SDL_SCANCODE_LEFT,

    /* 0x50 */ SDL_SCANCODE_F1,
    /* 0x51 */ SDL_SCANCODE_F2,
    /* 0x52 */ SDL_SCANCODE_F3,
    /* 0x53 */ SDL_SCANCODE_F4,
    /* 0x54 */ SDL_SCANCODE_F5,
    /* 0x55 */ SDL_SCANCODE_F6,
    /* 0x56 */ SDL_SCANCODE_F7,
    /* 0x57 */ SDL_SCANCODE_F8,
    /* 0x58 */ SDL_SCANCODE_F9,
    /* 0x59 */ SDL_SCANCODE_F10,
    /* 0x5A */ SDL_SCANCODE_KP_LEFTPAREN,
    /* 0x5B */ SDL_SCANCODE_KP_RIGHTPAREN,
    /* 0x5C */ SDL_SCANCODE_KP_DIVIDE,
    /* 0x5D */ SDL_SCANCODE_KP_MULTIPLY,
    /* 0x5E */ SDL_SCANCODE_KP_PLUS,
    /* 0x5F */ SDL_SCANCODE_HELP,        /* Amiga Help key */

    /* 0x60 */ SDL_SCANCODE_LSHIFT,
    /* 0x61 */ SDL_SCANCODE_RSHIFT,
    /* 0x62 */ SDL_SCANCODE_CAPSLOCK,
    /* 0x63 */ SDL_SCANCODE_LCTRL,
    /* 0x64 */ SDL_SCANCODE_LALT,
    /* 0x65 */ SDL_SCANCODE_RALT,
    /* 0x66 */ SDL_SCANCODE_LGUI,        /* Left Amiga key */
    /* 0x67 */ SDL_SCANCODE_RGUI,        /* Right Amiga key */
    /* 0x68 */ SDL_SCANCODE_UNKNOWN,     /* (undefined) */
    /* 0x69 */ SDL_SCANCODE_UNKNOWN,     /* (undefined) */
    /* 0x6A */ SDL_SCANCODE_UNKNOWN,     /* (undefined) */
    /* 0x6B */ SDL_SCANCODE_MENU,
    /* 0x6C */ SDL_SCANCODE_UNKNOWN,     /* (undefined) */
    /* 0x6D */ SDL_SCANCODE_PRINTSCREEN,
    /* 0x6E */ SDL_SCANCODE_PAUSE,
    /* 0x6F */ SDL_SCANCODE_F12,

    /* 0x70 */ SDL_SCANCODE_HOME,
    /* 0x71 */ SDL_SCANCODE_END,
    /* 0x72 */ SDL_SCANCODE_UNKNOWN,
    /* 0x73 */ SDL_SCANCODE_UNKNOWN,
    /* 0x74 */ SDL_SCANCODE_UNKNOWN,
    /* 0x75 */ SDL_SCANCODE_UNKNOWN,
    /* 0x76 */ SDL_SCANCODE_UNKNOWN,
    /* 0x77 */ SDL_SCANCODE_UNKNOWN,
};

SDL_Scancode OS3_GetScancode(int rawcode)
{
    return (rawcode >= 0 && rawcode < (int)SDL_arraysize(os3_scancode_table)) ? os3_scancode_table[rawcode] : SDL_SCANCODE_UNKNOWN;
}

/* Translate an IDCMP_RAWKEY code to SDL scancode and send keyboard event. */
static void OS3_HandleRawKey(SDL_Window *sdlwin, UWORD code)
{
    SDL_Scancode scancode;
    Uint8        state;
    UWORD        rawcode;

    if (code & AMIGA_KEY_UP) {
        state   = SDL_RELEASED;
        rawcode = code & ~AMIGA_KEY_UP;
    } else {
        state   = SDL_PRESSED;
        rawcode = code;
    }

    if (state == SDL_PRESSED) {
        switch (rawcode) {
        case AMIGA_WHEEL_UP:
            SDL_SendMouseWheel(sdlwin, 0, 0.0f, 1.0f, SDL_MOUSEWHEEL_NORMAL);
            return;
        case AMIGA_WHEEL_DOWN:
            SDL_SendMouseWheel(sdlwin, 0, 0.0f, -1.0f, SDL_MOUSEWHEEL_NORMAL);
            return;
        case AMIGA_WHEEL_LEFT:
            SDL_SendMouseWheel(sdlwin, 0, -1.0f, 0.0f, SDL_MOUSEWHEEL_NORMAL);
            return;
        case AMIGA_WHEEL_RIGHT:
            SDL_SendMouseWheel(sdlwin, 0, 1.0f, 0.0f, SDL_MOUSEWHEEL_NORMAL);
            return;
        default:
            break;
        }
    }

    if (rawcode >= 0x78) {
        return; /* out of table */
    }

    scancode = os3_scancode_table[rawcode];
    if (scancode == SDL_SCANCODE_UNKNOWN) {
        return;
    }

    SDL_SendKeyboardKey(state, scancode);
}

static SDL_bool OS3_IsStrayRepeat(UWORD code)
{
    const UWORD rawcode = code & ~AMIGA_KEY_UP;
    const SDL_Scancode scancode = rawcode < 0x78 ? os3_scancode_table[rawcode] : SDL_SCANCODE_UNKNOWN;

    return (scancode != SDL_SCANCODE_UNKNOWN && !SDL_GetKeyboardState(NULL)[scancode]) ? SDL_TRUE : SDL_FALSE;
}

/* Translate IDCMP_MOUSEBUTTONS code to SDL mouse button event. */
static void OS3_HandleMouseButton(SDL_Window *sdlwin, UWORD code, SDL_bool deltas, int x, int y)
{
    Uint8  state;
    Uint8  button;
    UWORD  btn;

    if (code & IECODE_UP_PREFIX) {
        state = SDL_RELEASED;
        btn   = code & ~IECODE_UP_PREFIX;
    } else {
        state = SDL_PRESSED;
        btn   = code;
    }

    switch (btn) {
    case IECODE_LBUTTON: button = SDL_BUTTON_LEFT;   break;
    case IECODE_RBUTTON: button = SDL_BUTTON_RIGHT;  break;
    case IECODE_MBUTTON: button = SDL_BUTTON_MIDDLE; break;
    default:             return;
    }

    if (!deltas) {
        SDL_SendMouseMotion(sdlwin, 0, 0, x, y);
    }
    if (state == SDL_PRESSED && SDL_GetMouseFocus() != sdlwin) {
        return;
    }
    SDL_SendMouseButton(sdlwin, 0, state, button);
}

struct Window *OS3_GetFocusWindow(void)
{
    const SDL_Window *focus = IntuitionBase ? SDL_GetKeyboardFocus() : NULL;
    const OS3_WindowData *data = focus ? (const OS3_WindowData *)focus->driverdata : NULL;

    return data ? data->window : NULL;
}

static void OS3_SendText(const OS3_KeyText *msg)
{
    char text[OS3_INPUT_CHARS * 2 + 1];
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

void OS3_PumpEvents(_THIS)
{
    SDL_Window      *sdlwin;
    OS3_WindowData  *data;
#if defined(WARPUP)
    WOS_InputBatch batch;
    const WOS_InputMsg *input;
#else
    struct IntuiMessage *imsg;
    OS3_KeyText text;
#endif
    ULONG  class;
    UWORD  code;
    WORD   mousex, mousey;
    SDL_bool deltas = SDL_FALSE;
    SDL_bool repeat;
    struct Window *intuiwin;

#if defined(WARPUP)
    WOS_NewJoyRound();
#else
    OS3_KeepMouseGrab();
#endif

    /* Walk all open SDL windows and drain their IDCMP queues */
    for (sdlwin = _this->windows; sdlwin; sdlwin = sdlwin->next) {
        data = (OS3_WindowData *)sdlwin->driverdata;
        if (data && data->icon) {
            OS3_CheckIcon(_this, sdlwin);
        }
        if (data && data->flash_steps) {
            OS3_StepFlash(sdlwin);
        }
#if defined(SDL_AMIGAOS3_MINIGL)
        if (!data || !data->window || !data->window->UserPort || data->external_window) {
#else
        if (!data || !data->window) {
#endif
            continue;
        }

        intuiwin = data->window;

#if defined(WARPUP)
        batch.count   = 0;
        batch.next    = 0;
        batch.drops   = data->drops;
        batch.dropped = 0;

        while ((input = WOS_NextInput(&batch, intuiwin->UserPort)) != NULL) {
            class  = input->Class;
            code   = input->Code;
            mousex = input->MouseX;
            mousey = input->MouseY;
            repeat = input->Repeat ? SDL_TRUE : SDL_FALSE;
            if (batch.next == 1) {
                deltas = (intuiwin->IDCMPFlags & IDCMP_DELTAMOVE) ? SDL_TRUE : SDL_FALSE;
            }
#else
        while ((imsg = (struct IntuiMessage *)GetMsg(intuiwin->UserPort)) != NULL) {
            /* Copy fields BEFORE ReplyMsg -- message memory is Intuition's */
            class  = imsg->Class;
            code   = imsg->Code;
            mousex = imsg->MouseX;
            mousey = imsg->MouseY;
            repeat = (imsg->Qualifier & IEQUALIFIER_REPEAT) ? SDL_TRUE : SDL_FALSE;
            deltas = (intuiwin->IDCMPFlags & IDCMP_DELTAMOVE) ? SDL_TRUE : SDL_FALSE;
            if (class == IDCMP_CHANGEWINDOW) {
                mousex = intuiwin->LeftEdge;
                mousey = intuiwin->TopEdge;
            }

            if (class == IDCMP_RAWKEY && (code & OS3_GRAB_KEY)) {
                class = IDCMP_MOUSEBUTTONS;
                code &= OS3_GRAB_KEY - 1;
            } else if (class == IDCMP_RAWKEY) {
                OS3_MapText(SDL_IsTextInputActive() ? OS3_KeymapBase : NULL, imsg, &text);
            }
            ReplyMsg((struct Message *)imsg);
#endif

            /* Now process the copied data */
            switch (class) {
            case IDCMP_RAWKEY:
                if (repeat && OS3_IsStrayRepeat(code)) {
                    break;
                }
                OS3_HandleRawKey(sdlwin, code);
#if defined(WARPUP)
                OS3_SendText(&input->Text);
#else
                OS3_SendText(&text);
#endif
                break;

            case IDCMP_MOUSEBUTTONS:
                OS3_HandleMouseButton(sdlwin, code, deltas,
                                      (int)mousex - (int)intuiwin->BorderLeft,
                                      (int)mousey - (int)intuiwin->BorderTop);
                break;

            case IDCMP_MOUSEMOVE:
                if (deltas) {
                    SDL_SendMouseMotion(sdlwin, 0, 1, (int)mousex, (int)mousey);
                } else {
                    SDL_SendMouseMotion(sdlwin, 0, 0,
                                        (int)mousex - (int)intuiwin->BorderLeft,
                                        (int)mousey - (int)intuiwin->BorderTop);
                }
                break;

            case IDCMP_CLOSEWINDOW:
                SDL_SendWindowEvent(sdlwin, SDL_WINDOWEVENT_CLOSE, 0, 0);
                break;

            case IDCMP_NEWSIZE:
                OS3_FinishWindowSize(sdlwin);
#if defined(SDL_AMIGAOS3_MINIGL)
            {
                int neww = (int)intuiwin->Width - (int)intuiwin->BorderLeft - (int)intuiwin->BorderRight;
                int newh = (int)intuiwin->Height - (int)intuiwin->BorderTop - (int)intuiwin->BorderBottom;
                if (neww <= 0) neww = (int)intuiwin->GZZWidth;
                if (newh <= 0) newh = (int)intuiwin->GZZHeight;
#if defined(SDL_VIDEO_OPENGL)
                if (data->is_opengl) {
                    OS3_GL_ResizeWindow(_this, sdlwin, neww, newh);
                }
#endif
                SDL_SendWindowEvent(sdlwin, SDL_WINDOWEVENT_RESIZED, neww, newh);
                break;
            }
#else
                SDL_SendWindowEvent(sdlwin, SDL_WINDOWEVENT_RESIZED,
                                    (int)intuiwin->GZZWidth,
                                    (int)intuiwin->GZZHeight);
                break;
#endif

            case IDCMP_CHANGEWINDOW:
                if (code == CWCODE_MOVESIZE) {
                    SDL_SendWindowEvent(sdlwin, SDL_WINDOWEVENT_MOVED, mousex, mousey);
                }
                break;

            case IDCMP_ACTIVEWINDOW:
                if (intuiwin->Flags & WFLG_WINDOWACTIVE) {
                    SDL_SetKeyboardFocus(sdlwin);
                    OS3_UpdateRelativeMouse(intuiwin);
                    OS3_UpdateMouseGrab(sdlwin);
                }
                break;

            case IDCMP_INACTIVEWINDOW:
                if (SDL_GetKeyboardFocus() == sdlwin) {
                    SDL_SetKeyboardFocus(NULL);
                }
                break;

            default:
                break;
            }
            if (data->window != intuiwin) {
                break;
            }
        }
#if defined(WARPUP)
        if (batch.dropped) {
            OS3_ReadDrops(sdlwin);
        }
#else
        if (data->drops && !IsMsgPortEmpty((struct MsgPort *)data->drops)) {
            OS3_ReadDrops(sdlwin);
        }
#endif
    }
}

#endif /* SDL_VIDEO_DRIVER_AMIGAOS3 */
