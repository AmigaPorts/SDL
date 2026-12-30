#ifndef SDL_os3mouse_68k_h_
#define SDL_os3mouse_68k_h_

#define OS3_GRAB_AREA    1
#define OS3_GRAB_BUTTONS 2
#define OS3_GRAB_KEY     0x200
#define OS3_GRAB_FAR     0x3FFF

struct Window;
typedef struct OS3_MouseGrab OS3_MouseGrab;

typedef struct OS3_GrabJob {
    CONST_STRPTR Device;
    CONST_STRPTR IntuitionLibrary;
    STRPTR Name;
    APTR Code;
    OS3_MouseGrab *Grab;
    struct Window *Window;
    WORD  Left;
    WORD  Top;
    WORD  Width;
    WORD  Height;
    UWORD What;
    UWORD Pad;
} OS3_GrabJob;

_Static_assert(sizeof(OS3_GrabJob) == 36, "OS3_GrabJob is shared between the 68k and the PPC");

#if defined(__mc68000__)

#include <exec/interrupts.h>
#include <devices/inputevent.h>

#define OS3_GRAB_EVENTS 4

struct IntuitionBase;

struct OS3_MouseGrab {
    struct Interrupt Handler;
    struct IntuitionBase *Intuition;
    struct Window *Window;
    WORD  Left;
    WORD  Top;
    WORD  Width;
    WORD  Height;
    UWORD What;
    UWORD Held;
    UWORD Alive;
    ULONG Seconds;
    struct InputEvent Extra[OS3_GRAB_EVENTS];
    struct IEPointerPixel Place[OS3_GRAB_EVENTS];
};

struct InputEvent *OS3_GrabHandler68k(struct InputEvent *list __asm__("a0"),
                                      OS3_MouseGrab *grab __asm__("a1"));
ULONG OS3_GrabMouse68k(OS3_GrabJob *job __asm__("a0"));

ULONG OS3_WarpMouse68k(struct Window *window __asm__("a0"),
                       CONST_STRPTR device __asm__("a1"),
                       LONG x __asm__("d0"),
                       LONG y __asm__("d1"));
ULONG OS3_SetDeltaMoves68k(struct Window *window __asm__("a0"),
                           APTR intuition __asm__("a1"),
                           LONG on __asm__("d0"));

#else

extern void OS3_WarpMouse68k(void);
extern void OS3_SetDeltaMoves68k(void);
extern void OS3_GrabHandler68k(void);
extern void OS3_GrabMouse68k(void);

#endif

#endif /* SDL_os3mouse_68k_h_ */
