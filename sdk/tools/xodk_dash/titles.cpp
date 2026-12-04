// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The titles in the title folders (titles.hpp). A title's name is read from its XBE: the image header gives
// its base address (+0x104), the size of the headers (+0x108) and the certificate's address (+0x118); the certificate
// holds the name as 40 UTF-16 characters at +0x0C (the XBE format as Caustik's and the Xbox-Linux project's public
// descriptions of it give it).

#include "titles.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <strings.h>
#include <sys/stat.h>
#include <xodk.hpp>
#include "dash_settings.hpp"

namespace dash::titles {

namespace {

constexpr uint32_t XBE_MAGIC = 0x48454258;  // "XBEH"
// The certificate is in the XBE's headers, usually in their first page; more is read only when it is past that.
constexpr size_t XBE_FIRST_READ_BYTES = 4 * 1024;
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
    std::vector<uint8_t> header(XBE_FIRST_READ_BYTES);
    header.resize(std::fread(header.data(), 1, header.size(), file));
    uint32_t base = ReadValue<uint32_t>(header, 0x104);
    uint32_t certificate = ReadValue<uint32_t>(header, 0x118);
    size_t nameOffset = certificate - base + CERTIFICATE_NAME_OFFSET;
    size_t nameBytes = xodk::title::TITLE_NAME_CHARACTERS * 2;
    bool valid = ReadValue<uint32_t>(header, 0) == XBE_MAGIC && certificate >= base;
    if (valid && nameOffset + nameBytes > header.size() && header.size() == XBE_FIRST_READ_BYTES) {
        size_t had = header.size();
        header.resize(XBE_HEADER_READ_BYTES);
        header.resize(had + std::fread(header.data() + had, 1, header.size() - had, file));
    }
    std::fclose(file);
    if (!valid)
        return "";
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

bool IsXbe(const std::string &name)
{
    if (name.size() < 4)
        return false;
    std::string ending = name.substr(name.size() - 4);
    for (char &character : ending) {
        if (character >= 'A' && character <= 'Z')
            character = static_cast<char>(character - 'A' + 'a');
    }
    return ending == ".xbe";
}

// The titles in the folders of location: every XBE in each of them.
std::vector<InstalledTitle> FindTitlesIn(const std::string &location, bool deployFolder)
{
    std::vector<InstalledTitle> found;
    std::vector<xodk::console::storage::DirectoryEntry> folders;
    if (xodk::console::storage::ListDirectory(location.c_str(), &folders) != xodk::console::storage::ListResult::SUCCESS)
        return found;
    for (const xodk::console::storage::DirectoryEntry &folder : folders) {
        if (!folder.isDirectory)
            continue;
        std::string folderPath = location + "\\" + folder.name;
        std::vector<xodk::console::storage::DirectoryEntry> files;
        if (xodk::console::storage::ListDirectory(folderPath.c_str(), &files) != xodk::console::storage::ListResult::SUCCESS)
            continue;
        for (const xodk::console::storage::DirectoryEntry &file : files) {
            if (file.isDirectory || !IsXbe(file.name))
                continue;
            std::optional<InstalledTitle> title = DescribeTitle(folderPath + "\\" + file.name, deployFolder);
            if (title) {
                title->location = location;
                title->inDeployFolder = deployFolder;
                found.push_back(*title);
            }
        }
    }
    return found;
}

std::mutex publishedLock;
std::vector<InstalledTitle> published;

}  // namespace

std::optional<InstalledTitle> DescribeTitle(const std::string &path, bool measure)
{
    struct stat status{};
    if (stat(path.c_str(), &status) != 0 || S_ISDIR(status.st_mode))
        return std::nullopt;
    size_t lastSeparator = path.find_last_of('\\');
    std::string folderPath = lastSeparator == std::string::npos ? path : path.substr(0, lastSeparator);
    std::string file = lastSeparator == std::string::npos ? path : path.substr(lastSeparator + 1);
    size_t folderStart = folderPath.find_last_of('\\');
    std::string location = folderStart == std::string::npos ? folderPath : folderPath.substr(0, folderStart);
    std::string folder = folderStart == std::string::npos ? folderPath : folderPath.substr(folderStart + 1);
    std::string certificateName = ReadTitleName(path);
    std::string name = certificateName.empty() ? folder : certificateName;
    return InstalledTitle{name, certificateName, folder, file, path, location, false, measure ? MeasureFolder(folderPath) : 0, status.st_mtime};
}

std::vector<InstalledTitle> FindTitles()
{
    const settings::DashSettings dashSettings = settings::Get();
    std::vector<InstalledTitle> all;
    for (const std::string &location : dashSettings.titleFolders) {
        bool deployFolder = dashSettings.IsDeployFolder(location);
        std::vector<InstalledTitle> found = FindTitlesIn(location, deployFolder);
        // A folder's XBEs stay together. In the deploy folder the folders come newest deploy first (a folder's newest
        // XBE), elsewhere by name.
        std::map<std::string, time_t> newest;
        for (const InstalledTitle &title : found)
            newest[title.folder] = std::max(newest[title.folder], title.deployed);
        std::sort(found.begin(), found.end(), [deployFolder, &newest](const InstalledTitle &left, const InstalledTitle &right) {
            if (left.folder != right.folder) {
                if (deployFolder && newest[left.folder] != newest[right.folder])
                    return newest[left.folder] > newest[right.folder];
                return strcasecmp(left.folder.c_str(), right.folder.c_str()) < 0;
            }
            return strcasecmp(left.file.c_str(), right.file.c_str()) < 0;
        });
        all.insert(all.end(), found.begin(), found.end());
    }
    return all;
}

void Publish(const std::vector<InstalledTitle> &titles)
{
    std::lock_guard lock(publishedLock);
    published = titles;
}

std::vector<InstalledTitle> GetPublished()
{
    std::lock_guard lock(publishedLock);
    return published;
}

}  // namespace dash::titles
