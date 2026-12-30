#ifndef SDL_os3stickmouse_h_
#define SDL_os3stickmouse_h_

#if defined(__mc68000__)

#include <exec/types.h>
#include <exec/interrupts.h>
#include <hardware/custom.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <libraries/lowlevel.h>

#define OS3_CENTRE_MASK 0x0303

#define OS3_STICK_CENTRE 1
#define OS3_STICK_PUSHED 2
#define OS3_STICK_READY  3

typedef struct OS3_StickMouse {
    struct Interrupt Handler;
    struct IntuitionBase *Intuition;
    struct Window *Window;
    UWORD On;
    UWORD IsMouse;
    UWORD Step;
    UWORD Centre;
    UWORD Counter;
    UWORD Fast;
    UWORD Eaten;
} OS3_StickMouse;

static __inline UWORD OS3_PortCounter(void)
{
    return ((volatile struct Custom *)0xDFF000)->joy0dat;
}

static __inline ULONG OS3_UpdateStickMouse(OS3_StickMouse *sm, struct Window *window, ULONG state)
{
    const ULONG type = state & JP_TYPE_MASK;
    const UWORD counter = OS3_PortCounter();

    sm->Window = window;
    if (type == JP_TYPE_NOTAVAIL) {
        return state;
    }
    if (type == JP_TYPE_MOUSE) {
        sm->IsMouse = 1;
    }
    if (type == JP_TYPE_GAMECTLR) {
        sm->Step = OS3_STICK_READY;
    } else if (sm->Step != OS3_STICK_READY) {
        if (counter & OS3_CENTRE_MASK) {
            if (sm->Step == OS3_STICK_CENTRE) {
                sm->Step = OS3_STICK_PUSHED;
            }
        } else {
            sm->Step = (sm->Step == OS3_STICK_PUSHED && type == JP_TYPE_JOYSTK && counter == sm->Centre) ?
                       OS3_STICK_READY : OS3_STICK_CENTRE;
            sm->Centre = counter;
        }
    }
    sm->On = !sm->IsMouse && sm->Step == OS3_STICK_READY &&
             (type == JP_TYPE_JOYSTK || type == JP_TYPE_GAMECTLR);
    if (sm->On) {
        return state;
    }
    return sm->IsMouse ? JP_TYPE_MOUSE : JP_TYPE_UNKNOWN;
}

struct InputEvent *OS3_StickMouseHandler68k(struct InputEvent *list __asm__("a0"),
                                            OS3_StickMouse *sm __asm__("a1"));
OS3_StickMouse *OS3_AddStickMouse68k(CONST_STRPTR device __asm__("a0"),
                                     CONST_STRPTR intuition __asm__("a1"),
                                     APTR handler __asm__("a2"),
                                     STRPTR name __asm__("a3"));
void OS3_RemoveStickMouse68k(OS3_StickMouse *sm __asm__("a0"),
                             CONST_STRPTR device __asm__("a1"));

#else

extern void OS3_StickMouseHandler68k(void);
extern void OS3_AddStickMouse68k(void);
extern void OS3_RemoveStickMouse68k(void);

#endif

#endif /* SDL_os3stickmouse_h_ */
