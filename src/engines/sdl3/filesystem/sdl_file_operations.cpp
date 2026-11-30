// SPDX-License-Identifier: Zlib
// SPDX-FileCopyrightText: 1997-2025 Sam Lantinga <slouken@libsdl.org>
// SPDX-FileCopyrightText: 2025 Ryan Wendland
// SPDX-FileCopyrightText: 2026 XODK contributors

// SDL's filesystem operations on the console's Win32 subset (after SDL's Windows backend): listing folders (an empty
// path lists the drive letters), removing, renaming, copying, making folders, and path information. A relative path is
// taken in the C runtime's current directory (chdir), as fopen and SDL_IOFromFile take it. Every failure sets SDL's error
// from the Win32 last error.

extern "C" {
#include "SDL_internal.h"
#include <../src/filesystem/SDL_sysfilesystem.h>
}

#include <cstdint>
#include <string>
#include <unistd.h>
#include <windows.h>

#if defined(SDL_FSOPS_XODK)

namespace {

constexpr int DRIVE_LETTERS = 26;

uint64_t SizeOf(const WIN32_FILE_ATTRIBUTE_DATA &attributes)
{
    return (static_cast<uint64_t>(attributes.nFileSizeHigh) << 32) | attributes.nFileSizeLow;
}

SDL_Time TimeOf(const FILETIME &time)
{
    return SDL_TimeFromWindows(time.dwLowDateTime, time.dwHighDateTime);
}

// path in full: as it is when it names a drive or a device (C:..., \Device\...), otherwise in the current directory.
std::string FullPath(const char *path)
{
    if ((path[0] != '\0' && path[1] == ':') || path[0] == '\\' || path[0] == '/')
        return path;
    char currentDirectory[MAX_PATH];
    if (getcwd(currentDirectory, sizeof(currentDirectory)) == nullptr)
        return path;
    std::string full = currentDirectory;
    if (full.back() != '\\')
        full += '\\';
    return full + path;
}

bool IsDotEntry(const char *name)
{
    return name[0] == '.' && (name[1] == '\0' || (name[1] == '.' && name[2] == '\0'));
}

SDL_EnumerationResult EnumerateDrives(SDL_EnumerateDirectoryCallback callback, void *userdata)
{
    DWORD drives = GetLogicalDrives();
    char name[] = {'A', ':', '\\', '\0'};
    SDL_EnumerationResult result = SDL_ENUM_CONTINUE;
    for (int letter = 0; letter < DRIVE_LETTERS && result == SDL_ENUM_CONTINUE; letter++) {
        if ((drives & (1u << letter)) == 0)
            continue;
        name[0] = static_cast<char>('A' + letter);
        result = callback(userdata, "", name);
    }
    return result;
}

}  // namespace

extern "C" bool SDL_SYS_EnumerateDirectory(const char *path, SDL_EnumerateDirectoryCallback callback, void *userdata)
{
    if (*path == '\0')
        return EnumerateDrives(callback, userdata) != SDL_ENUM_FAILURE;

    // The folder without trailing separators, then "\*" to list it; the callback gets the folder with one "\".
    std::string fullPath = FullPath(path);
    char *pattern = nullptr;
    int length = SDL_asprintf(&pattern, "%s\\\\", fullPath.c_str());
    if (length == -1 || pattern == nullptr)
        return false;
    length--;
    while (length >= 0 && (pattern[length] == '\\' || pattern[length] == '/'))
        pattern[length--] = '\0';
    pattern[++length] = '\\';
    pattern[++length] = '*';
    pattern[++length] = '\0';

    WIN32_FIND_DATAA entry;
    HANDLE search = FindFirstFileA(pattern, &entry);
    if (search == INVALID_HANDLE_VALUE) {
        SDL_free(pattern);
        return WIN_SetError("Failed to enumerate directory");
    }
    pattern[--length] = '\0';
    SDL_EnumerationResult result = SDL_ENUM_CONTINUE;
    do {
        if (!IsDotEntry(entry.cFileName))
            result = callback(userdata, pattern, entry.cFileName);
    } while (result == SDL_ENUM_CONTINUE && FindNextFileA(search, &entry) != 0);
    FindClose(search);
    SDL_free(pattern);
    return result != SDL_ENUM_FAILURE;
}

// A path that is not there is already removed.
extern "C" bool SDL_SYS_RemovePath(const char *path)
{
    std::string fullPath = FullPath(path);
    DWORD attributes = GetFileAttributesA(fullPath.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        if (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND)
            return true;
        return WIN_SetError("Couldn't get path's attributes");
    }
    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        if (!RemoveDirectoryA(fullPath.c_str()))
            return WIN_SetError("Couldn't remove directory");
        return true;
    }
    if (!DeleteFileA(fullPath.c_str()))
        return WIN_SetError("Couldn't remove file");
    return true;
}

// Replaces a file at newPath, as SDL's other backends do (MoveFileEx with MOVEFILE_REPLACE_EXISTING on Windows, rename()
// on POSIX); a folder at newPath is not replaced. The Win32 subset's MoveFileA does not replace, so the old file is
// removed first, as the C runtime's rename() does.
extern "C" bool SDL_SYS_RenamePath(const char *oldPath, const char *newPath)
{
    std::string fullOldPath = FullPath(oldPath);
    std::string fullNewPath = FullPath(newPath);
    if (MoveFileA(fullOldPath.c_str(), fullNewPath.c_str()))
        return true;
    if (GetLastError() != ERROR_ALREADY_EXISTS && GetLastError() != ERROR_FILE_EXISTS)
        return WIN_SetError("Couldn't rename path");
    DWORD attributes = GetFileAttributesA(fullNewPath.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
        return SDL_SetError("Couldn't rename path: '%s' is a directory", newPath);
    if (!DeleteFileA(fullNewPath.c_str()))
        return WIN_SetError("Couldn't replace file");
    if (!MoveFileA(fullOldPath.c_str(), fullNewPath.c_str()))
        return WIN_SetError("Couldn't rename path");
    return true;
}

extern "C" bool SDL_SYS_CopyFile(const char *oldPath, const char *newPath)
{
    std::string fullOldPath = FullPath(oldPath);
    std::string fullNewPath = FullPath(newPath);
    if (!CopyFileA(fullOldPath.c_str(), fullNewPath.c_str(), FALSE))
        return WIN_SetError("Couldn't copy file");
    return true;
}

// A folder that is already there counts as made.
extern "C" bool SDL_SYS_CreateDirectory(const char *path)
{
    std::string fullPath = FullPath(path);
    if (CreateDirectoryA(fullPath.c_str(), nullptr))
        return true;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        WIN32_FILE_ATTRIBUTE_DATA attributes;
        if (GetFileAttributesExA(fullPath.c_str(), GetFileExInfoStandard, &attributes) && (attributes.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
            return true;
    }
    return WIN_SetError("Couldn't create directory");
}

extern "C" bool SDL_SYS_GetPathInfo(const char *path, SDL_PathInfo *info)
{
    std::string fullPath = FullPath(path);
    WIN32_FILE_ATTRIBUTE_DATA attributes;
    if (!GetFileAttributesExA(fullPath.c_str(), GetFileExInfoStandard, &attributes))
        return WIN_SetError("Can't stat");
    if ((attributes.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        info->type = SDL_PATHTYPE_DIRECTORY;
        info->size = 0;
    } else if ((attributes.dwFileAttributes & FILE_ATTRIBUTE_DEVICE) != 0) {
        info->type = SDL_PATHTYPE_OTHER;
        info->size = SizeOf(attributes);
    } else {
        info->type = SDL_PATHTYPE_FILE;
        info->size = SizeOf(attributes);
    }
    info->create_time = TimeOf(attributes.ftCreationTime);
    info->modify_time = TimeOf(attributes.ftLastWriteTime);
    info->access_time = TimeOf(attributes.ftLastAccessTime);
    return true;
}

#endif  // SDL_FSOPS_XODK
