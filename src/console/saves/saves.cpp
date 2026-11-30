// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Saves in E:\UDATA as the dashboard keeps them (<xodk/console/saves.hpp>): the title's folder named by its title ID with
// TitleMeta.xbx, a folder per save with SaveMeta.xbx. The .xbx layout ("TitleName=" / "Name=" lines, UTF-16) follows the
// public description of the dashboard's save system (xboxdevwiki.net, "Xbox Savegame System").

#include <cstdio>
#include <cstring>
#include <optional>
#include <xodk/console/saves.hpp>
#include <xodk/console/storage.hpp>
#include <xodk/title/title.hpp>
#include <windows.h>

namespace xodk::console::saves {

namespace {

constexpr char USER_DRIVE = 'E';
constexpr const char *USER_DRIVE_DEVICE = "\\Device\\Harddisk0\\Partition1\\";
constexpr const char *TITLE_META_FILE = "TitleMeta.xbx";
constexpr const char *SAVE_META_FILE = "SaveMeta.xbx";
constexpr std::u16string_view TITLE_NAME_KEY = u"TitleName";
constexpr std::u16string_view SAVE_NAME_KEY = u"Name";
// How many folders OpenSave tries for one save whose shortened name another save's folder already has ("name~2", ...).
constexpr int MAX_FOLDER_SUFFIX = 99;

// --- UTF-8 and UTF-16

constexpr char16_t BYTE_ORDER_MARK = 0xFEFF;
constexpr char32_t REPLACEMENT_CHARACTER = 0xFFFD;

// How many bytes the UTF-8 sequence starting with lead has (0: lead cannot start one), and the code point bits lead holds.
int SequenceLength(unsigned char lead, char32_t *bits)
{
    if (lead < 0x80) {
        *bits = lead;
        return 1;
    }
    if ((lead >> 5) == 0x6) {
        *bits = lead & 0x1F;
        return 2;
    }
    if ((lead >> 4) == 0xE) {
        *bits = lead & 0x0F;
        return 3;
    }
    if ((lead >> 3) == 0x1E) {
        *bits = lead & 0x07;
        return 4;
    }
    return 0;
}

// The UTF-8 text in UTF-16; malformed sequences become U+FFFD.
std::u16string ToUTF16(std::string_view text)
{
    std::u16string converted;
    size_t index = 0;
    while (index < text.size()) {
        char32_t codePoint = 0;
        int length = SequenceLength(static_cast<unsigned char>(text[index]), &codePoint);
        bool valid = length != 0 && index + length <= text.size();
        for (int part = 1; valid && part < length; part++) {
            auto continuation = static_cast<unsigned char>(text[index + part]);
            valid = (continuation & 0xC0) == 0x80;
            codePoint = (codePoint << 6) | (continuation & 0x3F);
        }
        if (!valid || codePoint > 0x10FFFF || (codePoint >= 0xD800 && codePoint <= 0xDFFF)) {
            codePoint = REPLACEMENT_CHARACTER;
            length = 1;
        }
        if (codePoint >= 0x10000) {
            converted.push_back(static_cast<char16_t>(0xD800 + ((codePoint - 0x10000) >> 10)));
            converted.push_back(static_cast<char16_t>(0xDC00 + ((codePoint - 0x10000) & 0x3FF)));
        } else {
            converted.push_back(static_cast<char16_t>(codePoint));
        }
        index += length;
    }
    return converted;
}

void AppendUTF8(std::string &text, char32_t codePoint)
{
    if (codePoint < 0x80) {
        text.push_back(static_cast<char>(codePoint));
    } else if (codePoint < 0x800) {
        text.push_back(static_cast<char>(0xC0 | (codePoint >> 6)));
        text.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    } else if (codePoint < 0x10000) {
        text.push_back(static_cast<char>(0xE0 | (codePoint >> 12)));
        text.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
        text.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    } else {
        text.push_back(static_cast<char>(0xF0 | (codePoint >> 18)));
        text.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F)));
        text.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
        text.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    }
}

// The UTF-16 text in UTF-8; unpaired surrogates become U+FFFD.
std::string ToUTF8(std::u16string_view text)
{
    std::string converted;
    for (size_t index = 0; index < text.size(); index++) {
        char32_t codePoint = text[index];
        if (codePoint >= 0xD800 && codePoint <= 0xDBFF && index + 1 < text.size() && text[index + 1] >= 0xDC00 && text[index + 1] <= 0xDFFF) {
            codePoint = 0x10000 + ((codePoint - 0xD800) << 10) + (text[index + 1] - 0xDC00);
            index++;
        } else if (codePoint >= 0xD800 && codePoint <= 0xDFFF) {
            codePoint = REPLACEMENT_CHARACTER;
        }
        AppendUTF8(converted, codePoint);
    }
    return converted;
}

// --- The .xbx files

// The file's whole contents, or nothing when it cannot be read.
std::optional<std::u16string> ReadUTF16File(const std::string &path)
{
    std::FILE *file = std::fopen(path.c_str(), "rb");
    if (file == nullptr)
        return std::nullopt;
    std::u16string contents;
    char16_t buffer[256];
    size_t count = 0;
    while ((count = std::fread(buffer, sizeof(char16_t), std::size(buffer), file)) > 0)
        contents.append(buffer, count);
    bool failed = std::ferror(file) != 0;
    std::fclose(file);
    if (failed)
        return std::nullopt;
    return contents;
}

// The value of the first "key=value" line, in any section ("[default]", "[EN]", ...), or nothing when there is none.
std::optional<std::u16string> FindMetaValue(std::u16string_view contents, std::u16string_view key)
{
    if (!contents.empty() && contents.front() == BYTE_ORDER_MARK)
        contents.remove_prefix(1);
    while (!contents.empty()) {
        size_t lineEnd = contents.find_first_of(u"\r\n");
        std::u16string_view line = contents.substr(0, lineEnd);
        if (line.size() > key.size() && line.starts_with(key) && line[key.size()] == u'=')
            return std::u16string(line.substr(key.size() + 1));
        if (lineEnd == std::u16string_view::npos)
            break;
        contents.remove_prefix(lineEnd + 1);
    }
    return std::nullopt;
}

// The contents of a .xbx file holding the one line "key=value".
std::u16string MetaFileContents(std::u16string_view key, std::u16string_view value)
{
    std::u16string contents(1, BYTE_ORDER_MARK);
    contents.append(key);
    contents.push_back(u'=');
    contents.append(value);
    contents.append(u"\r\n");
    return contents;
}

bool WriteUTF16File(const std::string &path, const std::u16string &contents)
{
    std::FILE *file = std::fopen(path.c_str(), "wb");
    if (file == nullptr)
        return false;
    bool written = std::fwrite(contents.data(), sizeof(char16_t), contents.size(), file) == contents.size();
    return std::fclose(file) == 0 && written;
}

// --- Folders

bool IsFolder(const std::string &path)
{
    DWORD attributes = GetFileAttributesA(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

// Makes the folder at path (without its closing backslash) unless it is there.
bool MakeFolder(const std::string &path)
{
    return CreateDirectoryA(path.c_str(), nullptr) != 0 || IsFolder(path);
}

// Whether FATX allows character in a file name: letters, digits, the space and !#$%&'()-.@[]^_`{}~.
bool IsFATXNameCharacter(char character)
{
    if ((character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') || (character >= '0' && character <= '9'))
        return true;
    return std::strchr(" !#$%&'()-.@[]^_`{}~", character) != nullptr && character != '\0';
}

// The save's folder name: its name with the characters FATX does not allow as '_', shortened to fit with suffix.
std::string FolderNameOf(std::string_view name, std::string_view suffix)
{
    std::string folder;
    for (char character : name)
        folder.push_back(IsFATXNameCharacter(character) ? character : '_');
    if (folder.size() + suffix.size() > SAVE_FOLDER_CHARACTERS)
        folder.resize(SAVE_FOLDER_CHARACTERS - suffix.size());
    if (folder == "." || folder == "..")
        folder.assign(folder.size(), '_');
    folder.append(suffix);
    return folder;
}

}  // namespace

// --- Saves

const char *DescribeSaveResult(SaveResult result)
{
    switch (result) {
    case SaveResult::SUCCESS:
        return "success";
    case SaveResult::NO_USER_DRIVE:
        return "E: could not be mapped";
    case SaveResult::INVALID_NAME:
        return "the save has no name";
    case SaveResult::WRITE_FAILED:
        return "the save could not be written";
    case SaveResult::READ_FAILED:
        return "the saves could not be read";
    case SaveResult::NOT_FOUND:
        return "there is no save of that name";
    }
    return "unknown result";
}

SaveResult PrepareTitleFolder(std::string *path)
{
    path->clear();
    if (!storage::IsDriveMounted(USER_DRIVE) && !storage::MountDrive(USER_DRIVE, USER_DRIVE_DEVICE))
        return SaveResult::NO_USER_DRIVE;
    std::string userData(USER_DATA_FOLDER);
    char titleId[9];
    std::snprintf(titleId, sizeof(titleId), "%08lx", static_cast<unsigned long>(title::GetTitleId()));
    std::string folder = userData + titleId;
    if (!MakeFolder(userData.substr(0, userData.size() - 1)) || !MakeFolder(folder))
        return SaveResult::WRITE_FAILED;
    folder.push_back('\\');
    std::string metaPath = folder + TITLE_META_FILE;
    std::u16string contents = MetaFileContents(TITLE_NAME_KEY, title::GetTitleName());
    if (ReadUTF16File(metaPath) != contents && !WriteUTF16File(metaPath, contents))
        return SaveResult::WRITE_FAILED;
    *path = folder;
    return SaveResult::SUCCESS;
}

SaveResult OpenSave(std::string_view name, std::string *path)
{
    path->clear();
    if (name.empty())
        return SaveResult::INVALID_NAME;
    std::string titleFolder;
    SaveResult prepared = PrepareTitleFolder(&titleFolder);
    if (prepared != SaveResult::SUCCESS)
        return prepared;
    std::u16string wideName = ToUTF16(name);
    for (int attempt = 1; attempt <= MAX_FOLDER_SUFFIX; attempt++) {
        std::string suffix = attempt == 1 ? std::string() : "~" + std::to_string(attempt);
        std::string folder = titleFolder + FolderNameOf(name, suffix);
        std::string metaPath = folder + "\\" + SAVE_META_FILE;
        if (IsFolder(folder)) {
            std::optional<std::u16string> contents = ReadUTF16File(metaPath);
            std::optional<std::u16string> existingName = contents ? FindMetaValue(*contents, SAVE_NAME_KEY) : std::nullopt;
            // Another save's folder: try the next suffix. A folder without SaveMeta.xbx is taken over.
            if (existingName && *existingName != wideName)
                continue;
            if (existingName) {
                *path = folder + "\\";
                return SaveResult::SUCCESS;
            }
        } else if (!MakeFolder(folder)) {
            return SaveResult::WRITE_FAILED;
        }
        if (!WriteUTF16File(metaPath, MetaFileContents(SAVE_NAME_KEY, wideName)))
            return SaveResult::WRITE_FAILED;
        *path = folder + "\\";
        return SaveResult::SUCCESS;
    }
    return SaveResult::WRITE_FAILED;
}

SaveResult ListSaves(std::vector<Save> *saves)
{
    saves->clear();
    std::string titleFolder;
    SaveResult prepared = PrepareTitleFolder(&titleFolder);
    if (prepared != SaveResult::SUCCESS)
        return prepared;
    std::vector<storage::DirectoryEntry> entries;
    if (storage::ListDirectory(titleFolder.c_str(), &entries) != storage::ListResult::SUCCESS)
        return SaveResult::READ_FAILED;
    for (const storage::DirectoryEntry &entry : entries) {
        if (!entry.isDirectory)
            continue;
        std::string folder = titleFolder + entry.name + "\\";
        std::optional<std::u16string> contents = ReadUTF16File(folder + SAVE_META_FILE);
        std::optional<std::u16string> name = contents ? FindMetaValue(*contents, SAVE_NAME_KEY) : std::nullopt;
        if (name)
            saves->push_back(Save{ToUTF8(*name), folder});
    }
    return SaveResult::SUCCESS;
}

SaveResult DeleteSave(std::string_view name)
{
    if (name.empty())
        return SaveResult::INVALID_NAME;
    std::vector<Save> found;
    SaveResult listed = ListSaves(&found);
    if (listed != SaveResult::SUCCESS)
        return listed;
    for (const Save &save : found) {
        if (save.name != name)
            continue;
        return storage::DeleteTree(save.path.c_str()) ? SaveResult::SUCCESS : SaveResult::WRITE_FAILED;
    }
    return SaveResult::NOT_FOUND;
}

}  // namespace xodk::console::saves
