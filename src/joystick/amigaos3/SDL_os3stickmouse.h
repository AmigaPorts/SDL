#ifndef SDL_os3stickmouse_h_
#define SDL_os3stickmouse_h_

#if defined(__mc68000__)

#include <exec/types.h>
#include <exec/interrupts.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <libraries/lowlevel.h>

typedef struct OS3_StickMouse {
    struct Interrupt Handler;
    struct IntuitionBase *Intuition;
    struct Window *Window;
    UWORD On;
    UWORD IsMouse;
    UWORD Eaten;
} OS3_StickMouse;

static __inline void OS3_UpdateStickMouse(OS3_StickMouse *sm, struct Window *window, ULONG state)
{
    const ULONG type = state & JP_TYPE_MASK;

    sm->Window = window;
    if (type == JP_TYPE_NOTAVAIL) {
        return;
    }
    if (type == JP_TYPE_MOUSE) {
        sm->IsMouse = 1;
    }
    sm->On = !sm->IsMouse && (type == JP_TYPE_JOYSTK || type == JP_TYPE_GAMECTLR);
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
