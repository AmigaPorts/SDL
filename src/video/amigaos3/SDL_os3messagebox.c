#include "../../SDL_internal.h"

#if SDL_VIDEO_DRIVER_AMIGAOS3

#include "SDL_os3video.h"
#include "SDL_os3clipboard.h"
#include "SDL_os3messagebox.h"
#include "SDL_os3services_68k.h"

#define OS3_REQUEST_COLUMNS 60
#define OS3_REQUEST_LINES   30

static char *OS3_RequestText(const char *message)
{
    char *latin = OS3_ToLatin1(message);
    const size_t size = latin ? SDL_strlen(latin) : 0;
    char *text = latin ? (char *)SDL_malloc(size + size / OS3_REQUEST_COLUMNS + 2) : NULL;
    int len = 0, column = 0, space = -1, lines = 1;
    size_t i;

    for (i = 0; text && i < size && lines <= OS3_REQUEST_LINES; i++) {
        const char c = latin[i] == '\t' ? ' ' : latin[i];

        if (c == '\r') {
            continue;
        }
        if (c != '\n' && column == OS3_REQUEST_COLUMNS) {
            if (space >= 0) {
                text[space] = '\n';
                column = len - space - 1;
            } else {
                text[len++] = '\n';
                column = 0;
            }
            space = -1;
            lines++;
        }
        if (c == ' ') {
            space = len;
        }
        text[len++] = c;
        column++;
        if (c == '\n') {
            column = 0;
            space = -1;
            lines++;
        }
    }
    while (len > 0 && text[len - 1] == '\n') {
        len--;
    }
    if (text) {
        text[len] = '\0';
    }
    SDL_free(latin);
    return text;
}

static const SDL_MessageBoxButtonData *OS3_RequestButton(const SDL_MessageBoxData *box, int place)
{
    return &box->buttons[(box->flags & SDL_MESSAGEBOX_BUTTONS_RIGHT_TO_LEFT) ? box->numbuttons - 1 - place : place];
}

static char *OS3_RequestButtons(const SDL_MessageBoxData *box)
{
    size_t size = 3;
    char *text;
    int i, len = 0;

    for (i = 0; i < box->numbuttons; i++) {
        size += SDL_strlen(box->buttons[i].text ? box->buttons[i].text : "") * 2 + 2;
    }
    text = (char *)SDL_malloc(size);
    if (!text) {
        return NULL;
    }
    for (i = 0; i < box->numbuttons; i++) {
        const char *button = OS3_RequestButton(box, i)->text;
        char *latin = OS3_ToLatin1(button && *button ? button : " ");
        const char *c;

        if (i > 0) {
            text[len++] = '|';
        }
        for (c = latin; c && *c; c++) {
            text[len++] = *c == '|' ? '/' : *c;
            if (*c == '%') {
                text[len++] = '%';
            }
        }
        SDL_free(latin);
    }
    text[len] = '\0';
    if (box->numbuttons == 0) {
        SDL_strlcpy(text, "OK", size);
    }
    return text;
}

static struct Window *OS3_RequestWindow(_THIS, const SDL_MessageBoxData *box)
{
    const OS3_WindowData *data = box->window ? (const OS3_WindowData *)box->window->driverdata : NULL;
    const SDL_Window *window;

    if (data && data->window) {
        return data->window;
    }
    for (window = _this ? _this->windows : NULL; window; window = window->next) {
        data = (const OS3_WindowData *)window->driverdata;
        if (data && data->window && data->is_fullscreen) {
            return data->window;
        }
    }
    return NULL;
}

int OS3_ShowMessageBox(_THIS, const SDL_MessageBoxData *messageboxdata, int *buttonid)
{
    char *title = OS3_ToLatin1(messageboxdata->title);
    char *text = OS3_RequestText(messageboxdata->message);
    char *buttons = OS3_RequestButtons(messageboxdata);
    const int count = messageboxdata->numbuttons;
    OS3_RequestJob job;
    LONG answer = -1;

    if (title && text && buttons) {
        job.Library = (CONST_STRPTR)"intuition.library";
        job.Window  = OS3_RequestWindow(_this, messageboxdata);
        job.Title   = (CONST_STRPTR)(*title ? title : NULL);
        job.Format  = (CONST_STRPTR)"%s";
        job.Buttons = (CONST_STRPTR)buttons;
        job.Text    = (CONST_STRPTR)text;
        answer = (LONG)OS3_CALL_JOB(OS3_Request68k, &job);
    }
    SDL_free(title);
    SDL_free(text);
    SDL_free(buttons);

    if (answer < 0 || answer > count) {
        return SDL_SetError("OS3: cannot open the requester");
    }
    *buttonid = count ? OS3_RequestButton(messageboxdata, answer ? answer - 1 : count - 1)->buttonid : -1;
    return 0;
}

int OS3_ShowEarlyMessageBox(const SDL_MessageBoxData *messageboxdata, int *buttonid)
{
    return OS3_ShowMessageBox(SDL_GetVideoDevice(), messageboxdata, buttonid);
}

#endif /* SDL_VIDEO_DRIVER_AMIGAOS3 */
