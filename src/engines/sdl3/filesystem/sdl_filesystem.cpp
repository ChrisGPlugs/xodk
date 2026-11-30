// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2025 Ryan Wendland
// SPDX-FileCopyrightText: 2026 XODK contributors

// SDL's filesystem paths on the console: the base path is D:\, the title's own folder (mapped at start, or here when a
// title unmapped it), which SDL's generic title storage (SDL_OpenTitleStorage) opens too. The preference path is a save
// the dashboard lists and can delete (<xodk/console/saves.hpp>): E:\UDATA\<title ID>\<application>\ with SaveMeta.xbx,
// in the title's folder with TitleMeta.xbx; SDL's generic user storage (SDL_OpenUserStorage) opens the same folder.

extern "C" {
#include "SDL_internal.h"
#include <../src/filesystem/SDL_sysfilesystem.h>
}

#include <cstring>
#include <xodk/console/saves.hpp>
#include <xodk/console/storage.hpp>
#include <xodk/title/title.hpp>
#include <string>
#include <windows.h>

#if defined(SDL_FILESYSTEM_XODK) && !defined(SDL_FILESYSTEM_DISABLED)

namespace xodk::console::sdl {

namespace {

// The drive the base path is on.
constexpr char BASE_DRIVE = 'D';

}  // namespace

}  // namespace xodk::console::sdl

using namespace xodk;
using namespace xodk::console;

// SDL wants the path to end in a separator.
extern "C" char *SDL_SYS_GetBasePath(void)
{
    if (!storage::IsDriveMounted(sdl::BASE_DRIVE)) {
        char folder[MAX_PATH];
        if (!title::GetImagePath(folder, sizeof(folder))) {
            SDL_SetError("Failed to get base path");
            return nullptr;
        }
        char *lastSeparator = strrchr(folder, '\\');
        if (lastSeparator == nullptr) {
            SDL_SetError("Failed to get base path");
            return nullptr;
        }
        lastSeparator[1] = '\0';
        if (!storage::MountDrive(sdl::BASE_DRIVE, folder))
            SDL_SetError("D: could not be mapped");
    }
    const char basePath[] = {sdl::BASE_DRIVE, ':', '\\', '\0'};
    return SDL_strdup(basePath);
}

extern "C" char *SDL_SYS_GetExeName(void)
{
    char path[MAX_PATH];
    if (!title::GetImagePath(path, sizeof(path)))
        return nullptr;
    char *lastSeparator = SDL_strrchr(path, '\\');
    if (lastSeparator == nullptr)
        return nullptr;
    return SDL_strdup(lastSeparator + 1);
}

// The organisation is not part of the path: the title has one folder, and the application names the save in it.
extern "C" char *SDL_SYS_GetPrefPath(const char *, const char *application)
{
    std::string path;
    saves::SaveResult opened = saves::OpenSave(application, &path);
    if (opened != saves::SaveResult::SUCCESS) {
        SDL_SetError("Couldn't open the save: %s", saves::DescribeSaveResult(opened));
        return nullptr;
    }
    return SDL_strdup(path.c_str());
}

// Every user folder is the title's folder in E:\UDATA.
extern "C" char *SDL_SYS_GetUserFolder(SDL_Folder)
{
    std::string path;
    saves::SaveResult prepared = saves::PrepareTitleFolder(&path);
    if (prepared != saves::SaveResult::SUCCESS) {
        SDL_SetError("Couldn't open the title's folder: %s", saves::DescribeSaveResult(prepared));
        return nullptr;
    }
    return SDL_strdup(path.c_str());
}

extern "C" char *SDL_SYS_GetCurrentDirectory(void)
{
    return SDL_SYS_GetBasePath();
}

#endif  // SDL_FILESYSTEM_XODK
