/*
  SDL2 Joystick -- AmigaOS 3.x (lowlevel.library)
*/

#include "../../SDL_internal.h"

#if SDL_JOYSTICK_AMIGAOS3

#define LOWLEVEL_BASE_NAME os3_lowlevel_base

#ifdef WARPUP
#pragma pack(push,2)
#endif
#include <exec/types.h>
#include <exec/libraries.h>
#include <utility/tagitem.h>
#include <libraries/lowlevel.h>

static struct Library *os3_lowlevel_base = NULL;

#include <proto/exec.h>
#include <proto/lowlevel.h>
#ifdef WARPUP
#pragma pack(pop)
#endif

#include "SDL_events.h"
#include "SDL_joystick.h"
#include "../SDL_sysjoystick.h"
#include "../SDL_joystick_c.h"
#if defined(WARPUP)
#include "../../video/warpos/SDL_wosevents.h"
#else
#include "SDL_os3stickmouse.h"
#include "../../video/amigaos3/SDL_os3events.h"
#endif

#define OS3_MOUSE_PORT    0
#define OS3_JOYSTICK_PORT 1
#define OS3_JOY_PORTS     2

#define OS3_PAD_BUTTONS      7
#define OS3_JOYSTICK_BUTTONS 2

enum {
    OS3_RED,
    OS3_BLUE,
    OS3_GREEN,
    OS3_YELLOW,
    OS3_PLAY,
    OS3_FORWARD,
    OS3_REVERSE
};

static const ULONG os3_button_bits[OS3_PAD_BUTTONS] = {
    JPF_BUTTON_RED,
    JPF_BUTTON_BLUE,
    JPF_BUTTON_GREEN,
    JPF_BUTTON_YELLOW,
    JPF_BUTTON_PLAY,
    JPF_BUTTON_FORWARD,
    JPF_BUTTON_REVERSE
};

struct joystick_hwdata {
    int port;
    SDL_bool is_pad;
    SDL_bool is_mouse;
    SDL_JoystickID instance_id;
};

static struct joystick_hwdata os3_joysticks[OS3_JOY_PORTS];
static int os3_num_joysticks = 0;
static ULONG os3_open_ports = 0;
#if !defined(WARPUP)
static OS3_StickMouse *os3_stick_mouse = NULL;
#endif

static void OS3_SelectPorts(ULONG mask)
{
    os3_open_ports = mask;
#if defined(WARPUP)
    WOS_SetJoyPorts(os3_lowlevel_base, mask);
#endif
}

static ULONG OS3_ReadPort(int port)
{
#if defined(WARPUP)
    return WOS_GetJoyState(port);
#else
    const ULONG state = ReadJoyPort((ULONG)port);

    if (os3_stick_mouse && port == OS3_MOUSE_PORT) {
        return OS3_UpdateStickMouse(os3_stick_mouse, OS3_GetFocusWindow(), state);
    }
    return state;
#endif
}

static void OS3_StopStickMouse(void)
{
#if defined(WARPUP)
    WOS_StopStickMouse();
#else
    OS3_StickMouse *sm = os3_stick_mouse;

    if (sm) {
        os3_stick_mouse = NULL;
        OS3_RemoveStickMouse68k(sm, (CONST_STRPTR)"input.device");
    }
#endif
}

static SDL_bool OS3_StartStickMouse(void)
{
    static SDL_bool stops_at_exit = SDL_FALSE;

    if (!stops_at_exit) {
        if (atexit(OS3_StopStickMouse) != 0) {
            return SDL_FALSE;
        }
        stops_at_exit = SDL_TRUE;
    }
#if defined(WARPUP)
    return WOS_StartStickMouse() ? SDL_TRUE : SDL_FALSE;
#else
    if (!os3_stick_mouse) {
        os3_stick_mouse = OS3_AddStickMouse68k((CONST_STRPTR)"input.device", (CONST_STRPTR)"intuition.library",
                                               (APTR)OS3_StickMouseHandler68k, (STRPTR)"SDL2 joystick");
    }
    return os3_stick_mouse ? SDL_TRUE : SDL_FALSE;
#endif
}

static void OS3_SetPortAttr(int port, ULONG tag, ULONG value)
{
    const struct Library *lib = os3_lowlevel_base;
    struct TagItem tags[2];

    if (lib->lib_Version == 40 && lib->lib_Revision < 27) {
        return;
    }
    tags[0].ti_Tag  = tag;
    tags[0].ti_Data = value;
    tags[1].ti_Tag  = TAG_END;
    tags[1].ti_Data = 0;
    SetJoyPortAttrsA((ULONG)port, tags);
}

static void OS3_AddJoystick(int port, ULONG type)
{
    struct joystick_hwdata *dev = &os3_joysticks[os3_num_joysticks++];

    dev->port        = port;
    dev->is_pad      = (type == JP_TYPE_GAMECTLR) ? SDL_TRUE : SDL_FALSE;
    dev->is_mouse    = SDL_FALSE;
    dev->instance_id = SDL_GetNextJoystickInstanceID();
    SDL_PrivateJoystickAdded(dev->instance_id);
}

static int OS3_JoystickInit(void)
{
    ULONG type[OS3_JOY_PORTS];
    int port;

    os3_num_joysticks = 0;

    os3_lowlevel_base = OpenLibrary((CONST_STRPTR)"lowlevel.library", 40UL);
    if (!os3_lowlevel_base) {
        return 0;
    }

    OS3_SelectPorts((1UL << OS3_MOUSE_PORT) | (1UL << OS3_JOYSTICK_PORT));
    for (port = 0; port < OS3_JOY_PORTS; port++) {
        type[port] = OS3_ReadPort(port) & JP_TYPE_MASK;
    }
    OS3_SelectPorts(0);

    if (type[OS3_JOYSTICK_PORT] != JP_TYPE_NOTAVAIL &&
        type[OS3_JOYSTICK_PORT] != JP_TYPE_MOUSE) {
        OS3_AddJoystick(OS3_JOYSTICK_PORT, type[OS3_JOYSTICK_PORT]);
    } else {
        OS3_SetPortAttr(OS3_JOYSTICK_PORT, SJA_Reinitialize, 0);
    }

    if (type[OS3_MOUSE_PORT] != JP_TYPE_NOTAVAIL) {
        OS3_AddJoystick(OS3_MOUSE_PORT, type[OS3_MOUSE_PORT]);
    }

    return 0;
}

static int OS3_JoystickGetCount(void)
{
    return os3_num_joysticks;
}

static void OS3_JoystickDetect(void)
{
#if defined(WARPUP)
    WOS_NewJoyRound();
#endif
}

static const char *OS3_JoystickGetDeviceName(int index)
{
    return os3_joysticks[index].is_pad ? "Amiga CD32 pad" : "Amiga joystick";
}

static const char *OS3_JoystickGetDevicePath(int index)
{
    return NULL;
}

static int OS3_JoystickGetDeviceSteamVirtualGamepadSlot(int index)
{
    return -1;
}

static int OS3_JoystickGetDevicePlayerIndex(int index)
{
    return -1;
}

static void OS3_JoystickSetDevicePlayerIndex(int index, int player)
{
}

static SDL_JoystickGUID OS3_JoystickGetDeviceGUID(int index)
{
    return SDL_CreateJoystickGUIDForName(OS3_JoystickGetDeviceName(index));
}

static SDL_JoystickID OS3_JoystickGetDeviceInstanceID(int index)
{
    return os3_joysticks[index].instance_id;
}

static SDL_bool OS3_MayBeMouse(const struct joystick_hwdata *dev)
{
    return (dev->port == OS3_MOUSE_PORT && !dev->is_pad) ? SDL_TRUE : SDL_FALSE;
}

static int OS3_JoystickOpen(SDL_Joystick *joystick, int index)
{
    struct joystick_hwdata *dev = &os3_joysticks[index];

    dev->is_mouse = SDL_FALSE;
    if (!OS3_MayBeMouse(dev)) {
        OS3_SetPortAttr(dev->port, SJA_Type, dev->is_pad ? SJA_TYPE_GAMECTLR : SJA_TYPE_JOYSTK);
    }
    if (dev->port == OS3_MOUSE_PORT && !OS3_StartStickMouse() && OS3_MayBeMouse(dev)) {
        dev->is_mouse = SDL_TRUE;
    }
    OS3_SelectPorts(os3_open_ports | (1UL << dev->port));

    joystick->hwdata   = dev;
    joystick->naxes    = 2;
    joystick->nhats    = 1;
    joystick->nbuttons = dev->is_pad ? OS3_PAD_BUTTONS : OS3_JOYSTICK_BUTTONS;
    return 0;
}

static int OS3_JoystickRumble(SDL_Joystick *joystick, Uint16 lo, Uint16 hi)
{
    return SDL_Unsupported();
}

static int OS3_JoystickRumbleTriggers(SDL_Joystick *joystick, Uint16 lo, Uint16 hi)
{
    return SDL_Unsupported();
}

static Uint32 OS3_JoystickGetCapabilities(SDL_Joystick *joystick)
{
    return 0;
}

static int OS3_JoystickSetLED(SDL_Joystick *joystick, Uint8 r, Uint8 g, Uint8 b)
{
    return SDL_Unsupported();
}

static int OS3_JoystickSendEffect(SDL_Joystick *joystick, const void *data, int size)
{
    return SDL_Unsupported();
}

static int OS3_JoystickSetSensorsEnabled(SDL_Joystick *joystick, SDL_bool enabled)
{
    return SDL_Unsupported();
}

static Sint16 OS3_AxisValue(ULONG state, ULONG negative, ULONG positive)
{
    const int value = ((state & positive) ? 1 : 0) - ((state & negative) ? 1 : 0);

    if (value < 0) {
        return SDL_JOYSTICK_AXIS_MIN;
    }
    return value > 0 ? SDL_JOYSTICK_AXIS_MAX : 0;
}

static void OS3_JoystickUpdate(SDL_Joystick *joystick)
{
    struct joystick_hwdata *dev = joystick->hwdata;
    ULONG state = OS3_ReadPort(dev->port);
    const ULONG type = state & JP_TYPE_MASK;
    Uint8 hat = SDL_HAT_CENTERED;
    int i;

    if (type == JP_TYPE_NOTAVAIL) {
        return;
    }

    if (OS3_MayBeMouse(dev)) {
        if (type == JP_TYPE_MOUSE) {
            dev->is_mouse = SDL_TRUE;
        }
        if (dev->is_mouse || (type != JP_TYPE_JOYSTK && type != JP_TYPE_GAMECTLR)) {
            state = 0;
        }
    }

    if (state & JPF_JOY_UP) {
        hat |= SDL_HAT_UP;
    }
    if (state & JPF_JOY_DOWN) {
        hat |= SDL_HAT_DOWN;
    }
    if (state & JPF_JOY_LEFT) {
        hat |= SDL_HAT_LEFT;
    }
    if (state & JPF_JOY_RIGHT) {
        hat |= SDL_HAT_RIGHT;
    }

    SDL_PrivateJoystickAxis(joystick, 0, OS3_AxisValue(state, JPF_JOY_LEFT, JPF_JOY_RIGHT));
    SDL_PrivateJoystickAxis(joystick, 1, OS3_AxisValue(state, JPF_JOY_UP, JPF_JOY_DOWN));
    SDL_PrivateJoystickHat(joystick, 0, hat);
    for (i = 0; i < joystick->nbuttons; i++) {
        SDL_PrivateJoystickButton(joystick, (Uint8)i,
                                  (state & os3_button_bits[i]) ? SDL_PRESSED : SDL_RELEASED);
    }
}

static void OS3_JoystickClose(SDL_Joystick *joystick)
{
    const struct joystick_hwdata *dev = joystick->hwdata;

    OS3_SelectPorts(os3_open_ports & ~(1UL << dev->port));
    if (dev->port == OS3_MOUSE_PORT) {
        OS3_StopStickMouse();
    }
    if (!OS3_MayBeMouse(dev)) {
        OS3_SetPortAttr(dev->port, SJA_Type, SJA_TYPE_AUTOSENSE);
    }
}

static void OS3_JoystickQuit(void)
{
    if (!os3_lowlevel_base) {
        return;
    }

    OS3_SetPortAttr(OS3_JOYSTICK_PORT, SJA_Reinitialize, 0);
    os3_num_joysticks = 0;

    CloseLibrary(os3_lowlevel_base);
    os3_lowlevel_base = NULL;
    OS3_SelectPorts(0);
}

static void OS3_Map(SDL_InputMapping *mapping, EMappingKind kind, Uint8 target)
{
    mapping->kind   = kind;
    mapping->target = target;
}

static SDL_bool OS3_JoystickGetGamepadMapping(int index, SDL_GamepadMapping *out)
{
    SDL_zerop(out);

    OS3_Map(&out->a, EMappingKind_Button, OS3_RED);
    OS3_Map(&out->b, EMappingKind_Button, OS3_BLUE);
    if (os3_joysticks[index].is_pad) {
        OS3_Map(&out->x, EMappingKind_Button, OS3_GREEN);
        OS3_Map(&out->y, EMappingKind_Button, OS3_YELLOW);
        OS3_Map(&out->start, EMappingKind_Button, OS3_PLAY);
        OS3_Map(&out->leftshoulder, EMappingKind_Button, OS3_REVERSE);
        OS3_Map(&out->rightshoulder, EMappingKind_Button, OS3_FORWARD);
    }
    OS3_Map(&out->dpup, EMappingKind_Hat, SDL_HAT_UP);
    OS3_Map(&out->dpdown, EMappingKind_Hat, SDL_HAT_DOWN);
    OS3_Map(&out->dpleft, EMappingKind_Hat, SDL_HAT_LEFT);
    OS3_Map(&out->dpright, EMappingKind_Hat, SDL_HAT_RIGHT);
    return SDL_TRUE;
}

SDL_JoystickDriver SDL_AMIGAOS3_JoystickDriver = {
    OS3_JoystickInit,
    OS3_JoystickGetCount,
    OS3_JoystickDetect,
    OS3_JoystickGetDeviceName,
    OS3_JoystickGetDevicePath,
    OS3_JoystickGetDeviceSteamVirtualGamepadSlot,
    OS3_JoystickGetDevicePlayerIndex,
    OS3_JoystickSetDevicePlayerIndex,
    OS3_JoystickGetDeviceGUID,
    OS3_JoystickGetDeviceInstanceID,
    OS3_JoystickOpen,
    OS3_JoystickRumble,
    OS3_JoystickRumbleTriggers,
    OS3_JoystickGetCapabilities,
    OS3_JoystickSetLED,
    OS3_JoystickSendEffect,
    OS3_JoystickSetSensorsEnabled,
    OS3_JoystickUpdate,
    OS3_JoystickClose,
    OS3_JoystickQuit,
    OS3_JoystickGetGamepadMapping
};

#endif /* SDL_JOYSTICK_AMIGAOS3 */
