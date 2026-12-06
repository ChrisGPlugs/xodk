// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Whole files written so that a power cut never leaves half of one: ReplaceFileContents writes the new contents to a
// temporary file beside the old one (a short name of its own, MakeTemporaryPath), flushes it to the disk, then renames
// it over the old one, so the file is the old one or the new one. For saves, settings, high scores: anything a title must not lose.
// INI and JSON documents save this way too (ini.hpp, json.hpp). The C API is <xodk/runtime/files/safe_save.h>.
//
//     std::vector<std::byte> profile = SerializeProfile();
//     safe_save::Result saved = safe_save::ReplaceFileContents("E:\\UDATA\\584f0001\\Profile\\profile.bin", profile);
//     if (saved != safe_save::Result::SUCCESS)
//         std::printf("profile not saved: %s\n", safe_save::DescribeResult(saved));
//
// A power cut while a file is replaced can leave its temporary file beside it: the next replace of the same file
// overwrites it. The rename
// replaces an existing file (src/runtime/c/files.cpp). Built for the PC as well, for the host tests.

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace xodk::runtime::files::safe_save {

// The longest file name FATX allows.
inline constexpr size_t FATX_NAME_CHARACTERS = 42;

// The longest file name the drive path is on takes: 42 on FATX, 255 on exFAT (pathconf's _PC_NAME_MAX of path, or of
// its nearest folder that exists); FATX's 42 when it cannot be told.
[[nodiscard]] size_t GetLongestNameCharacters(const char *path);

enum class Result : uint8_t {
    SUCCESS,
    FILE_NOT_FOUND,  // reading: the file or its folder is not there
    READ_FAILED,     // reading: the file is there but could not be read
    WRITE_FAILED,    // replacing: the file could not be written; the old one is unchanged
    NAME_TOO_LONG,   // replacing: the file's name is longer than its drive takes (GetLongestNameCharacters)
};

[[nodiscard]] const char *DescribeResult(Result result);

// Reads the whole file at path into contents (empty when it fails).
[[nodiscard]] Result ReadFileContents(const char *path, std::string *contents);
[[nodiscard]] Result ReadFileContents(const char *path, std::vector<std::byte> *contents);

// The temporary file a replacement of path writes before renaming it over path: in the same folder, named
// "xodk_" + 8 hex digits of a hash of the file's name + ".tmp" (17 characters, so any name FATX takes can be replaced),
// the same for the same path each time.
[[nodiscard]] std::string MakeTemporaryPath(std::string_view path);

// Makes contents the whole file at path: a temporary file, flushed, renamed over it.
[[nodiscard]] Result ReplaceFileContents(const char *path, std::string_view contents);
[[nodiscard]] Result ReplaceFileContents(const char *path, std::span<const std::byte> contents);

// A file replaced in pieces, with the same safety, for contents too big to hold in memory at once (an archive, a
// recording): Begin opens the temporary file (MakeTemporaryPath), Write appends to it, Commit flushes it to the disk and
// renames it over path. Without Commit (an error, a return) the destructor closes and deletes the temporary file, and
// path stays as it was.
//
//     safe_save::FileReplacement replacement;
//     safe_save::Result result = replacement.Begin("E:\\MyTitle\\replay.bin");
//     for (std::span<const std::byte> chunk : chunks)
//         result = result == safe_save::Result::SUCCESS ? replacement.Write(chunk) : result;
//     result = result == safe_save::Result::SUCCESS ? replacement.Commit() : result;
class FileReplacement {
public:
    FileReplacement() = default;
    ~FileReplacement();
    FileReplacement(const FileReplacement &) = delete;
    FileReplacement &operator=(const FileReplacement &) = delete;

    // Opens the temporary file for writing (an earlier one is overwritten).
    [[nodiscard]] Result Begin(const char *path);

    // Appends data to the temporary file.
    [[nodiscard]] Result Write(std::span<const std::byte> data);

    // Flushes the temporary file to the disk, closes it and renames it over the file.
    [[nodiscard]] Result Commit();

    // The open temporary file, for writers that also seek in what they wrote (a zip writer); null before Begin and
    // after Commit.
    [[nodiscard]] std::FILE *GetFile();

private:
    std::FILE *file = nullptr;
    std::string path;
    std::string temporaryPath;
};

}  // namespace xodk::runtime::files::safe_save
