#ifndef SDL_wosshow_h_
#define SDL_wosshow_h_

#include "../SDL_sysvideo.h"

#ifdef SDL_VIDEO_DRIVER_AMIGAOS3
extern SDL_bool WOS_ShowPicture(SDL_Window *window, const SDL_Surface *picture);
extern SDL_bool WOS_ReadPicture(SDL_Window *window, SDL_Surface *picture);
#else
static SDL_INLINE SDL_bool WOS_ShowPicture(SDL_Window *window, const SDL_Surface *picture)
{
    (void)window;
    (void)picture;
    return SDL_FALSE;
}

static SDL_INLINE SDL_bool WOS_ReadPicture(SDL_Window *window, SDL_Surface *picture)
{
    (void)window;
    (void)picture;
    return SDL_FALSE;
}
#endif

#endif /* SDL_wosshow_h_ */
