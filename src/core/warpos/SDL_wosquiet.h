#ifndef SDL_wosquiet_h_
#define SDL_wosquiet_h_

#define WOS_QUIET_LIBRARY 0
#define WOS_QUIET_DEVICE  1
#define WOS_QUIET_DRAWER  2

struct Library;
struct IORequest;

extern struct Library *WOS_OpenLibraryQuiet(const char *name, unsigned long version);
extern int WOS_OpenDeviceQuiet(const char *name, unsigned long unit, struct IORequest *request);
extern int WOS_CreateDrawerQuiet(const char *name);

#endif /* SDL_wosquiet_h_ */
