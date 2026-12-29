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

#ifdef SDL_FILESYSTEM_AMIGAOS4

/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * */
/* System dependent filesystem routines                                */

#include "../SDL_sysfilesystem.h"
#include "SDL_sysfilesystem_amigaos4.h"
#include "../../video/amigaos4/SDL_os4library.h"
#include "../../main/amigaos4/SDL_os4debug.h"

#include <proto/dos.h>
#include <proto/exec.h>

bool OS4_CreateDirTree(const char *path)
{
    bool success = false;

    if (!IDOS) {
        return SDL_SetError("IDOS nullptr");
    }

    char *temp = SDL_strdup(path);

    if (!temp) {
        return SDL_SetError("Failed to create temporary path");
    }

    const size_t len = SDL_strlen(temp);

    if (len < 1) {
        SDL_free(temp);
        return SDL_SetError("Empty string");
    }

    if (temp[len - 1] == '/') {
        temp[len - 1] = '\0';
    }

    BPTR lock = IDOS->CreateDirTree(temp);
    if (lock) {
        success = true;
        IDOS->UnLock(lock);
    } else {
        const int32 err = IDOS->IoErr();
        dprintf("Failed to create dir tree '%s' (err %ld)\n", temp, err);
        if (err == ERROR_OBJECT_EXISTS) {
            dprintf("Object already exists -> success\n");
            success = true;
        } else {
            SDL_SetError("CreateDirTree() failed");
        }
    }

    SDL_free(temp);

    return success;
}

char *SDL_SYS_GetBasePath(void)
{
    char *buffer = NULL;
    const char *const basePath = "PROGDIR:";

    size_t len = SDL_strlen(basePath) + 1;

    buffer = (char *)SDL_calloc(1, len);
    if (!buffer) {
        SDL_OutOfMemory();
        return NULL;
    }

    SDL_snprintf(buffer, len, "%s", basePath);

    return buffer;
}

char *SDL_SYS_GetExeName(void)
{
    if (!IDOS) {
        SDL_SetError("IDOS nullptr");
        return NULL;
    }

    const size_t maxPathLen = 255;
    char pathBuffer[maxPathLen];
    char *appName = NULL;

    if (IDOS->GetCliProgramName(pathBuffer, maxPathLen - 1)) {
        dprintf("GetCliProgramName: '%s'\n", pathBuffer);
    } else {
        dprintf("Failed to get CLI program name, checking task node\n");

        struct Task *me = IExec->FindTask(NULL);
        SDL_snprintf(pathBuffer, maxPathLen, "%s", ((struct Node *)me)->ln_Name);
    }

    appName = SDL_strdup(pathBuffer);

    dprintf("Application name: '%s'\n", appName);
    return appName;
}

char *SDL_SYS_GetPrefPath(const char *org, const char *app)
{
    const char *const envPath = "ENVARC:";
    size_t len = SDL_strlen(envPath) + 1;
    char *buffer = NULL;

    if (*org) {
        len += SDL_strlen(org) + 1;
    }

    if (*app) {
        len += SDL_strlen(app) + 1;
    }

    buffer = (char *)SDL_calloc(1, len);
    if (!buffer) {
        SDL_OutOfMemory();
        return NULL;
    }

    SDL_snprintf(buffer, len, envPath);

    if (*org) {
        SDL_snprintf(buffer + SDL_strlen(buffer), len - SDL_strlen(buffer), "%s/", org);
    }

    if (*app) {
        SDL_snprintf(buffer + SDL_strlen(buffer), len - SDL_strlen(buffer), "%s/", app);
    }

    if (OS4_CreateDirTree(buffer)) {
        return buffer;
    }

    SDL_free(buffer);
    return NULL;
}

char *SDL_SYS_GetUserFolder(SDL_Folder folder)
{
    const char *const path = "PROGDIR:";
    const size_t pathLen = strlen(path) + 1;
    char *folderPath = NULL;

    switch (folder) {
    case SDL_FOLDER_HOME:
    case SDL_FOLDER_DOCUMENTS:
        folderPath = SDL_malloc(pathLen);
        if (folderPath) {
            SDL_snprintf(folderPath, pathLen, "%s", path);
        } else {
            SDL_OutOfMemory();
        }
        break;
    default:
        SDL_SetError("Unsupported user folder");
        break;
    }

    return folderPath;
}

char *SDL_SYS_GetCurrentDirectory(void)
{
    if (!IDOS) {
        SDL_SetError("IDOS nullptr");
        return NULL;
    }

    BPTR lock = IDOS->GetCurrentDir();

    if (!lock) {
        SDL_SetError("Failed to get the lock to the current directory");
        return NULL;
    }

    char buffer[MAX_DOS_PATH];

    const int32 success = IDOS->NameFromLock(lock, buffer, sizeof(buffer));

    if (!success) {
        SDL_SetError("Failed to get name from lock (err %ld)", IDOS->IoErr());
        return NULL;
    }

    const size_t bufferLen = SDL_strlen(buffer);
    const size_t len = bufferLen + 2;
    const char lastChar = buffer[bufferLen - 1];

    char *result = SDL_malloc(len);

    if (!result) {
        SDL_OutOfMemory();
        return NULL;
    }

    if (lastChar == ':') {
        SDL_snprintf(result, len, "%s", buffer);
    } else {
        SDL_snprintf(result, len, "%s/", buffer);
    }

    dprintf("Current dir: %s\n", result);
    return result;
}

char *SDL_SYS_GetCachePath(const char *org, const char *app)
{
    // We could return NULL but SDL3 docs say app should then
    // use SDL_GetPrefPath() which uses ENVARC: and that doesn't
    // sound proper for temporary files. So this is just falling
    // back to PROGDIR:.

    return SDL_SYS_GetBasePath();
}

#endif // SDL_FILESYSTEM_AMIGAOS4
