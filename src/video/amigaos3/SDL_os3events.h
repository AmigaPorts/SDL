/*
  SDL2 Video Driver -- AmigaOS 3.x (CyberGraphX)
  IDCMP event pump function declarations.
*/

#ifndef SDL_os3events_h_
#define SDL_os3events_h_

#include "../SDL_sysvideo.h"

extern void OS3_PumpEvents(_THIS);

struct Window;
extern struct Window *OS3_GetFocusWindow(void);

#endif /* SDL_os3events_h_ */
