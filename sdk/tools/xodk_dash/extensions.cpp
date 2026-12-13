// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// OXOS's extensions (extensions.hpp): the kernel's list through its exports, or the files on C:.

#include "extensions.hpp"

#include <cstddef>
#include <cstring>
#include <sys/stat.h>
#include <xodk.hpp>

namespace dash::extensions {

namespace {

constexpr uint32_t EXTENSION_COUNT_ORDINAL = 440;
constexpr uint32_t EXTENSION_INFO_ORDINAL = 441;
constexpr const char *SETTINGS_PATH = "C:\\OXOS\\oxos_extensions.ini";
constexpr const char *FOLDER = "C:\\OXOS\\extensions";
constexpr size_t MAX_EXTENSIONS = 32;

// OXOS_EXTENSION_INFO as oxos_extension_info fills it (OXOS's kernel extensions design), its fields in their order with
// their natural alignment, none needing padding. statusText came with OXOS's extension interface 1.2 (the extension's own
// status line, set with export 442); an older kernel fills only the 144 bytes before it and leaves it as it was.
struct ExtensionInfo {
    uint32_t size;  // set by the caller: the kernel fills this many bytes
    char name[32];
    char file[64];
    char version[24];
    uint32_t state;
    uint32_t reason;
    int32_t status;
    uint32_t base;
    uint32_t imageSize;
    char statusText[64];
};
static_assert(sizeof(ExtensionInfo) == 208);
static_assert(offsetof(ExtensionInfo, statusText) == 144);
static_assert(offsetof(ExtensionInfo, state) == 124);
static_assert(offsetof(ExtensionInfo, imageSize) == 140);

using CountRoutine = unsigned long(__attribute__((cdecl)) *)();
using InfoRoutine = uint8_t(__attribute__((cdecl)) *)(unsigned long index, ExtensionInfo *info);

// The exports, looked up once: the running kernel does not change.
struct Exports {
    CountRoutine count;
    InfoRoutine info;
};

const Exports &FindExports()
{
    static const Exports exports{reinterpret_cast<CountRoutine>(xodk::console::system::FindKernelExport(EXTENSION_COUNT_ORDINAL)),
                                 reinterpret_cast<InfoRoutine>(xodk::console::system::FindKernelExport(EXTENSION_INFO_ORDINAL))};
    return exports;
}

// A field of the kernel's report (ended by a NUL or by its size) into text, reusing its room.
void AssignText(std::string &text, const char *field, size_t size)
{
    text.assign(field, strnlen(field, size));
}

std::string LowerCase(std::string text)
{
    for (char &character : text) {
        if (character >= 'A' && character <= 'Z')
            character = static_cast<char>(character - 'A' + 'a');
    }
    return text;
}

bool IsInFolder(const std::string &file)
{
    struct stat status{};
    return !file.empty() && stat((std::string(FOLDER) + "\\" + file).c_str(), &status) == 0 && !S_ISDIR(status.st_mode);
}

// The sections of oxos_extensions.ini, read with any case, spaces and comments: [name], extension = FILE, enabled = yes.
std::vector<Extension> ReadSections()
{
    namespace ini = xodk::runtime::files::ini;
    std::vector<Extension> sections;
    ini::Document settings;
    if (ini::Document::LoadFile(SETTINGS_PATH, &settings) != ini::Result::SUCCESS)
        return sections;
    for (const std::string &section : settings.ListSectionNames()) {
        if (sections.size() == MAX_EXTENSIONS)
            break;
        std::string name = LowerCase(section);
        std::string file = settings.GetStringValue(section, "extension", name + ".xos");
        bool on = settings.GetBoolValue(section, "enabled", false);
        sections.push_back(Extension{name, file, {}, on ? (LISTED | ENABLED) : LISTED, 0, 0, 0, 0, {}});
    }
    return sections;
}

}  // namespace

bool IsReported()
{
    const Exports &exports = FindExports();
    return exports.count != nullptr && exports.info != nullptr;
}

std::vector<Extension> ListReported()
{
    std::vector<Extension> list;
    ReadReported(list);
    return list;
}

void ReadReported(std::vector<Extension> &list)
{
    size_t used = 0;
    if (IsReported()) {
        const Exports &exports = FindExports();
        unsigned long count = exports.count();
        for (unsigned long index = 0; index < count && index < MAX_EXTENSIONS; index++) {
            ExtensionInfo info{};  // zeroed: a kernel older than interface 1.2 leaves statusText empty
            info.size = sizeof(info);
            if (exports.info(index, &info) == 0)
                break;
            if (used == list.size())
                list.emplace_back();
            Extension &extension = list[used++];
            AssignText(extension.name, info.name, sizeof(info.name));
            AssignText(extension.file, info.file, sizeof(info.file));
            AssignText(extension.version, info.version, sizeof(info.version));
            extension.state = info.state;
            extension.reason = info.reason;
            extension.status = info.status;
            extension.base = info.base;
            extension.imageSize = info.imageSize;
            AssignText(extension.statusText, info.statusText, sizeof(info.statusText));
        }
    }
    list.resize(used);
}

std::vector<Extension> ListFromFiles()
{
    std::vector<Extension> list = ReadSections();
    for (Extension &extension : list) {
        if (IsInFolder(extension.file))
            extension.state |= INSTALLED;
    }
    std::vector<xodk::console::storage::DirectoryEntry> entries;
    if (xodk::console::storage::ListDirectory(FOLDER, &entries) != xodk::console::storage::ListResult::SUCCESS)
        return list;
    for (const xodk::console::storage::DirectoryEntry &entry : entries) {
        std::string lower = LowerCase(entry.name);
        if (entry.isDirectory || lower.size() <= 4 || lower.compare(lower.size() - 4, 4, ".xos") != 0 || list.size() >= MAX_EXTENSIONS)
            continue;
        bool named = false;
        for (const Extension &extension : list)
            named = named || LowerCase(extension.file) == lower;
        if (!named)
            list.push_back(Extension{lower.substr(0, lower.size() - 4), entry.name, {}, INSTALLED, 0, 0, 0, 0, {}});
    }
    return list;
}

const Extension *Find(const std::vector<Extension> &list, const char *name)
{
    for (const Extension &extension : list) {
        if (LowerCase(extension.name) == name)
            return &extension;
    }
    return nullptr;
}

const char *DescribeReason(uint32_t reason)
{
    switch (reason) {
    case 1:
        return "FILE NOT READ";
    case 2:
        return "NOT A VALID EXTENSION";
    case 3:
        return "NO MEMORY";
    case 4:
        return "TOO LARGE";
    case 5:
        return "NEEDS A NEWER KERNEL";
    case 6:
        return "IT DECLINED TO START";
    default:
        return "UNKNOWN REASON";
    }
}

}  // namespace dash::extensions
