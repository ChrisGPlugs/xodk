// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The FTP server's view of the drives (file_system.hpp), on the C library's file calls (<sys/stat.h>, <unistd.h>) and
// xodk::console::storage. LIST's lines follow ls -l's long format, MLSD's and MDTM's times RFC 3659.

#include "file_system.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>
#include <xodk.hpp>

namespace dash::file_system {

namespace {

// What a file with no time (a zero written time) shows: 2014-01-01, as a date no file on the console has.
constexpr time_t NO_TIME_SHOWN = 1388534400;

bool IsDriveListed(char letter)
{
    for (const char *drive = DRIVE_LETTERS; *drive != '\0'; drive++) {
        if (*drive == letter)
            return xodk::console::storage::IsDriveMounted(letter);
    }
    return false;
}

}  // namespace

// --- Paths

std::string MountDrives()
{
    return xodk::console::storage::MountHardDiskDrives();
}

bool ResolvePath(const PathParts &folder, const std::string &given, PathParts *resolved)
{
    // A drive path (E:\XODK-DEV\title, E:/XODK-DEV) names the same place as /E/XODK-DEV/title.
    bool drivePath = given.size() >= 2 && std::isalpha(static_cast<unsigned char>(given[0])) && given[1] == ':' &&
                     (given.size() == 2 || given[2] == '\\' || given[2] == '/');
    std::string argument = drivePath ? "/" + given.substr(0, 1) + "/" + given.substr(std::min<size_t>(given.size(), 3)) : given;
    bool absolute = !argument.empty() && (argument[0] == '/' || argument[0] == '\\');
    PathParts parts = absolute ? PathParts{} : folder;
    std::string part;
    for (size_t index = 0; index <= argument.size(); index++) {
        char character = index < argument.size() ? argument[index] : '/';
        if (character != '/' && character != '\\') {
            part += character;
            continue;
        }
        if (part == "..") {
            if (!parts.empty())
                parts.pop_back();
        } else if (!part.empty() && part != ".") {
            if (part.find_first_of(":*?\"<>|") != std::string::npos)
                return false;
            parts.push_back(part);
        }
        part.clear();
    }
    if (!parts.empty()) {
        if (parts[0].size() != 1)
            return false;
        parts[0][0] = static_cast<char>(parts[0][0] & ~0x20);
        if (!IsDriveListed(parts[0][0]))
            return false;
    }
    *resolved = std::move(parts);
    return true;
}

std::string FormatFtpPath(const PathParts &parts)
{
    std::string path;
    for (const std::string &part : parts)
        path += "/" + part;
    return path.empty() ? "/" : path;
}

std::string FormatDrivePath(const PathParts &parts)
{
    std::string path = parts[0] + ":\\";
    for (size_t index = 1; index < parts.size(); index++) {
        if (index > 1)
            path += "\\";
        path += parts[index];
    }
    return path;
}

PathParts SplitDrivePath(const std::string &path)
{
    if (path.size() < 2 || path[1] != ':')
        return {};
    PathParts parts{std::string(1, static_cast<char>(path[0] & ~0x20))};
    std::string part;
    for (size_t index = 2; index <= path.size(); index++) {
        char character = index < path.size() ? path[index] : '\\';
        if (character != '\\' && character != '/') {
            part += character;
            continue;
        }
        if (!part.empty())
            parts.push_back(part);
        part.clear();
    }
    return parts;
}

// --- Files and folders

namespace {

// The C library's last error as an error code.
std::error_code LastError()
{
    return std::error_code(errno, std::generic_category());
}

std::error_code ErrorOf(xodk::console::storage::ListResult result)
{
    switch (result) {
    case xodk::console::storage::ListResult::SUCCESS:
        return {};
    case xodk::console::storage::ListResult::NOT_FOUND:
        return std::make_error_code(std::errc::no_such_file_or_directory);
    case xodk::console::storage::ListResult::NOT_A_FOLDER:
        return std::make_error_code(std::errc::not_a_directory);
    case xodk::console::storage::ListResult::FAILED:
        break;
    }
    return std::make_error_code(std::errc::io_error);
}

// Copies the file at source to target, which must not exist.
std::error_code CopyFile(const std::string &source, const std::string &target)
{
    constexpr size_t COPY_BUFFER_BYTES = 64 * 1024;
    std::FILE *input = std::fopen(source.c_str(), "rb");
    if (input == nullptr)
        return LastError();
    std::FILE *output = std::fopen(target.c_str(), "wb");
    if (output == nullptr) {
        std::error_code error = LastError();
        std::fclose(input);
        return error;
    }
    std::vector<char> buffer(COPY_BUFFER_BYTES);
    std::error_code error;
    for (;;) {
        size_t count = std::fread(buffer.data(), 1, buffer.size(), input);
        if (count > 0 && std::fwrite(buffer.data(), 1, count, output) != count) {
            error = LastError();
            break;
        }
        if (count < buffer.size()) {
            if (std::ferror(input))
                error = LastError();
            break;
        }
    }
    std::fclose(input);
    if (std::fclose(output) != 0 && !error)
        error = LastError();
    return error;
}

// Copies the file or folder at source, with everything in it, to target, which must not exist.
std::error_code CopyTree(const std::string &source, const std::string &target)
{
    struct stat status{};
    if (stat(source.c_str(), &status) != 0)
        return LastError();
    if (!S_ISDIR(status.st_mode))
        return CopyFile(source, target);
    if (mkdir(target.c_str(), 0777) != 0)
        return LastError();
    std::vector<xodk::console::storage::DirectoryEntry> entries;
    std::error_code error = ErrorOf(xodk::console::storage::ListDirectory(source.c_str(), &entries));
    for (size_t index = 0; !error && index < entries.size(); index++)
        error = CopyTree(source + "\\" + entries[index].name, target + "\\" + entries[index].name);
    return error;
}

}  // namespace

EntryInfo GetEntryInfo(const PathParts &parts)
{
    if (parts.size() <= 1)
        return EntryInfo{parts.empty() || IsDriveListed(parts[0][0]), true, 0, 0};
    struct stat status{};
    if (stat(FormatDrivePath(parts).c_str(), &status) != 0)
        return EntryInfo{false, false, 0, 0};
    bool directory = S_ISDIR(status.st_mode);
    return EntryInfo{true, directory, directory ? 0 : static_cast<int64_t>(status.st_size), status.st_mtime};
}

std::error_code ListFolder(const PathParts &parts, std::vector<FolderEntry> *entries)
{
    entries->clear();
    if (parts.empty()) {
        for (const char *drive = DRIVE_LETTERS; *drive != '\0'; drive++) {
            if (xodk::console::storage::IsDriveMounted(*drive))
                entries->push_back(FolderEntry{std::string(1, *drive), true, 0, 0});
        }
        return {};
    }
    // The entries come with their kind, size and time from the folder listing itself, so nothing more is read.
    std::vector<xodk::console::storage::DirectoryEntry> found;
    std::error_code error = ErrorOf(xodk::console::storage::ListDirectory(FormatDrivePath(parts).c_str(), &found));
    if (error)
        return error;
    for (const xodk::console::storage::DirectoryEntry &entry : found) {
        entries->push_back(FolderEntry{entry.name, entry.isDirectory, static_cast<int64_t>(entry.size), static_cast<time_t>(entry.lastWriteTime)});
    }
    return {};
}

std::error_code DeleteEntry(const PathParts &parts, bool directory)
{
    if (parts.size() < 2)
        return std::make_error_code(std::errc::permission_denied);
    std::string path = FormatDrivePath(parts);
    struct stat status{};
    if (stat(path.c_str(), &status) != 0)
        return LastError();
    if (directory != S_ISDIR(status.st_mode))
        return std::make_error_code(directory ? std::errc::not_a_directory : std::errc::is_a_directory);
    if ((directory ? rmdir(path.c_str()) : unlink(path.c_str())) != 0)
        return LastError();
    return {};
}

std::error_code DeleteTree(const PathParts &parts)
{
    if (parts.size() < 2)
        return std::make_error_code(std::errc::permission_denied);
    std::string path = FormatDrivePath(parts);
    struct stat status{};
    if (stat(path.c_str(), &status) != 0)
        return LastError();
    if (!xodk::console::storage::DeleteTree(path.c_str()))
        return std::make_error_code(std::errc::io_error);
    return {};
}

std::error_code MakeFolder(const PathParts &parts)
{
    if (parts.size() < 2)
        return std::make_error_code(std::errc::permission_denied);
    if (mkdir(FormatDrivePath(parts).c_str(), 0777) != 0)
        return LastError();
    return {};
}

std::error_code MoveEntry(const PathParts &from, const PathParts &to, bool *copiedAcrossDrives)
{
    *copiedAcrossDrives = false;
    if (from.size() < 2 || to.size() < 2)
        return std::make_error_code(std::errc::permission_denied);
    std::string source = FormatDrivePath(from);
    std::string target = FormatDrivePath(to);
    struct stat status{};
    if (stat(target.c_str(), &status) == 0)
        return std::make_error_code(std::errc::file_exists);
    if (from[0] == to[0]) {
        if (rename(source.c_str(), target.c_str()) != 0)
            return LastError();
        return {};
    }
    // Another drive is another volume, which a rename cannot reach: copy, then delete what was copied.
    std::error_code error = CopyTree(source, target);
    if (error) {
        static_cast<void>(xodk::console::storage::DeleteTree(target.c_str()));
        return error;
    }
    *copiedAcrossDrives = true;
    if (!xodk::console::storage::DeleteTree(source.c_str()))
        return std::make_error_code(std::errc::io_error);
    return {};
}

// --- Text

namespace {

constexpr const char *MONTH_NAMES[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
// ls's "recent": within six months (of 30.4 days) before now, and not more than an hour ahead.
constexpr time_t RECENT_SECONDS = 15'778'476;
constexpr time_t FUTURE_SLACK_SECONDS = 3600;

std::tm BreakDown(time_t written)
{
    time_t shown = written > 0 ? written : NO_TIME_SHOWN;
    std::tm fields{};
    gmtime_r(&shown, &fields);
    return fields;
}

}  // namespace

std::string FormatListTime(time_t written, time_t now)
{
    std::tm fields = BreakDown(written);
    time_t shown = written > 0 ? written : NO_TIME_SHOWN;
    char text[24];
    if (shown <= now + FUTURE_SLACK_SECONDS && now - shown < RECENT_SECONDS)
        std::snprintf(text, sizeof(text), "%s %2d %02d:%02d", MONTH_NAMES[fields.tm_mon], fields.tm_mday, fields.tm_hour, fields.tm_min);
    else
        std::snprintf(text, sizeof(text), "%s %2d  %4d", MONTH_NAMES[fields.tm_mon], fields.tm_mday, fields.tm_year + 1900);
    return text;
}

std::string FormatMachineTime(time_t written)
{
    std::tm fields = BreakDown(written);
    char text[24];
    std::snprintf(text, sizeof(text), "%04d%02d%02d%02d%02d%02d", fields.tm_year + 1900, fields.tm_mon + 1, fields.tm_mday, fields.tm_hour, fields.tm_min,
                  fields.tm_sec);
    return text;
}

std::string DescribeError(std::error_code error)
{
    if (error == std::errc::no_such_file_or_directory)
        return "No such file or folder";
    if (error == std::errc::file_exists)
        return "Already exists";
    if (error == std::errc::permission_denied || error == std::errc::operation_not_permitted)
        return "Access denied";
    if (error == std::errc::directory_not_empty)
        return "Folder not empty";
    if (error == std::errc::device_or_resource_busy)
        return "File in use";
    if (error == std::errc::no_space_on_device)
        return "Disk full";
    if (error == std::errc::filename_too_long || error == std::errc::invalid_argument)
        return "Invalid name";
    if (error == std::errc::is_a_directory)
        return "Is a folder";
    if (error == std::errc::not_a_directory)
        return "Not a folder";
    if (error == std::errc::read_only_file_system)
        return "Read-only";
    return "Failed (" + error.message() + ")";
}

}  // namespace dash::file_system
