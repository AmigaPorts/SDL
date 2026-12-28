/*
  SDL2 Video Driver -- AmigaOS 3.x (CyberGraphX)
  Window management function declarations.
*/

#ifndef SDL_os3window_h_
#define SDL_os3window_h_

#include "../SDL_sysvideo.h"

extern int  OS3_CreateWindow(_THIS, SDL_Window *window);
extern void OS3_DestroyWindow(_THIS, SDL_Window *window);
extern void OS3_SetWindowTitle(_THIS, SDL_Window *window);
extern void OS3_SetWindowSize(_THIS, SDL_Window *window);
extern void OS3_FinishWindowSize(SDL_Window *window);
extern void OS3_SetWindowFullscreen(_THIS, SDL_Window *window,
                                    SDL_VideoDisplay *display, SDL_bool fullscreen);
extern void OS3_ShowWindow(_THIS, SDL_Window *window);
extern void OS3_HideWindow(_THIS, SDL_Window *window);
extern void OS3_RaiseWindow(_THIS, SDL_Window *window);
extern int  OS3_SetWindowInputFocus(_THIS, SDL_Window *window);
extern void OS3_SetWindowPosition(_THIS, SDL_Window *window);
extern void OS3_SetWindowLimits(_THIS, SDL_Window *window);
extern int  OS3_GetWindowBordersSize(_THIS, SDL_Window *window, int *top, int *left, int *bottom, int *right);
extern void OS3_SetWindowBordered(_THIS, SDL_Window *window, SDL_bool bordered);
extern void OS3_SetWindowResizable(_THIS, SDL_Window *window, SDL_bool resizable);
extern void OS3_MaximizeWindow(_THIS, SDL_Window *window);
extern void OS3_MinimizeWindow(_THIS, SDL_Window *window);
extern void OS3_RestoreWindow(_THIS, SDL_Window *window);
extern void OS3_CheckIcon(_THIS, SDL_Window *window);
extern int  OS3_FlashWindow(_THIS, SDL_Window *window, SDL_FlashOperation operation);
extern void OS3_StepFlash(SDL_Window *window);
extern SDL_bool OS3_GetWindowWMInfo(_THIS, SDL_Window *window, struct SDL_SysWMinfo *info);
extern void OS3_AcceptDragAndDrop(SDL_Window *window, SDL_bool accept);
extern void OS3_ReadDrops(SDL_Window *window);
#if defined(SDL_AMIGAOS3_MINIGL)
extern int  OS3_CreateWindowFrom(_THIS, SDL_Window *window, const void *native);
extern SDL_bool OS3_HasFixedNativeWindow(SDL_Window *window);
#endif

/* RTG mode fallback: walk display database manually when BestCModeIDTags fails */
extern ULONG OS3_FindRTGMode(int want_w, int want_h, int want_depth);

#endif /* SDL_os3window_h_ */
