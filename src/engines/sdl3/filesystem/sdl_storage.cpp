// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// SDL's user storage on the console (SDL_OpenUserStorage): the save SDL_GetPrefPath names (sdl_filesystem.cpp), opened as
// SDL's file storage of that folder, with the space remaining that SDL's generic storage does not report: the free space
// of the drive the save is on (xodk::console::storage::GetDriveSpace, E: for saves). It is SDL's private user storage
// (SDL_STORAGE_PRIVATE in SDL_build_config.h), which SDL tries before its generic one, so SDL's sources stay unchanged.

extern "C" {
#include "SDL_internal.h"
#include <../src/storage/SDL_sysstorage.h>
}

#include <xodk/console/storage.hpp>
#include <new>
#include <optional>
#include <string>

namespace xodk::console::sdl {

namespace {

// An opened user storage: SDL's file storage of the save's folder, and the folder.
struct UserStorage {
    SDL_Storage *files;
    std::string folder;
};

UserStorage *StorageOf(void *userdata)
{
    return static_cast<UserStorage *>(userdata);
}

bool SDLCALL Close(void *userdata)
{
    UserStorage *storage = StorageOf(userdata);
    bool closed = SDL_CloseStorage(storage->files);
    delete storage;
    return closed;
}

bool SDLCALL Ready(void *userdata)
{
    return SDL_StorageReady(StorageOf(userdata)->files);
}

bool SDLCALL Enumerate(void *userdata, const char *path, SDL_EnumerateDirectoryCallback callback, void *callbackUserdata)
{
    return SDL_EnumerateStorageDirectory(StorageOf(userdata)->files, path, callback, callbackUserdata);
}

bool SDLCALL Info(void *userdata, const char *path, SDL_PathInfo *info)
{
    return SDL_GetStoragePathInfo(StorageOf(userdata)->files, path, info);
}

bool SDLCALL ReadStoredFile(void *userdata, const char *path, void *destination, Uint64 length)
{
    return SDL_ReadStorageFile(StorageOf(userdata)->files, path, destination, length);
}

bool SDLCALL WriteStoredFile(void *userdata, const char *path, const void *source, Uint64 length)
{
    return SDL_WriteStorageFile(StorageOf(userdata)->files, path, source, length);
}

bool SDLCALL MakeDirectory(void *userdata, const char *path)
{
    return SDL_CreateStorageDirectory(StorageOf(userdata)->files, path);
}

bool SDLCALL Remove(void *userdata, const char *path)
{
    return SDL_RemoveStoragePath(StorageOf(userdata)->files, path);
}

bool SDLCALL Rename(void *userdata, const char *oldPath, const char *newPath)
{
    return SDL_RenameStoragePath(StorageOf(userdata)->files, oldPath, newPath);
}

bool SDLCALL Copy(void *userdata, const char *oldPath, const char *newPath)
{
    return SDL_CopyStorageFile(StorageOf(userdata)->files, oldPath, newPath);
}

// The free bytes of the save's drive; 0 when they cannot be read.
Uint64 SDLCALL SpaceRemaining(void *userdata)
{
    std::optional<storage::DriveSpace> space = storage::GetDriveSpace(StorageOf(userdata)->folder.c_str());
    if (!space) {
        SDL_SetError("The drive's free space could not be read");
        return 0;
    }
    return space->freeBytes;
}

constexpr SDL_StorageInterface USER_STORAGE = {
    sizeof(SDL_StorageInterface), Close, Ready, Enumerate, Info, ReadStoredFile, WriteStoredFile, MakeDirectory, Remove, Rename, Copy, SpaceRemaining,
};

SDL_Storage *Create(const char *organisation, const char *application, SDL_PropertiesID)
{
    char *folder = SDL_GetPrefPath(organisation, application);
    if (folder == nullptr)
        return nullptr;
    SDL_Storage *files = SDL_OpenFileStorage(folder);
    if (files == nullptr) {
        SDL_free(folder);
        return nullptr;
    }
    auto *storage = new (std::nothrow) UserStorage{files, folder};
    SDL_free(folder);
    if (storage == nullptr) {
        SDL_CloseStorage(files);
        SDL_OutOfMemory();
        return nullptr;
    }
    SDL_Storage *opened = SDL_OpenStorage(&USER_STORAGE, storage);
    if (opened == nullptr) {
        SDL_CloseStorage(files);
        delete storage;
    }
    return opened;
}

}  // namespace

}  // namespace xodk::console::sdl

extern "C" UserStorageBootStrap PRIVATE_userbootstrap = {
    "xodk",
    "the save SDL_GetPrefPath names, with its drive's free space",
    xodk::console::sdl::Create,
};
