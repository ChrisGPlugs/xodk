// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The console's drives as an FTP client sees them: "/" lists the hard disk's drives that are mapped (C, E, F, G, X, Y,
// Z), "/F/games/demo" is F:\games\demo. Paths are resolved against the session's folder, with "." and "..", either
// slash, and no drive paths or kernel paths from clients. Files and folders are read, written, listed and deleted
// with the C library's calls and xodk::console::storage by drive path.

#pragma once

#include <cstdint>
#include <ctime>
#include <string>
#include <system_error>
#include <vector>

namespace dash::file_system {

// --- Paths

// An FTP path as its parts, {"F", "games", "demo"}; the first part is the drive letter, in upper case. Empty: the root.
using PathParts = std::vector<std::string>;

// The drives the root can list, in the order it lists them.
inline constexpr const char *DRIVE_LETTERS = "CEFGXYZ";

// Maps the hard disk's partitions to their usual letters (storage::MountHardDiskDrives) and returns the letters mapped.
std::string MountDrives();

// The folder argument names, from folder (the session's), into resolved: an FTP path (/E/XODK-DEV; a relative one from
// folder) or a drive path (E:\XODK-DEV). False when a name holds a character a file name cannot have, or the path does
// not start with a drive the root lists.
[[nodiscard]] bool ResolvePath(const PathParts &folder, const std::string &argument, PathParts *resolved);

// "/F/games/demo", or "/" for the root.
[[nodiscard]] std::string FormatFtpPath(const PathParts &parts);

// "F:\games\demo", or "F:\" for a drive's top. The parts must name a drive.
[[nodiscard]] std::string FormatDrivePath(const PathParts &parts);

// A drive path ("E:\XODK-DEV\demo") as its parts; empty when it does not start with a drive letter and a colon.
[[nodiscard]] PathParts SplitDrivePath(const std::string &path);

// --- Files and folders

struct EntryInfo {
    bool exists;
    bool isDirectory;
    int64_t size;    // 0 for a folder
    time_t written;  // seconds since 1970 (UTC); 0 when not known
};

[[nodiscard]] EntryInfo GetEntryInfo(const PathParts &parts);

struct FolderEntry {
    std::string name;
    bool isDirectory;
    int64_t size;
    time_t written;
};

// The folder's entries (at the root, the drives) into entries.
[[nodiscard]] std::error_code ListFolder(const PathParts &parts, std::vector<FolderEntry> *entries);

// Deletes a file, or an empty folder when directory is true; the entry must be of that kind.
[[nodiscard]] std::error_code DeleteEntry(const PathParts &parts, bool directory);

// Deletes a folder and everything in it (or a file); never a drive's top.
[[nodiscard]] std::error_code DeleteTree(const PathParts &parts);

[[nodiscard]] std::error_code MakeFolder(const PathParts &parts);

// Renames or moves a file or folder; to must not exist. Between drives the entry is copied, then deleted, and
// copiedAcrossDrives is set.
[[nodiscard]] std::error_code MoveEntry(const PathParts &from, const PathParts &to, bool *copiedAcrossDrives);

// --- Text

// The time of a LIST line as ls writes it: "Nov 28 14:05" within half a year of now, "Nov 28  2025" otherwise.
[[nodiscard]] std::string FormatListTime(time_t written, time_t now);

// MDTM's and MLSD's time, "20261128140531" (UTC).
[[nodiscard]] std::string FormatMachineTime(time_t written);

// The words for a failure, for a reply and the log: "No such file or folder", else what the error says of itself.
[[nodiscard]] std::string DescribeError(std::error_code error);

}  // namespace dash::file_system
