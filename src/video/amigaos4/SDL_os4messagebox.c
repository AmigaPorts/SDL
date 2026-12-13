/*
  Simple DirectMedia Layer
  Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
*/
#include "SDL_internal.h"

#ifdef SDL_VIDEO_DRIVER_AMIGAOS4

#include <proto/intuition.h>

#include <SDL3/SDL_messagebox.h>

#include "SDL_os4messagebox.h"
#include "SDL_os4window.h"
#include "SDL_os4library.h"

#include "../../main/amigaos4/SDL_os4debug.h"

#define BUTTON_BUF_SIZE 1024
#define RIGHTMOST_BUTTON 0

// TODO: error, warning, info (use better requester)
// TODO: unicode

static bool OS4_IsRightToLeft(const SDL_MessageBoxData *messageboxdata)
{
    return (messageboxdata->flags & SDL_MESSAGEBOX_BUTTONS_RIGHT_TO_LEFT) ==
                                    SDL_MESSAGEBOX_BUTTONS_RIGHT_TO_LEFT;
}

static size_t OS4_AppendSafely(char *buffer, size_t pos, size_t size, const char *text)
{
    for ( ; *text; text++) {
        const size_t needed = *text == '%' ? 2 : 1;

        if (pos + needed >= size) {
            return pos;
        }

        buffer[pos++] = *text;

        if (*text == '%') {
            buffer[pos++] = '%';
        }
    }

    return pos;
}

static char *OS4_MakeButtonString(const SDL_MessageBoxData *messageboxdata)
{
    char *buttonBuffer = SDL_calloc(1, BUTTON_BUF_SIZE);

    if (!buttonBuffer) {
        dprintf("Failed to allocate button buffer\n");
        return NULL;
    }

    if (messageboxdata->numbuttons == 0) {
        dprintf("0 buttons, add OK button\n");
        SDL_strlcat(buttonBuffer, "OK", BUTTON_BUF_SIZE);
        return buttonBuffer;
    }

    const bool rightToLeft = OS4_IsRightToLeft(messageboxdata);
    size_t pos = 0;

    if (rightToLeft) {
        // Button N ... Button 1
        for (int b = messageboxdata->numbuttons - 1; b >= 0; b--) {
            pos = OS4_AppendSafely(buttonBuffer, pos, BUTTON_BUF_SIZE, messageboxdata->buttons[b].text);

            if (b != 0) {
                pos = OS4_AppendSafely(buttonBuffer, pos, BUTTON_BUF_SIZE, "|");
            }
        }
    } else {
        // Button 1 ... Button N
        for (int b = 0; b < messageboxdata->numbuttons; b++) {
            pos = OS4_AppendSafely(buttonBuffer, pos, BUTTON_BUF_SIZE, messageboxdata->buttons[b].text);

            if (b != (messageboxdata->numbuttons - 1)) {
                pos = OS4_AppendSafely(buttonBuffer, pos, BUTTON_BUF_SIZE, "|");
            }
        }
    }

    dprintf("String '%s'\n", buttonBuffer);

    return buttonBuffer;
}

static struct Window *OS4_GetWindow(const SDL_MessageBoxData *messageboxdata)
{
    struct Window *syswin = NULL;

    if (messageboxdata->window) {
        SDL_WindowData *data = messageboxdata->window->internal;
        syswin = data->syswin;
    }

    return syswin;
}

bool OS4_ShowMessageBox(const SDL_MessageBoxData *messageboxdata, int *buttonid)
{
    if (!IIntuition) {
        return SDL_SetError("Failed to open IIntuition");
    }

    char *buttonString = OS4_MakeButtonString(messageboxdata);

    if (!buttonString) {
        return SDL_SetError("Failed to make button string");
    }

    dprintf("Flags 0x%X\n", messageboxdata->flags);

    struct EasyStruct es = {
        sizeof(struct EasyStruct),
        0, // Flags
        messageboxdata->title ? messageboxdata->title : "",
        "%s",
        buttonString,
        NULL, // Screen
        NULL  // TagList
    };

    // Amiga button order is 1, 2, ..., N, 0!
    const int amigaButton = IIntuition->EasyRequest(OS4_GetWindow(messageboxdata), &es, 0, messageboxdata->message ? messageboxdata->message : "");

    dprintf("Button %d chosen\n", amigaButton);

    SDL_free(buttonString);

    if (amigaButton < 0) {
        return SDL_SetError("EasyRequest failed");
    }

    if (messageboxdata->numbuttons == 0) {
        return true;
    }

    const bool rightToLeft = OS4_IsRightToLeft(messageboxdata);

    if (rightToLeft) {
        if (amigaButton == RIGHTMOST_BUTTON) {
            *buttonid = messageboxdata->buttons[0].buttonID;
        } else {
            *buttonid = messageboxdata->buttons[messageboxdata->numbuttons - amigaButton].buttonID;
        }
    } else {
        if (amigaButton == RIGHTMOST_BUTTON) {
            *buttonid = messageboxdata->buttons[messageboxdata->numbuttons - 1].buttonID;
        } else {
            *buttonid = messageboxdata->buttons[amigaButton - 1].buttonID;
        }
    }

    dprintf("Mapped button %d\n", *buttonid);

    return true;
}

#endif // SDL_VIDEO_DRIVER_AMIGAOS4
