// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The development builds (titles.hpp). A title's name is read from its XBE: the image header gives
// its base address (+0x104), the size of the headers (+0x108) and the certificate's address (+0x118); the certificate
// holds the name as 40 UTF-16 characters at +0x0C (the XBE format as Caustik's and the Xbox-Linux project's public
// descriptions of it give it).

#include "titles.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <xodk.hpp>
#include "dash_settings.hpp"

namespace dash::titles {

namespace {

constexpr uint32_t XBE_MAGIC = 0x48454258;  // "XBEH"
constexpr size_t XBE_HEADER_READ_BYTES = 64 * 1024;
constexpr size_t CERTIFICATE_NAME_OFFSET = 0x0C;

template <typename Value>
Value ReadValue(const std::vector<uint8_t> &bytes, size_t offset)
{
    Value value{};
    if (offset + sizeof(Value) <= bytes.size())
        std::memcpy(&value, bytes.data() + offset, sizeof(Value));
    return value;
}

// The title name in the XBE at path as UTF-8; empty when the file is not an XBE or names no title.
std::string ReadTitleName(const std::string &path)
{
    std::FILE *file = std::fopen(path.c_str(), "rb");
    if (file == nullptr)
        return "";
    std::vector<uint8_t> header(XBE_HEADER_READ_BYTES);
    header.resize(std::fread(header.data(), 1, header.size(), file));
    std::fclose(file);
    if (ReadValue<uint32_t>(header, 0) != XBE_MAGIC)
        return "";
    uint32_t base = ReadValue<uint32_t>(header, 0x104);
    uint32_t certificate = ReadValue<uint32_t>(header, 0x118);
    if (certificate < base)
        return "";
    size_t nameOffset = certificate - base + CERTIFICATE_NAME_OFFSET;
    size_t nameBytes = xodk::title::TITLE_NAME_CHARACTERS * 2;
    if (nameOffset + nameBytes > header.size())
        return "";
    size_t characters = 0;
    while (characters < xodk::title::TITLE_NAME_CHARACTERS && ReadValue<uint16_t>(header, nameOffset + 2 * characters) != 0)
        characters++;
    char *converted = SDL_iconv_string("UTF-8", "UTF-16LE", reinterpret_cast<const char *>(header.data() + nameOffset), characters * 2);
    std::string name = converted != nullptr ? converted : "";
    SDL_free(converted);
    return name;
}

// Everything in folder and its subfolders, in bytes.
uint64_t MeasureFolder(const std::string &folder)
{
    uint64_t bytes = 0;
    std::vector<xodk::console::storage::DirectoryEntry> entries;
    if (xodk::console::storage::ListDirectory(folder.c_str(), &entries) != xodk::console::storage::ListResult::SUCCESS)
        return 0;
    for (const xodk::console::storage::DirectoryEntry &entry : entries)
        bytes += entry.isDirectory ? MeasureFolder(folder + "\\" + entry.name) : entry.size;
    return bytes;
}

// The titles in the folders of location.
std::vector<InstalledTitle> FindTitlesIn(const std::string &location)
{
    std::vector<InstalledTitle> found;
    std::vector<xodk::console::storage::DirectoryEntry> entries;
    if (xodk::console::storage::ListDirectory(location.c_str(), &entries) != xodk::console::storage::ListResult::SUCCESS)
        return found;
    for (const xodk::console::storage::DirectoryEntry &entry : entries) {
        if (!entry.isDirectory)
            continue;
        std::optional<InstalledTitle> title = DescribeTitle(location + "\\" + entry.name + "\\default.xbe");
        if (title)
            found.push_back(*title);
    }
    return found;
}

}  // namespace

std::optional<InstalledTitle> DescribeTitle(const std::string &path)
{
    struct stat status{};
    if (stat(path.c_str(), &status) != 0 || S_ISDIR(status.st_mode))
        return std::nullopt;
    size_t lastSeparator = path.find_last_of('\\');
    std::string folderPath = lastSeparator == std::string::npos ? path : path.substr(0, lastSeparator);
    size_t folderStart = folderPath.find_last_of('\\');
    std::string location = folderStart == std::string::npos ? folderPath : folderPath.substr(0, folderStart);
    std::string folder = folderStart == std::string::npos ? folderPath : folderPath.substr(folderStart + 1);
    std::string name = ReadTitleName(path);
    if (name.empty())
        name = folder;
    return InstalledTitle{name, folder, path, location, MeasureFolder(folderPath), status.st_mtime};
}

std::vector<InstalledTitle> FindDevBuilds()
{
    std::vector<InstalledTitle> found = FindTitlesIn(settings::Get().devFolder);
    std::sort(found.begin(), found.end(), [](const InstalledTitle &left, const InstalledTitle &right) {
        return left.deployed > right.deployed;
    });
    return found;
}

}  // namespace dash::titles
