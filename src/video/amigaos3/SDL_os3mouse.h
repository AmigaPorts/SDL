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

#endif /* SDL_os3mouse_h_ */
