#include "../../SDL_internal.h"

#if SDL_VIDEO_DRIVER_AMIGAOS3

#include "SDL_os3video.h"
#include "SDL_os3events.h"
#include "SDL_os3keyboard.h"
#include "SDL_os3services_68k.h"
#include "../../events/SDL_keyboard_c.h"

struct Library *OS3_KeymapBase = NULL;

void OS3_InitInput(void)
{
    if (!OS3_KeymapBase) {
        OS3_KeymapBase = OpenLibrary((CONST_STRPTR)"keymap.library", 36UL);
    }
}

void OS3_QuitInput(void)
{
    if (OS3_KeymapBase) {
        CloseLibrary(OS3_KeymapBase);
        OS3_KeymapBase = NULL;
    }
}

void OS3_InitKeyboard(void)
{
    SDL_Keycode *keymap = (SDL_Keycode *)SDL_malloc(SDL_NUM_SCANCODES * sizeof(*keymap));
    OS3_KeyJob job;
    int i;

    SDL_SetScancodeName(SDL_SCANCODE_LGUI, "Left Amiga");
    SDL_SetScancodeName(SDL_SCANCODE_RGUI, "Right Amiga");

    if (!keymap) {
        return;
    }
    job.Library = (CONST_STRPTR)"keymap.library";
    if (OS3_CALL_JOB(OS3_ReadKeys68k, &job)) {
        SDL_GetDefaultKeymap(keymap);
        for (i = 0; i < OS3_KEYS; i++) {
            const SDL_Scancode scancode = OS3_GetScancode(i);
            const UBYTE c = job.Chars[i];

            if (scancode == SDL_SCANCODE_UNKNOWN || (keymap[scancode] & SDLK_SCANCODE_MASK) ||
                c <= 0x20 || (c >= 0x7F && c <= 0xA0)) {
                continue;
            }
            keymap[scancode] = (SDL_Keycode)c;
        }
        SDL_SetKeymap(0, keymap, SDL_NUM_SCANCODES, SDL_FALSE);
    }
    SDL_free(keymap);
}

#endif /* SDL_VIDEO_DRIVER_AMIGAOS3 */
