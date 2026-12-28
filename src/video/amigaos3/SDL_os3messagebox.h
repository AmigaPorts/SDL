#ifndef SDL_os3messagebox_h_
#define SDL_os3messagebox_h_

#include "../SDL_sysvideo.h"

extern int OS3_ShowMessageBox(_THIS, const SDL_MessageBoxData *messageboxdata, int *buttonid);
extern int OS3_ShowEarlyMessageBox(const SDL_MessageBoxData *messageboxdata, int *buttonid);

#endif /* SDL_os3messagebox_h_ */
