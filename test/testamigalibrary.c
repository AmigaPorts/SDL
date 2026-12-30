/* These clients deliberately link without SDL. Run twice to exercise unload. */
#include <stdio.h>
#ifdef SDL_WARPOS_BRIDGE
#include "SDL_warpos_68k.h"
struct Library *SDL2Base;
#define CALL(name, ...) SDL2_##name(__VA_ARGS__)
#elif defined(__AMIGAOS4__)
#include <proto/exec.h>
#include <interfaces/sdl2.h>
#define CALL(name, ...) api->SDL_##name(__VA_ARGS__)
#else
#include "SDL_warpos.h"
#define CALL(name, ...) base->api->SDL_##name(__VA_ARGS__)
#endif

static int test_library(void)
{
    SDL_version version;
    SDL_Window *window = NULL;
    SDL_Surface *surface;
    int result = 20;
#ifdef SDL_WARPOS_BRIDGE
    SDL2Base = SDL_WarpOSOpen68K("PROGDIR:sdl2.library");
    if (!SDL2Base) {
        return 20;
    }
#elif defined(__AMIGAOS4__)
    struct Library *base = IExec->OpenLibrary("PROGDIR:" SDL2LIB_NAME, SDL_MINOR_VERSION);
    struct SDL2IFace *api;
    if (!base) {
        return 20;
    }
    api = (struct SDL2IFace *)IExec->GetInterface(base, "main", 1, NULL);
    if (!api) {
        IExec->CloseLibrary(base);
        return 20;
    }
#else
    SDL_WarpOSBase *base = SDL_WarpOSOpen("PROGDIR:sdl2.library");
    if (!base) {
        return 20;
    }
#endif
    CALL(GetVersion, &version);
    printf("SDL %u.%u.%u\n", version.major, version.minor, version.patch);
    fflush(stdout);
    if (version.major != SDL_MAJOR_VERSION || version.minor != SDL_MINOR_VERSION ||
        CALL(Init, SDL_INIT_VIDEO | SDL_INIT_TIMER) < 0) {
        goto done;
    }
    window = CALL(CreateWindow, "SDL library test", 0, 0, 320, 200, 0);
    if (!window || !(surface = CALL(GetWindowSurface, window))) {
        goto done;
    }
    if (CALL(FillRect, surface, NULL, CALL(MapRGB, surface->format, 37, 159, 110)) < 0 ||
        CALL(UpdateWindowSurface, window) < 0) {
        goto done;
    }
    CALL(Delay, 1500);
    result = 0;
done:
    if (result) {
        printf("SDL error: %s\n", CALL(GetError));
    }
    if (window) {
        CALL(DestroyWindow, window);
    }
    CALL(Quit);
#ifdef SDL_WARPOS_BRIDGE
    CloseLibrary(SDL2Base);
#elif defined(__AMIGAOS4__)
    IExec->DropInterface((struct Interface *)api);
    IExec->CloseLibrary(base);
#else
    SDL_WarpOSClose(base);
#endif
    return result;
}

int main(void)
{
    int i;
    for (i = 0; i < 2; ++i) {
        printf("Opening sdl2.library (pass %d)\n", i + 1);
        fflush(stdout);
        if (test_library()) {
            puts("FAIL");
            return 20;
        }
    }
    puts("PASS");
    return 0;
}
