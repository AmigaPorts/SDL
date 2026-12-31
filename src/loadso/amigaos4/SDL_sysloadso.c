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

#ifdef SDL_LOADSO_AMIGAOS4

/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * */
/* System dependent library loading routines                           */

#include <proto/elf.h>
#include <proto/dos.h>

#include "SDL_loadso.h"
#include "../../video/amigaos4/SDL_os4library.h"

#include "../../main/amigaos4/SDL_os4debug.h"

typedef struct
{
    Elf32_Handle elf_handle;
    APTR shared_object;
} OS4_ObjectHandle;

static Elf32_Handle OS4_RootHandle;

// Open once from main task. Loading should work then from threads, too.
void OS4_InitSharedObject(void)
{
    if (OS4_RootHandle) {
        return;
    }

    if (!IDOS) {
        dprintf("IDOS nullptr\n");
        return;
    }

    BPTR seglist = IDOS->GetProcSegList(NULL, GPSLF_RUN);

    if (!seglist) {
        dprintf("GetProcSegList failed\n");
        return;
    }

    const int32 count = IDOS->GetSegListInfoTags(seglist, GSLI_ElfHandle, &OS4_RootHandle, TAG_DONE);

    if (count < 1 || OS4_RootHandle == NULL) {
        dprintf("GetSegListInfoTags failed (count %ld, rootHandle %p)\n", count, OS4_RootHandle);
        return;
    }

    dprintf("Root handle %p\n", OS4_RootHandle);
}

void *
SDL_LoadObject(const char *sofile)
{
    if (!IElf) {
        SDL_SetError("IElf nullptr");
        return NULL;
    }

    if (!IDOS) {
        SDL_SetError("IDOS nullptr");
        return NULL;
    }

    if (!OS4_RootHandle) {
        SDL_SetError("No root handle");
        return NULL;
    }

    OS4_ObjectHandle *handle = SDL_calloc(1, sizeof(OS4_ObjectHandle));

    if (!handle) {
        SDL_OutOfMemory();
        return NULL;
    }

    Elf32_Handle reloaded = IElf->OpenElfTags(OET_ElfHandle, OS4_RootHandle, TAG_DONE);

    if (!reloaded) {
        SDL_SetError("OpenElfTags failed");
        SDL_free(handle);
        return NULL;
    }

    APTR so = IElf->DLOpen(reloaded, sofile, ELF32_RTLD_LOCAL);

    if (!so) {
        SDL_SetError("DLOpen failed for '%s'", sofile);
        SDL_free(handle);
        IElf->CloseElfTags(reloaded, CET_ReClose, TRUE, TAG_DONE);
        return NULL;
    }

    dprintf("'%s' loaded\n", sofile);

    handle->elf_handle = reloaded;
    handle->shared_object = so;

    return handle;
}

void *
SDL_LoadFunction(void *handle, const char *name)
{
    if (!IElf) {
        SDL_SetError("IElf nullptr");
        return NULL;
    }

    if (!handle) {
        SDL_InvalidParamError("handle");
        return NULL;
    }

    void *symbol = NULL;
    APTR address = NULL;
    OS4_ObjectHandle *oh = handle;

    Elf32_Error result = IElf->DLSym(oh->elf_handle, oh->shared_object, name, &address);

    if (result == ELF32_NO_ERROR) {
        symbol = address;
        dprintf("Symbol '%s' found at %p\n", name, address);
    } else {
        dprintf("Symbol '%s' not found\n", name);
        SDL_SetError("Symbol '%s' not found", name);
    }

    return symbol;
}

void SDL_UnloadObject(void *handle)
{
    if (!IElf) {
        dprintf("IElf nullptr\n");
        return;
    }

    if (!handle) {
        return;
    }

    OS4_ObjectHandle *oh = handle;

#ifdef DEBUG
    Elf32_Error result =
#endif
        IElf->DLClose(oh->elf_handle, oh->shared_object);

    dprintf("DLClose %s\n", (result == ELF32_NO_ERROR) ? "OK" : "failed");

    IElf->CloseElfTags(oh->elf_handle, CET_ReClose, TRUE, TAG_DONE);

    SDL_free(handle);
}

#endif /* SDL_LOADSO_AMIGAOS4 */

/* vi: set ts=4 sw=4 expandtab: */
