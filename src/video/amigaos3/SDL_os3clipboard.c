#include "../../SDL_internal.h"

#if SDL_VIDEO_DRIVER_AMIGAOS3

#include "SDL_os3video.h"
#include "SDL_os3clipboard.h"
#include "SDL_os3services_68k.h"

#define OS3_IFFPARSE (CONST_STRPTR)"iffparse.library"

char *OS3_ToLatin1(const char *text)
{
    return SDL_iconv_string("ISO-8859-1", "UTF-8", text, SDL_strlen(text) + 1);
}

int OS3_SetClipboardText(_THIS, const char *text)
{
    char *latin = OS3_ToLatin1(text);
    OS3_ClipJob job;
    ULONG ok;

    if (!latin) {
        return SDL_OutOfMemory();
    }
    job.Library = OS3_IFFPARSE;
    job.Text    = (UBYTE *)latin;
    job.Length  = (LONG)SDL_strlen(latin);
    ok = OS3_CALL_JOB(OS3_WriteClip68k, &job);
    SDL_free(latin);
    return ok ? 0 : SDL_SetError("OS3: cannot write to the clipboard");
}

char *OS3_GetClipboardText(_THIS)
{
    OS3_ClipJob job;
    char *text = NULL;

    job.Library = OS3_IFFPARSE;
    job.Text    = NULL;
    job.Length  = 0;
    if (OS3_CALL_JOB(OS3_ReadClip68k, &job)) {
        text = SDL_iconv_string("UTF-8", "ISO-8859-1", (const char *)job.Text, (size_t)job.Length + 1);
        FreeVec(job.Text);
    }
    return text ? text : SDL_strdup("");
}

SDL_bool OS3_HasClipboardText(_THIS)
{
    char *text = OS3_GetClipboardText(_this);
    const SDL_bool has = (text && *text) ? SDL_TRUE : SDL_FALSE;

    SDL_free(text);
    return has;
}

#endif /* SDL_VIDEO_DRIVER_AMIGAOS3 */
