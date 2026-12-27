#ifndef SDL_os3window_68k_h_
#define SDL_os3window_68k_h_

#if defined(__mc68000__)

struct Window;

ULONG OS3_SizeWindow68k(struct Window *window __asm__("a0"),
                        APTR intuition __asm__("a1"),
                        ULONG size __asm__("d0"));

#else

extern void OS3_SizeWindow68k(void);

#endif

#endif /* SDL_os3window_68k_h_ */
