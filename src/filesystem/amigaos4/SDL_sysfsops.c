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

#if defined(SDL_FSOPS_AMIGAOS4)

/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * */
// System dependent filesystem routines

#include "../SDL_sysfilesystem.h"
#include "SDL_sysfilesystem_amigaos4.h"
#include "../../main/amigaos4/SDL_os4debug.h"

#include <proto/dos.h>

bool SDL_SYS_EnumerateDirectory(const char *path, SDL_EnumerateDirectoryCallback cb, void *userdata)
{
    if (!IDOS) {
        return SDL_SetError("IDOS nullptr");
    }

    if (!cb) {
        return SDL_SetError("Callback nullptr");
    }

    // TODO: volumes when path is empty?

    if (*path == '\0') {
        return SDL_SetError("Empty path");
    }

    APTR context = IDOS->ObtainDirContextTags(EX_StringNameInput, path, EX_DataFields, (EXF_NAME | EXF_LINK | EXF_TYPE), TAG_DONE);

    if (!context) {
        return SDL_SetError("Failed to obtain dir context for '%s' (err %ld)", path, IDOS->IoErr());
    }

    char dirname[1024];
    const size_t len = strlen(path);
    const char last = path[len - 1];
    const bool hasSeparator = (last == ':') || (last == '/');

    SDL_snprintf(dirname, sizeof(dirname), "%s%s", path, hasSeparator ? "" : "/");

    bool success = true;
    struct ExamineData *data;

    while ((data = IDOS->ExamineDir(context))) {
        // TODO: link handling
        if (EXD_IS_FILE(data) || EXD_IS_DIRECTORY(data)) {
            const int result = cb(userdata, dirname, data->Name);
            if (result == SDL_ENUM_SUCCESS) {
                dprintf("Enumerating dir '%s' stopped after item '%s'\n", dirname, data->Name);
                success = true;
                break;
            } else if (result == SDL_ENUM_FAILURE) {
                SDL_SetError("Callback returned error while enumerating dir '%s', item '%s'", dirname, data->Name);
                success = false;
                break;
            }
        }
    }

    if (data == NULL) {
        const int32 err = IDOS->IoErr();

        if (ERROR_NO_MORE_ENTRIES != err) {
            SDL_SetError("Error %ld while examining path '%s'", err, path);
            success = false;
        }
    }

    IDOS->ReleaseDirContext(context);

    return success;
}

bool SDL_SYS_RemovePath(const char *path)
{
    if (!IDOS) {
        return SDL_SetError("IDOS nullptr");
    }

    const int32 success = IDOS->Delete(path);

    if (success) {
        dprintf("'%s' deleted\n", path);
    } else {
        const int32 err = IDOS->IoErr();
        dprintf("Failed to delete '%s' (err %ld)\n", path, err);
        if (err == ERROR_OBJECT_NOT_FOUND) {
            dprintf("Object doesn't exist -> success\n");
        } else {
            return SDL_SetError("Failed to delete path (err %ld)", err);
        }
    }

    return true;
}

bool SDL_SYS_RenamePath(const char *oldpath, const char *newpath)
{
    if (!IDOS) {
        return SDL_SetError("IDOS nullptr");
    }

    const int32 success = IDOS->Rename(oldpath, newpath);

    if (success) {
        dprintf("'%s' renamed to '%s'\n", oldpath, newpath);
    } else {
        return SDL_SetError("Failed to rename '%s' to '%s' (err %ld)", oldpath, newpath, IDOS->IoErr());
    }

    return true;
}

static bool OS4_CloseFile(BPTR file, const char *name)
{
    const int32 success = IDOS->Close(file);

    if (!success) {
        return SDL_SetError("Closing '%s' failed", name);
    }

    return true;
}

bool SDL_SYS_CopyFile(const char *oldpath, const char *newpath)
{
    if (!IDOS) {
        return SDL_SetError("IDOS nullptr");
    }

    const size_t maxlen = 32 * 1024;

    char *buffer = (char *)SDL_malloc(maxlen);
    if (!buffer) {
        return SDL_OutOfMemory();
    }

    BPTR oldFile = IDOS->Open(oldpath, MODE_OLDFILE);

    if (!oldFile) {
        SDL_free(buffer);
        return SDL_SetError("Failed to open '%s'", oldpath);
    }

    BPTR newFile = IDOS->Open(newpath, MODE_NEWFILE);

    if (!newFile) {
        OS4_CloseFile(oldFile, oldpath);
        SDL_free(buffer);
        return SDL_SetError("Failed to open '%s'", newpath);
    }

    bool result = false;
    int32 readLen = 0;
    int32 writeLen = 0;

    while ((readLen = IDOS->Read(oldFile, buffer, maxlen)) > 0) {
        writeLen = IDOS->Write(newFile, buffer, readLen);
        if (writeLen != readLen) {
            SDL_SetError("Failed to write %ld bytes (error %ld)", readLen, IDOS->IoErr());
            break;
        }
    }

    if (readLen == -1) {
        SDL_SetError("Failed to read (error %ld)", IDOS->IoErr());
    } else if (readLen == 0) {
        dprintf("All read from %s\n", oldpath);
        result = true;
    }

    const bool result2 = OS4_CloseFile(oldFile, oldpath);
    const bool result3 = OS4_CloseFile(newFile, newpath);

    SDL_free(buffer);

    return result && result2 && result3;
}

bool SDL_SYS_CreateDirectory(const char *path)
{
    return OS4_CreateDirTree(path);
}

bool SDL_SYS_GetPathInfo(const char *path, SDL_PathInfo *info)
{
    if (!IDOS) {
        return SDL_SetError("IDOS nullptr");
    }

    struct ExamineData *data = IDOS->ExamineObjectTags(EX_StringNameInput, path, TAG_DONE);

    if (!data) {
        info->type = SDL_PATHTYPE_NONE;
        return SDL_SetError("Failed to examine object '%s' (err %ld)", path, IDOS->IoErr());
    }

    if (EXD_IS_FILE(data)) {
        info->type = SDL_PATHTYPE_FILE;
        info->size = data->FileSize;
    } else if (EXD_IS_DIRECTORY(data)) {
        info->type = SDL_PATHTYPE_DIRECTORY;
    } else {
        info->type = SDL_PATHTYPE_OTHER;
    }

    // TODO: time fields are nanoseconds since Jan 1, 1970.

    IDOS->FreeDosObject(DOS_EXAMINEDATA, data);

    return true;
}

#endif // SDL_FSOPS_AMIGAOS4
