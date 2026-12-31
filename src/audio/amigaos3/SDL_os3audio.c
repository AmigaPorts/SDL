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

#if SDL_AUDIO_DRIVER_AHI

#include "SDL_audio.h"
#include "SDL_timer.h"
#include "../SDL_audio_c.h"
#include "../SDL_sysaudio.h"
#include "SDL_os3audio.h"
#ifdef WARPUP
#include "../../core/warpos/SDL_wosquiet.h"
#endif

#ifdef WARPUP
#pragma pack(push,2)
#endif
#include <proto/exec.h>
#include <proto/dos.h>
#include <exec/memory.h>
#ifdef WARPUP
#pragma pack(pop)
#endif

#define OS3AHI_DRIVER_NAME "ahi"
#define OS3AHI_RESTART_CAPTURE_THRESHOLD 500

static void OS3AHI_FinishRequest(struct SDL_PrivateAudioData *hidden, int index, SDL_bool abort_request)
{
    struct IORequest *request;

    if (!hidden->pending[index] || !hidden->req[index]) {
        return;
    }

    request = (struct IORequest *)hidden->req[index];
    if (abort_request && !CheckIO(request)) {
        AbortIO(request);
    }
    WaitIO(request);
    hidden->pending[index] = SDL_FALSE;
}

static void OS3AHI_CloseAhiDevice(struct SDL_PrivateAudioData *hidden)
{
    if (hidden->req[1]) {
        OS3AHI_FinishRequest(hidden, 1, SDL_TRUE);
    }
    if (hidden->req[0]) {
        OS3AHI_FinishRequest(hidden, 0, SDL_TRUE);
    }

    hidden->link = NULL;
    if (hidden->device_open) {
        CloseDevice((struct IORequest *)hidden->req[0]);
        hidden->device_open = SDL_FALSE;
    }
    if (hidden->req[1]) {
        FreeVec(hidden->req[1]);
        hidden->req[1] = NULL;
    }
    if (hidden->req[0]) {
        DeleteIORequest((struct IORequest *)hidden->req[0]);
        hidden->req[0] = NULL;
    }
    if (hidden->port) {
        DeleteMsgPort(hidden->port);
        hidden->port = NULL;
    }
}

static int OS3AHI_OpenAhiDevice(struct SDL_PrivateAudioData *hidden)
{
    hidden->port = CreateMsgPort();
    if (!hidden->port) {
        return SDL_SetError("AHI: CreateMsgPort failed");
    }

    hidden->req[0] = (struct AHIRequest *)CreateIORequest(hidden->port, sizeof(struct AHIRequest));
    if (!hidden->req[0]) {
        OS3AHI_CloseAhiDevice(hidden);
        return SDL_SetError("AHI: CreateIORequest failed");
    }

    hidden->req[0]->ahir_Version = 4;
    if (OpenDevice((CONST_STRPTR)AHINAME, AHI_DEFAULT_UNIT,
                   (struct IORequest *)hidden->req[0], 0) != 0) {
        OS3AHI_CloseAhiDevice(hidden);
        return SDL_SetError("AHI: OpenDevice failed");
    }
    hidden->device_open = SDL_TRUE;

    hidden->req[1] = (struct AHIRequest *)AllocVec(sizeof(struct AHIRequest), MEMF_PUBLIC);
    if (!hidden->req[1]) {
        OS3AHI_CloseAhiDevice(hidden);
        return SDL_SetError("AHI: second request allocation failed");
    }
    SDL_memcpy(hidden->req[1], hidden->req[0], sizeof(struct AHIRequest));

    hidden->current = 0;
    hidden->link = NULL;
    hidden->pending[0] = SDL_FALSE;
    hidden->pending[1] = SDL_FALSE;
    hidden->last_capture_ticks = 0;
    return 0;
}

#ifdef WARPUP
static Uint16 WOS_SmallestBlock(int freq)
{
    Uint16 samples = 1024;

    while (freq > 28800 && samples < 32768) {
        freq >>= 1;
        samples <<= 1;
    }
    return samples;
}
#endif

static int OS3AHI_OpenDevice(_THIS, const char *devname)
{
    struct SDL_PrivateAudioData *hidden;
    SDL_AudioFormat test_format;
    ULONG ahi_type = AHIST_S16S;
    int found = 0;

    (void)devname;

    hidden = (struct SDL_PrivateAudioData *)SDL_calloc(1, sizeof(*hidden));
    if (!hidden) {
        return SDL_OutOfMemory();
    }
    _this->hidden = hidden;

    if (_this->spec.channels > 2) {
        _this->spec.channels = 2;
    } else if (_this->spec.channels < 1) {
        _this->spec.channels = 1;
    }

    for (test_format = SDL_FirstAudioFormat(_this->spec.format);
         test_format && !found;
         test_format = SDL_NextAudioFormat()) {
        switch (test_format) {
        case AUDIO_S16MSB:
        case AUDIO_S16LSB:
            test_format = AUDIO_S16MSB;
            ahi_type = (_this->spec.channels == 2) ? AHIST_S16S : AHIST_M16S;
            found = 1;
            break;
        case AUDIO_S8:
        case AUDIO_U8:
            test_format = AUDIO_S8;
            ahi_type = (_this->spec.channels == 2) ? AHIST_S8S : AHIST_M8S;
            found = 1;
            break;
        default:
            break;
        }
        if (found) {
            break;
        }
    }
    if (!found) {
        test_format = AUDIO_S16MSB;
        ahi_type = (_this->spec.channels == 2) ? AHIST_S16S : AHIST_M16S;
    }

    _this->spec.format = test_format;
#ifdef WARPUP
    if (!_this->iscapture && _this->spec.samples < WOS_SmallestBlock(_this->spec.freq)) {
        _this->spec.samples = WOS_SmallestBlock(_this->spec.freq);
    }
#endif
    SDL_CalculateAudioSpec(&_this->spec);

    hidden->ahi_type = ahi_type;
    hidden->ahi_freq = (ULONG)_this->spec.freq;
    hidden->bufsize = (ULONG)_this->spec.size;
    hidden->mixbuf[0] = (Uint8 *)AllocVec(hidden->bufsize, MEMF_PUBLIC);
    hidden->mixbuf[1] = (Uint8 *)AllocVec(hidden->bufsize, MEMF_PUBLIC);
    if (!hidden->mixbuf[0] || !hidden->mixbuf[1]) {
        if (hidden->mixbuf[0]) {
            FreeVec(hidden->mixbuf[0]);
        }
        if (hidden->mixbuf[1]) {
            FreeVec(hidden->mixbuf[1]);
        }
        SDL_free(hidden);
        _this->hidden = NULL;
        return SDL_OutOfMemory();
    }

    SDL_memset(hidden->mixbuf[0], _this->spec.silence, hidden->bufsize);
    SDL_memset(hidden->mixbuf[1], _this->spec.silence, hidden->bufsize);
    return 0;
}

static void OS3AHI_ThreadInit(_THIS)
{
    /* CreateMsgPort allocates a signal for the calling task, so AHI must be
       opened by the SDL audio thread that will wait on that signal. */
    OS3AHI_OpenAhiDevice(_this->hidden);
}

static void OS3AHI_ThreadDeinit(_THIS)
{
    OS3AHI_CloseAhiDevice(_this->hidden);
}

static void OS3AHI_WaitDevice(_THIS)
{
    struct SDL_PrivateAudioData *hidden = _this->hidden;

    if (hidden->device_open && hidden->pending[hidden->current]) {
        OS3AHI_FinishRequest(hidden, hidden->current, SDL_FALSE);
        if (hidden->req[hidden->current]->ahir_Std.io_Error) {
            /* A rejected write completes immediately. Break the chain
               and let the capture thread finish releasing the unit. */
            hidden->link = NULL;
            SDL_Delay(20);
        }
    }
}

static Uint8 *OS3AHI_GetDeviceBuf(_THIS)
{
    struct SDL_PrivateAudioData *hidden = _this->hidden;

    return hidden->device_open ? hidden->mixbuf[hidden->current] : NULL;
}

static void OS3AHI_PlayDevice(_THIS)
{
    struct SDL_PrivateAudioData *hidden = _this->hidden;
    struct AHIRequest *request;
    int current;

    if (!hidden->device_open) {
        return;
    }

    /* SDL normally plays silence while paused. AHI half-duplex units
       reject CMD_READ as long as a write is outstanding. */
    if (SDL_AtomicGet(&_this->paused)) {
        OS3AHI_FinishRequest(hidden, 0, SDL_TRUE);
        OS3AHI_FinishRequest(hidden, 1, SDL_TRUE);
        hidden->link = NULL;
        SDL_Delay(10);
        return;
    }

    current = hidden->current;
    OS3AHI_FinishRequest(hidden, current, SDL_FALSE);
    request = hidden->req[current];
    request->ahir_Std.io_Message.mn_Node.ln_Pri = 60;
    request->ahir_Std.io_Data = hidden->mixbuf[current];
    request->ahir_Std.io_Length = hidden->bufsize;
    request->ahir_Std.io_Offset = 0;
    request->ahir_Std.io_Command = CMD_WRITE;
    request->ahir_Frequency = hidden->ahi_freq;
    request->ahir_Volume = 0x10000L;
    request->ahir_Type = hidden->ahi_type;
    request->ahir_Position = 0x8000L;
    request->ahir_Link = hidden->link;

    SendIO((struct IORequest *)request);
    hidden->pending[current] = SDL_TRUE;
    hidden->link = request;
    hidden->current ^= 1;
}

static void OS3AHI_FillCaptureRequest(struct SDL_PrivateAudioData *hidden,
                                      Uint8 *buffer)
{
    struct AHIRequest *request = hidden->req[0];

    request->ahir_Std.io_Message.mn_Node.ln_Pri = 60;
    request->ahir_Std.io_Data = buffer;
    request->ahir_Std.io_Length = hidden->bufsize;
    request->ahir_Std.io_Offset = 0;
    request->ahir_Std.io_Actual = 0;
    request->ahir_Std.io_Command = CMD_READ;
    request->ahir_Frequency = hidden->ahi_freq;
    request->ahir_Volume = 0x10000L;
    request->ahir_Type = hidden->ahi_type;
    request->ahir_Position = 0x8000L;
    request->ahir_Link = NULL;
}

static void OS3AHI_FlushCapture(_THIS)
{
    struct SDL_PrivateAudioData *hidden = _this->hidden;

    OS3AHI_FinishRequest(hidden, 0, SDL_TRUE);
    hidden->last_capture_ticks = 0;
}

static void OS3AHI_StartCapture(struct SDL_PrivateAudioData *hidden)
{
    OS3AHI_FillCaptureRequest(hidden, hidden->mixbuf[hidden->current]);
    SendIO((struct IORequest *)hidden->req[0]);
    hidden->pending[0] = SDL_TRUE;
    hidden->last_capture_ticks = SDL_GetTicks();
}

static int OS3AHI_CaptureFromDevice(_THIS, void *buffer, int buflen)
{
    struct SDL_PrivateAudioData *hidden = _this->hidden;
    struct IORequest *request;
    SDL_bool retried = SDL_FALSE;
    int completed;
    int copylen;

    if (!hidden->device_open) {
        return -1;
    }

    request = (struct IORequest *)hidden->req[0];
    if (hidden->pending[0] && SDL_GetTicks() - hidden->last_capture_ticks > OS3AHI_RESTART_CAPTURE_THRESHOLD) {
        OS3AHI_FlushCapture(_this);
    }
retry:
    if (!hidden->pending[0]) {
        OS3AHI_StartCapture(hidden);
    }

    /* A unit without an active input can leave CMD_READ pending forever.
       The recording thread owns the reply port and must cancel its own IO. */
    while (!CheckIO(request)) {
        if (SDL_AtomicGet(&_this->paused) || SDL_AtomicGet(&_this->shutdown)) {
            OS3AHI_FlushCapture(_this);
            SDL_memset(buffer, _this->spec.silence, buflen);
            return buflen;
        }
        SDL_Delay(2);
    }
    OS3AHI_FinishRequest(hidden, 0, SDL_FALSE);
    if (request->io_Error == AHIE_HALFDUPLEX && !retried) {
        /* The playback thread may still be cancelling its last write. */
        retried = SDL_TRUE;
        SDL_Delay(20);
        goto retry;
    }
    if (request->io_Error) {
        return SDL_SetError("AHI capture failed (%d)", (int)request->io_Error);
    }

    /* Save io_Actual before reusing the request for the next buffer. */
    copylen = (int)SDL_min(hidden->req[0]->ahir_Std.io_Actual, hidden->bufsize);
    copylen = SDL_min(buflen, copylen);
    if (!copylen) {
        return SDL_SetError("AHI capture returned no data");
    }
    completed = hidden->current;
    hidden->current ^= 1;
    OS3AHI_StartCapture(hidden);
    SDL_memcpy(buffer, hidden->mixbuf[completed], (size_t)copylen);
    return copylen;
}

static void OS3AHI_CloseDevice(_THIS)
{
    struct SDL_PrivateAudioData *hidden = _this->hidden;

    if (!hidden) {
        return;
    }

    /* ThreadDeinit normally owns this cleanup. Keep this fallback for an
       audio-thread creation failure, before ThreadInit has run. */
    OS3AHI_CloseAhiDevice(hidden);
    if (hidden->mixbuf[0]) {
        FreeVec(hidden->mixbuf[0]);
    }
    if (hidden->mixbuf[1]) {
        FreeVec(hidden->mixbuf[1]);
    }
    SDL_free(hidden);
    _this->hidden = NULL;
}

static int OS3AHI_Available(void)
{
    struct MsgPort *port;
    struct AHIRequest *request;
#ifndef WARPUP
    struct Process *process;
    APTR old_window;
#endif
    int available = 0;

    port = CreateMsgPort();
    if (!port) {
        return 0;
    }
    request = (struct AHIRequest *)CreateIORequest(port, sizeof(struct AHIRequest));
    if (!request) {
        DeleteMsgPort(port);
        return 0;
    }

    request->ahir_Version = 4;
#ifdef WARPUP
    if (WOS_OpenDeviceQuiet(AHINAME, AHI_DEFAULT_UNIT, (struct IORequest *)request)) {
        available = 1;
        CloseDevice((struct IORequest *)request);
    }
#else
    process = (struct Process *)FindTask(NULL);
    old_window = process->pr_WindowPtr;
    process->pr_WindowPtr = (APTR)-1L;
    if (OpenDevice((CONST_STRPTR)AHINAME, AHI_DEFAULT_UNIT,
                   (struct IORequest *)request, 0) == 0) {
        available = 1;
        CloseDevice((struct IORequest *)request);
    }
    process->pr_WindowPtr = old_window;
#endif

    DeleteIORequest((struct IORequest *)request);
    DeleteMsgPort(port);
    return available;
}

static SDL_bool OS3AHI_Init(SDL_AudioDriverImpl *impl)
{
    if (!OS3AHI_Available()) {
        return SDL_FALSE;
    }

    impl->OpenDevice = OS3AHI_OpenDevice;
    impl->ThreadInit = OS3AHI_ThreadInit;
    impl->ThreadDeinit = OS3AHI_ThreadDeinit;
    impl->PlayDevice = OS3AHI_PlayDevice;
    impl->GetDeviceBuf = OS3AHI_GetDeviceBuf;
    impl->WaitDevice = OS3AHI_WaitDevice;
    impl->CaptureFromDevice = OS3AHI_CaptureFromDevice;
    impl->FlushCapture = OS3AHI_FlushCapture;
    impl->CloseDevice = OS3AHI_CloseDevice;

    impl->OnlyHasDefaultOutputDevice = SDL_TRUE;
    impl->OnlyHasDefaultCaptureDevice = SDL_TRUE;
    impl->HasCaptureSupport = SDL_TRUE;
    impl->ProvidesOwnCallbackThread = SDL_FALSE;
    return SDL_TRUE;
}

AudioBootStrap OS3AHI_bootstrap = {
    OS3AHI_DRIVER_NAME, "AmigaOS AHI Audio", OS3AHI_Init, SDL_FALSE
};

#endif /* SDL_AUDIO_DRIVER_AHI */
