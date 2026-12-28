#ifndef SDL_os3clipboard_h_
#define SDL_os3clipboard_h_

#include "../SDL_sysvideo.h"

extern int OS3_SetClipboardText(_THIS, const char *text);
extern char *OS3_GetClipboardText(_THIS);
extern SDL_bool OS3_HasClipboardText(_THIS);

extern char *OS3_ToLatin1(const char *text);

#endif /* SDL_os3clipboard_h_ */
