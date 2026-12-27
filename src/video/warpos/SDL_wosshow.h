#ifndef SDL_wosshow_h_
#define SDL_wosshow_h_

#include "../SDL_sysvideo.h"

extern SDL_bool WOS_ShowPicture(SDL_Window *window, const SDL_Surface *picture);
extern SDL_bool WOS_ReadPicture(SDL_Window *window, SDL_Surface *picture);

#endif /* SDL_wosshow_h_ */
