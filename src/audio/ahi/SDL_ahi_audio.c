/*
  Simple DirectMedia Layer
  Copyright (C) 1997-2022 Sam Lantinga <slouken@libsdl.org>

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

#include "SDL_audio.h"
#include "SDL_timer.h"
#include "../SDL_audio_c.h"
#include "../SDL_sysaudio.h"
#include "SDL_ahi_audio.h"

#include "../../core/morphos/SDL_cpu.h"

#include <sys/param.h>

#include <dos/dos.h>
#include <exec/execbase.h>
#include <proto/exec.h>

#define RESTART_CAPTURE_THRESHOLD 	 500

static Fixed AHI_Volume = 0x10000;

void AHI_Mute(ULONG mute)
{
	AHI_Volume = mute ? 0 : 0x10000;
}

static void AHI_DetectDevices(void)
{
	D("[%s]\n", __FUNCTION__);

	SDL_AudioSpec output, capture;
	SDL_zero(output);
	output.freq = 44100;
	output.format = AUDIO_S16MSB;
	output.channels = 2;

	SDL_zero(capture);
	capture.freq = 44100;
	capture.format = AUDIO_S16MSB;
	capture.channels = 1;

	/* OnlyHasDefault*Device: SDL_OpenAudioDevice() only accepts the default
	   names, so the listed devices must carry them to be openable by name */
	SDL_AddAudioDevice(SDL_FALSE, DEFAULT_OUTPUT_DEVNAME, &output, (void *)((size_t)0x1));
	SDL_AddAudioDevice(SDL_TRUE, DEFAULT_INPUT_DEVNAME, &capture, (void *)((size_t)0x2));
}

static void AHI_WaitDevice(_THIS)
{
	MOSAudioData *hidden = this->hidden;
	struct AHIRequest *req = &hidden->req[hidden->current_buffer];

	if (req->ahir_Std.io_Data) {
		/* WaitIO() also removes the reply from the port: a GetMsg() here
		   could take the reply of the other request */
		WaitIO((struct IORequest *)req);

		req->ahir_Std.io_Data = NULL;
	}
}

static void AHI_PlayDevice(_THIS)
{
	MOSAudioData *hidden = this->hidden;
	struct AHIRequest *req, *link = NULL;
	ULONG current;

	current = hidden->current_buffer;
	req = &hidden->req[current];

	if (hidden->playing) {
		link = &hidden->req[hidden->previous_buffer];

		/* The request this one should follow already finished: AHI played
		   silence in between. Keep one more buffer in flight from now on.
		   A machine fast enough never gets here and keeps 2 requests. */
		if (CheckIO((struct IORequest *)link)) {
			link = NULL;
			if (hidden->requests < AHI_MAX_REQUESTS) {
				hidden->requests++;
				D("[%s] AHI chain broke, now %ld requests\n", __FUNCTION__, (LONG)hidden->requests);
			}
		}
	}

	req->ahir_Std.io_Data    = (APTR)hidden->buffers[current];
	req->ahir_Std.io_Length  = hidden->audioBufferSize;
	req->ahir_Std.io_Offset  = 0;
	req->ahir_Frequency      = this->spec.freq;
	req->ahir_Volume         = AHI_Volume;
	req->ahir_Type           = hidden->sample_format;
	req->ahir_Position       = 0x8000;
	req->ahir_Link           = link;

	/* A slot added to the rotation is free, so the next callback runs at
	   once and the extra buffer is queued right away */
	hidden->previous_buffer = current;
	hidden->current_buffer = (current + 1) % hidden->requests;
	hidden->playing = 1;

	SendIO((struct IORequest *)req);
}

static Uint8 * AHI_GetDeviceBuf(_THIS)
{
	MOSAudioData *hidden = this->hidden;
	return (Uint8 *) hidden->buffers[hidden->current_buffer];
}

static void AHI_CloseDevice(_THIS)
{
	MOSAudioData *hidden = this->hidden;
	int i;

	for (i = 0; i < AHI_MAX_REQUESTS; i++) {
		if (hidden->buffers[i]) {
			SDL_free(hidden->buffers[i]);
			hidden->buffers[i] = NULL;
		}
	}

	this->hidden = NULL;

	/* No request is in flight any more, see AHI_ThreadDeinit() */
	if (hidden->deviceOpen)
		CloseDevice((struct IORequest *)&hidden->req[0].ahir_Std);
	SDL_free(hidden);
}

static void AHI_ThreadInit(_THIS)
{
	MOSAudioData *hidden = this->hidden;
	int i;

	hidden->ahiport.mp_Node.ln_Pri = 60;
	hidden->ahiport.mp_Flags = PA_SIGNAL;
	hidden->ahiport.mp_SigBit = SIGBREAKB_CTRL_E;
	hidden->ahiport.mp_SigTask = SysBase->ThisTask;

	NEWLIST(&hidden->ahiport.mp_MsgList);

	for (i = 1; i < AHI_MAX_REQUESTS; i++)
		bcopy(&hidden->req[0], &hidden->req[i], sizeof(hidden->req[i]));
}

/* Run by the audio thread when it stops. The reply port signals this task,
   so the requests still in flight can only be aborted and waited for here,
   before AHI_CloseDevice() frees their buffers. */
static void AHI_ThreadDeinit(_THIS)
{
	MOSAudioData *hidden = this->hidden;
	SDL_bool pending[AHI_MAX_REQUESTS];
	int i;

	for (i = 0; i < AHI_MAX_REQUESTS; i++) {
		if (this->iscapture)
			pending[i] = i == 0 ? hidden->requestSent : SDL_FALSE;
		else
			pending[i] = hidden->req[i].ahir_Std.io_Data ? SDL_TRUE : SDL_FALSE;
	}

	/* Abort them all first: the queued requests are linked to the playing one */
	for (i = 0; i < AHI_MAX_REQUESTS; i++) {
		if (pending[i])
			AbortIO((struct IORequest *)&hidden->req[i]);
	}
	for (i = 0; i < AHI_MAX_REQUESTS; i++) {
		if (pending[i]) {
			WaitIO((struct IORequest *)&hidden->req[i]);
			hidden->req[i].ahir_Std.io_Data = NULL;
		}
	}
	hidden->requestSent = SDL_FALSE;

	/* The thread pool task may run other work: don't leave the port signal set */
	SetSignal(0, SIGBREAKF_CTRL_E);
}

static int AHI_OpenDevice(_THIS, const char *devname)
{
	MOSAudioData *hidden;
	SDL_AudioFormat test_format;
	int sample_format = -1;
	int i;

	switch (this->spec.format) {
		case AUDIO_F32LSB:
		case AUDIO_F32MSB:
		case AUDIO_S32LSB:
            this->spec.format = AUDIO_S32MSB;
			break;
		case AUDIO_S16LSB:
		default:
			this->spec.format = AUDIO_S16MSB;
			break;
	}
	/*if ((this->spec.format & 0xff) != 8)
		 this->spec.format = AUDIO_S16MSB;*/

	test_format = SDL_FirstAudioFormat(this->spec.format);

	while (sample_format < 0 && test_format) {

		switch (test_format) {
			case AUDIO_U8:
			case AUDIO_S8:
				sample_format = this->spec.channels == 1 ? AHIST_M8S : AHIST_S8S;
				break;
			break;
			case AUDIO_S16LSB:
			case AUDIO_S16MSB:
				sample_format = this->spec.channels == 1 ? AHIST_M16S : AHIST_S16S;
				break;
			case AUDIO_S32LSB:
			case AUDIO_S32MSB:
				sample_format = this->spec.channels == 1 ? AHIST_M32S : AHIST_S32S;
				break;
			default:
				D("[%s] unsupported SDL format 0x%ld\n", __FUNCTION__, test_format);
				test_format = SDL_NextAudioFormat();
				break;
		}
	}

	if (sample_format < 0)
		return SDL_SetError("Unsupported audio format");

	D("[%s] AHI sample format is %ld\n", __FUNCTION__, sample_format);

	if (this->spec.channels > 2)
		this->spec.channels = 2;

	if (this->spec.samples > 1024) {
		this->spec.samples = MAX(this->spec.freq / 20, 256);
		this->spec.samples = (this->spec.samples + 7) & ~7;
	}

	/* Update the fragment size as size in bytes */
	SDL_CalculateAudioSpec(&this->spec);

	/* Zeroed: AHI_CloseDevice() frees what got allocated if this fails */
	hidden = SDL_calloc(1, sizeof(MOSAudioData));

	if (hidden == NULL)
		return SDL_OutOfMemory();

	this->hidden = hidden;

	hidden->req[0].ahir_Std.io_Message.mn_ReplyPort = &hidden->ahiport;
	hidden->req[0].ahir_Std.io_Message.mn_Length = sizeof(struct AHIRequest);
	hidden->req[0].ahir_Std.io_Command = CMD_WRITE;
	hidden->req[0].ahir_Std.io_Data = NULL;
	hidden->req[0].ahir_Version = 6;

	hidden->audioBufferSize = this->spec.size;
	for (i = 0; i < AHI_MAX_REQUESTS; i++) {
		hidden->buffers[i] = (Uint8 *) SDL_malloc(hidden->audioBufferSize);
		if (hidden->buffers[i] == NULL) {
			SDL_SetError("No memory for audio buffer");
			return -1;
		}
		SDL_memset(hidden->buffers[i], this->spec.silence, hidden->audioBufferSize);
	}

	//hidden->convert = convert;
	hidden->current_buffer = 0;
	hidden->previous_buffer = 0;
	hidden->requests = 2;
	hidden->sample_format = sample_format;
	hidden->playing = 0;
	hidden->requestSent = SDL_FALSE;

	if (OpenDevice(AHINAME, 0, (struct IORequest *)&hidden->req[0].ahir_Std, 0) != 0) {
		SDL_SetError("Unable to open ahi.device unit 0! Error code %d.\n", hidden->req[0].ahir_Std.io_Error);
		return -1;
	}
	hidden->deviceOpen = SDL_TRUE;
	return 0;
}

static void AHI_FillCaptureRequest(struct AHIRequest *request, void *buffer, int length, int frequency, int type)
{
    request->ahir_Std.io_Message.mn_Node.ln_Pri = 60;
    request->ahir_Std.io_Data    = buffer,
    request->ahir_Std.io_Length  = length;
    request->ahir_Std.io_Command = CMD_READ;
    request->ahir_Volume = AHI_Volume;
    request->ahir_Position = 0x8000;
    request->ahir_Link = NULL;
    request->ahir_Frequency = frequency;
    request->ahir_Type = type;
}

static int AHI_CaptureFromDevice(_THIS, void *buffer, int buflen)
{
	struct AHIRequest  *request;
	MOSAudioData *hidden = this->hidden;
	Uint32 now;
	UBYTE current;
	size_t copyLen;
    void *completedBuffer;

	now = SDL_GetTicks();
	current = hidden->current_buffer;
	request = &hidden->req[0];

    if (hidden->lastCaptureTicks == 0 || (now - hidden->lastCaptureTicks) > RESTART_CAPTURE_THRESHOLD) {

	    if (hidden->requestSent)
            WaitIO((struct IORequest *)request);

        AHI_FillCaptureRequest(
            request,
            hidden->buffers[current],
            this->spec.size,
            this->spec.freq,
            hidden->sample_format);

        request->ahir_Std.io_Offset = 0;

        D("[%s] Start recording\n", __FUNCTION__);

        DoIO((struct IORequest *)request);
        hidden->requestSent = SDL_FALSE;

		current = 1 - current;

    } else {
		if (hidden->requestSent)
            WaitIO((struct IORequest *)request);
    }

    AHI_FillCaptureRequest(
        request,
        hidden->buffers[current],
        this->spec.size,
        this->spec.freq,
        hidden->sample_format);

    SendIO((struct IORequest *)request);
    hidden->requestSent = SDL_TRUE;

	current = 1 - current;

    completedBuffer = hidden->buffers[current];

    copyLen = MIN(buflen, this->spec.size);

    SDL_memcpy(buffer, completedBuffer, copyLen);

    hidden->lastCaptureTicks = now;
    hidden->current_buffer = current;

    return copyLen;
}

static SDL_bool AHI_Init(SDL_AudioDriverImpl * impl)
{
	/* Set the function pointers */
	impl->DetectDevices = AHI_DetectDevices;
	impl->OpenDevice = AHI_OpenDevice;
	impl->ThreadInit = AHI_ThreadInit;
	impl->ThreadDeinit = AHI_ThreadDeinit;
	impl->PlayDevice = AHI_PlayDevice;
	impl->WaitDevice = AHI_WaitDevice;
	impl->CaptureFromDevice = AHI_CaptureFromDevice;
	impl->GetDeviceBuf = AHI_GetDeviceBuf;
	impl->CloseDevice = AHI_CloseDevice;

	impl->ProvidesOwnCallbackThread = SDL_FALSE;
	impl->HasCaptureSupport = SDL_TRUE;
	impl->OnlyHasDefaultOutputDevice = SDL_TRUE;
	impl->OnlyHasDefaultCaptureDevice = SDL_TRUE;

	return SDL_TRUE;   /* this audio target is available. */
}

AudioBootStrap AHIAUD_bootstrap = {
    "ahi", "MorphOS AHI audio driver", AHI_Init, SDL_FALSE
};
