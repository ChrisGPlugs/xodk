// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Saves the way the dashboard keeps them, so its memory screen lists them under the title's name and can delete them:
//
//     E:\UDATA\<title ID>\                the title's folder: eight lower-case hexadecimal digits (title::GetTitleId)
//         TitleMeta.xbx                   "TitleName=<the title's name>" (title::GetTitleName)
//         <save folder>\                  one per save, named from the save's name
//             SaveMeta.xbx                "Name=<the save's name>", what the dashboard shows for the save
//             ...                         the title's own files
//
// The .xbx files are UTF-16 text with a byte order mark, one "key=value" line each. SDL's SDL_GetPrefPath and
// SDL_OpenUserStorage give the save named by their application argument. The C API is <xodk/console/saves.h>.
//
//     std::string folder;
//     if (saves::OpenSave("Profile", &folder) == saves::SaveResult::SUCCESS)
//         std::ofstream(folder + "profile.bin", std::ios::binary).write(data, size);

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace xodk::console::saves {

// The folder every title's saves are in.
inline constexpr const char *USER_DATA_FOLDER = "E:\\UDATA\\";

// The longest name a save folder can have on FATX; longer save names are shortened for the folder (not in SaveMeta.xbx).
inline constexpr size_t SAVE_FOLDER_CHARACTERS = 42;

enum class SaveResult : uint8_t {
    SUCCESS,
    NO_USER_DRIVE,  // E: is not mapped and could not be mapped to the hard disk's data partition
    INVALID_NAME,   // the save's name is empty
    WRITE_FAILED,   // a folder or a .xbx file could not be written (the disk is full or failing)
    READ_FAILED,    // the title's folder could not be listed
    NOT_FOUND,      // the title has no save of that name
};

[[nodiscard]] const char *DescribeSaveResult(SaveResult result);

// Makes the running title's folder (E:\UDATA\<title ID>\) and its TitleMeta.xbx, rewriting that when the title's name
// changed, and puts the folder's path, with its closing backslash, in path. Maps E: first if a title unmapped it.
[[nodiscard]] SaveResult PrepareTitleFolder(std::string *path);

// Opens the save called name (UTF-8): its folder in the title's folder, made with its SaveMeta.xbx when it is new. path
// gets the folder's path with its closing backslash, where the title reads and writes the save's files.
[[nodiscard]] SaveResult OpenSave(std::string_view name, std::string *path);

// One of the title's saves.
struct Save {
    std::string name;  // from its SaveMeta.xbx, in UTF-8
    std::string path;  // its folder, with the closing backslash
};

// The running title's saves, in the order the file system keeps them; folders without a readable SaveMeta.xbx are left
// out. saves is replaced; on failure it is left empty.
[[nodiscard]] SaveResult ListSaves(std::vector<Save> *saves);

// Deletes the save called name (UTF-8): its folder and everything in it, as the dashboard's memory screen does.
// NOT_FOUND when the title has no such save, WRITE_FAILED when something in it could not be removed (what was removed
// stays removed).
[[nodiscard]] SaveResult DeleteSave(std::string_view name);

}  // namespace xodk::console::saves
