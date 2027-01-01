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
        return SDL_SetError("Failed to obtain dir context for '%s' (error %ld)", path, IDOS->IoErr());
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
        dprintf("Failed to delete '%s' (error %ld)\n", path, err);
        if (err == ERROR_OBJECT_NOT_FOUND) {
            dprintf("Object doesn't exist -> success\n");
        } else {
            return SDL_SetError("Failed to delete path (error %ld)", err);
        }
    }

    return true;
}

bool SDL_SYS_RenamePath(const char *oldpath, const char *newpath)
{
    if (!IDOS) {
        return SDL_SetError("IDOS nullptr");
    }

    int32 success = IDOS->Rename(oldpath, newpath);

    if (!success && IDOS->IoErr() == ERROR_OBJECT_EXISTS) {
        dprintf("File '%s' exists already, trying to remove it\n", newpath);
        if (!SDL_SYS_RemovePath(newpath)) {
            return false;
        }

        success = IDOS->Rename(oldpath, newpath);
    }

    if (!success) {
        return SDL_SetError("Failed to rename '%s' to '%s' (error %ld)", oldpath, newpath, IDOS->IoErr());
    }

    dprintf("'%s' renamed to '%s'\n", oldpath, newpath);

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

static void OS4_CloneFileSize(BPTR oldFile, BPTR newFile)
{
    const int64 size = IDOS->GetFileSize(oldFile);

    if (size == -1) {
        dprintf("GetFileSize() failed (error %ld)\n", IDOS->IoErr());
        return;
    }

    const int32 success = IDOS->ChangeFileSize(newFile, size, OFFSET_BEGINNING);

    if (success == 0) {
        dprintf("Failed to set file size (error %ld)\n", IDOS->IoErr());
    } else {
        dprintf("File size changed to %lld\n", size);
    }
}

static void OS4_SetComment(const char *name, const char *comment)
{
    const int32 success = IDOS->SetComment(name, comment);

    if (success == 0) {
        dprintf("Failed to set comment for '%s' (error %ld)\n", name, IDOS->IoErr());
    } else {
        dprintf("'%s' comment set to '%s'\n", name, comment);
    }
}

static void OS4_SetOwnerInfo(const char *name, const uint32 uid, const uint32 gid)
{
    // Set values separately due to a documented bug before DOS 54.20

    const int32 success = IDOS->SetOwnerInfoTags(OI_StringNameInput, name,
                                                 OI_OwnerUID, uid,
                                                 TAG_DONE);

    if (success == 0) {
        dprintf("Failed to set uid for '%s' (error %ld)\n", name, IDOS->IoErr());
    } else {
        dprintf("'%s' uid: %lu\n", name, uid);
    }

    const int32 success2 = IDOS->SetOwnerInfoTags(OI_StringNameInput, name,
                                                  OI_OwnerGID, gid,
                                                  TAG_DONE);

    if (success2 == 0) {
        dprintf("Failed to set gid for '%s' (error %ld)\n", name, IDOS->IoErr());
    } else {
        dprintf("'%s' gid: %lu\n", name, gid);
    }
}

static void OS4_SetDate(const char *name, const struct DateStamp *date)
{
    const int32 success = IDOS->SetDate(name, date);

    if (success == 0) {
        dprintf("Failed to set date for '%s' (error %ld)\n", name, IDOS->IoErr());
    } else {
#ifdef DEBUG
        char dateBuffer[LEN_DATSTRING];
        char timeBuffer[LEN_DATSTRING];

        struct DateTime dt;

        dt.dat_Stamp = *date;
        dt.dat_Format = FORMAT_DOS; // dd-mmm-yy
        dt.dat_Flags = 0;
        dt.dat_StrDay = NULL; // Skip
        dt.dat_StrDate = dateBuffer;
        dt.dat_StrTime = timeBuffer;

        if (IDOS->DateToStr(&dt) == 0) {
            dprintf("Failed to convert date to string\n");
        } else {
            dprintf("'%s' date %s, time %s\n", name, dateBuffer, timeBuffer);
        }
#endif
    }
}

static void OS4_SetProtection(const char *name, const uint32 protection)
{
    const int32 success = IDOS->SetProtection(name, protection);

    if (success == 0) {
        dprintf("Failed to set protection for '%s' (error %ld)\n", name, IDOS->IoErr());
    } else {
        dprintf("'%s' protection set to 0x%lX\n", name, protection);
    }
}

static void OS4_CloneMetaData(const char *oldpath, const char *newpath)
{
    struct ExamineData *data = IDOS->ExamineObjectTags(EX_StringNameInput, oldpath, TAG_DONE);

    if (!data) {
        dprintf("Failed to examine object '%s' (error %ld)\n", oldpath, IDOS->IoErr());
        return;
    }

    // If any of these fails, we are sorry but don't care too much.
    OS4_SetComment(newpath, data->Comment);
    OS4_SetOwnerInfo(newpath, data->OwnerUID, data->OwnerGID);
    OS4_SetDate(newpath, &data->Date);
    OS4_SetProtection(newpath, data->Protection);

    IDOS->FreeDosObject(DOS_EXAMINEDATA, data);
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

    OS4_CloneFileSize(oldFile, newFile);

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

    const bool success = result && result2 && result3;

    if (success) {
        OS4_CloneMetaData(oldpath, newpath);
    }

    return success;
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
        return SDL_SetError("Failed to examine object '%s' (error %ld)", path, IDOS->IoErr());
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
    // Amiga time is measured since 01-01-1978

    IDOS->FreeDosObject(DOS_EXAMINEDATA, data);

    return true;
}

#endif // SDL_FSOPS_AMIGAOS4
