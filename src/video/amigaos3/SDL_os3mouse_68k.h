#ifndef SDL_os3mouse_68k_h_
#define SDL_os3mouse_68k_h_

#if defined(__mc68000__)

struct Window;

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

#endif

#endif /* SDL_os3mouse_68k_h_ */
