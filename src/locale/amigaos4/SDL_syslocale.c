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

#include "../../SDL_internal.h"
#include "../SDL_syslocale.h"
#include "../../main/amigaos4/SDL_os4debug.h"

#include <proto/locale.h>

typedef struct OS4_Language
{
    const char *name;
    const char *code;
} OS4_Language;

static const OS4_Language OS4_Languages[] =
{
    { "albanian", "sq" },
    { "bosnian", "bs" },
    { "bulgarian", "bg" },
    { "catalan", "ca" },
    { "croatian", "hr" },
    { "czech", "cs" },
    { "danish", "da" },
    { "dutch", "nl" },
    { "english", "en" },
    { "english-british", "en_GB" },
    { "esperanto", "eo" },
    { "estonian", "et" },
    { "faroese", "fo" },
    { "finnish", "fi" },
    { "french", "fr" },
    { "german", "de" },
    { "greek", "el" },
    { "hungarian", "hu" },
    { "icelandic", "is" },
    { "irish", "ga" },
    { "italian", "it" },
    { "latvian", "lv" },
    { "lithuanian", "lt" },
    { "macedonian", "mk" },
    { "norwegian", "nb" },
    { "norwegian-nynorsk", "nn" },
    { "polish", "pl" },
    { "portuguese", "pt" },
    { "portuguese-brazil", "pt_BR" },
    { "romanian", "ro" },
    { "serbian", "sr" },
    { "slovak", "sk" },
    { "slovenian", "sl" },
    { "spanish", "es" },
    { "swedish", "sv" },
    { "turkish", "tr" },
    { "ukrainian", "uk" },
    { NULL, NULL }
};

static const char *OS4_FindLanguage(const char *lang)
{
    for (int i = 0; OS4_Languages[i].name; i++) {
        if (SDL_strcasecmp(OS4_Languages[i].name, lang) == 0) {
            return OS4_Languages[i].code;
        }
    }

    return NULL;
}

void SDL_SYS_GetPreferredLocales(char *buf, size_t buflen)
{
    if (!ILocale) {
        dprintf("ILocale nullptr\n");
        return;
    }

    struct Locale *locale = ILocale->OpenLocale(NULL);

    if (!locale) {
        dprintf("Failed to open locale\n");
        return;
    }

    for (size_t i = 0; i < SDL_arraysize(locale->loc_PrefLanguages); i++) {
        const char *lang = locale->loc_PrefLanguages[i];

        if (!lang) {
            break;
        }

        const char *code = OS4_FindLanguage(lang);

        dprintf("%zu: %s - %s\n", i, lang, code ? code : "");

        if (!code) {
            continue;
        }

        if (buf[0] != '\0') {
            SDL_strlcat(buf, ",", buflen);
        }

        SDL_strlcat(buf, code, buflen);
    }

    ILocale->CloseLocale(locale);

    dprintf("%s\n", buf);

    if (buf[0] == '\0') {
        SDL_strlcat(buf, "en", buflen);
    }

    // TODO: country
}

/* vi: set ts=4 sw=4 expandtab: */
