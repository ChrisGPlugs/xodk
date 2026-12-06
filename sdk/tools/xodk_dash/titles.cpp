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

// Puts titles (one folder's) in the order the TITLES tab shows them: a folder's XBEs together, by file name. In the
// deploy folder the folders come newest deploy first (a folder's newest XBE), elsewhere by name.
void SortTitles(std::vector<InstalledTitle> &titles, bool deployFolder)
{
    std::map<std::string, time_t> newest;
    for (const InstalledTitle &title : titles)
        newest[title.folder] = std::max(newest[title.folder], title.deployed);
    std::sort(titles.begin(), titles.end(), [deployFolder, &newest](const InstalledTitle &left, const InstalledTitle &right) {
        if (left.folder != right.folder) {
            if (deployFolder && newest[left.folder] != newest[right.folder])
                return newest[left.folder] > newest[right.folder];
            return strcasecmp(left.folder.c_str(), right.folder.c_str()) < 0;
        }
        return strcasecmp(left.file.c_str(), right.file.c_str()) < 0;
    });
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
    return InstalledTitle{name, certificateName, folder, file, path, location, location, false, measure ? MeasureFolder(folderPath) : 0, status.st_mtime};
}

void ListFolder(const std::string &folder, const std::string &location, bool deployFolder, TitleList *list)
{
    list->listedFolders.push_back(ListedFolder{folder, location});
    std::vector<xodk::console::storage::DirectoryEntry> folders;
    if (xodk::console::storage::ListDirectory(folder.c_str(), &folders) != xodk::console::storage::ListResult::SUCCESS)
        return;
    std::vector<InstalledTitle> found;
    std::vector<Subfolder> subfolders;
    for (const xodk::console::storage::DirectoryEntry &entry : folders) {
        if (!entry.isDirectory)
            continue;
        // A drive's top folder is "E:\", which keeps its backslash; any other folder has none at its end.
        std::string folderPath = folder.back() == '\\' ? folder + entry.name : folder + "\\" + entry.name;
        std::vector<xodk::console::storage::DirectoryEntry> files;
        if (xodk::console::storage::ListDirectory(folderPath.c_str(), &files) != xodk::console::storage::ListResult::SUCCESS)
            continue;
        bool hasTitle = false;
        for (const xodk::console::storage::DirectoryEntry &file : files) {
            if (file.isDirectory || !IsXbe(file.name))
                continue;
            std::optional<InstalledTitle> title = DescribeTitle(folderPath + "\\" + file.name, deployFolder);
            if (title) {
                title->location = location;
                title->parent = folder;
                title->inDeployFolder = deployFolder;
                found.push_back(*title);
                hasTitle = true;
            }
        }
        if (!hasTitle)
            subfolders.push_back(Subfolder{entry.name, folderPath, folder, location, deployFolder});
    }
    SortTitles(found, deployFolder);
    std::sort(subfolders.begin(), subfolders.end(), [](const Subfolder &left, const Subfolder &right) {
        return strcasecmp(left.name.c_str(), right.name.c_str()) < 0;
    });
    list->titles.insert(list->titles.end(), found.begin(), found.end());
    list->subfolders.insert(list->subfolders.end(), subfolders.begin(), subfolders.end());
}

TitleList FindTitles(const std::function<bool(const std::string &location, const std::string &path)> &isOpen)
{
    const settings::DashSettings dashSettings = settings::Get();
    TitleList list;
    for (const std::string &location : dashSettings.titleFolders) {
        bool deployFolder = dashSettings.IsDeployFolder(location);
        size_t firstSubfolder = list.subfolders.size();
        ListFolder(location, location, deployFolder, &list);
        // The open subfolders, and the open ones in them: the list grows while it is walked, so by index.
        for (size_t index = firstSubfolder; index < list.subfolders.size(); index++) {
            const Subfolder subfolder = list.subfolders[index];
            if (isOpen(location, subfolder.path))
                ListFolder(subfolder.path, location, deployFolder, &list);
        }
    }
    return list;
}

bool IsListed(const TitleList &list, const std::string &location, const std::string &folder)
{
    for (const ListedFolder &listed : list.listedFolders) {
        if (strcasecmp(listed.path.c_str(), folder.c_str()) == 0 && strcasecmp(listed.location.c_str(), location.c_str()) == 0)
            return true;
    }
    return false;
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
