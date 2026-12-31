/*
  SDL2 Video Driver -- AmigaOS 3.x (CyberGraphX)
  Mouse/cursor backend: declarations.
*/

#ifndef SDL_os3mouse_h_
#define SDL_os3mouse_h_

#include "../SDL_sysvideo.h"

extern void OS3_InitMouse(void);
extern void OS3_QuitMouse(void);

struct Window;
extern void OS3_ForgetPointer(struct Window *iwin);
extern void OS3_UpdateRelativeMouse(struct Window *iwin);

struct OS3_MouseGrab;
extern struct OS3_MouseGrab *OS3_GetMouseGrab(void);
extern void OS3_KeepMouseGrab(void);
extern void OS3_UpdateMouseGrab(SDL_Window *window);
extern void OS3_SetWindowMouseGrab(_THIS, SDL_Window *window, SDL_bool grabbed);
extern void OS3_SetWindowMouseRect(_THIS, SDL_Window *window);

#endif /* SDL_os3mouse_h_ */
