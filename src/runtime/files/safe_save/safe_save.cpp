// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Whole files read and replaced safely (safe_save.hpp).

#include "runtime/files/safe_save/safe_save.hpp"

#include <cerrno>
#include <cstdio>
#include <unistd.h>

namespace xodk::runtime::files::safe_save {

namespace {

// The length of the last part of path: its file name.
size_t FileNameLength(std::string_view path)
{
    size_t separator = path.find_last_of("\\/");
    return separator == std::string_view::npos ? path.size() : path.size() - separator - 1;
}

Result Replace(const char *path, const void *data, size_t size)
{
    FileReplacement replacement;
    Result result = replacement.Begin(path);
    if (result == Result::SUCCESS)
        result = replacement.Write(std::span<const std::byte>(static_cast<const std::byte *>(data), size));
    if (result == Result::SUCCESS)
        result = replacement.Commit();
    return result;
}

// Reads the whole file at path into contents, a std::string or a std::vector<std::byte>.
template <typename Contents>
Result Read(const char *path, Contents *contents)
{
    contents->clear();
    std::FILE *file = std::fopen(path, "rb");
    if (file == nullptr)
        return errno == ENOENT ? Result::FILE_NOT_FOUND : Result::READ_FAILED;
    char buffer[4096];
    size_t count = 0;
    while ((count = std::fread(buffer, 1, sizeof(buffer), file)) > 0) {
        auto *bytes = reinterpret_cast<const typename Contents::value_type *>(buffer);
        contents->insert(contents->end(), bytes, bytes + count);
    }
    bool failed = std::ferror(file) != 0;
    std::fclose(file);
    if (failed) {
        contents->clear();
        return Result::READ_FAILED;
    }
    return Result::SUCCESS;
}

}  // namespace

const char *DescribeResult(Result result)
{
    switch (result) {
    case Result::SUCCESS:
        return "success";
    case Result::FILE_NOT_FOUND:
        return "the file is not there";
    case Result::READ_FAILED:
        return "the file could not be read";
    case Result::WRITE_FAILED:
        return "the file could not be written";
    case Result::NAME_TOO_LONG:
        return "the file's name is too long for its temporary file";
    }
    return "unknown result";
}

Result ReadFileContents(const char *path, std::string *contents)
{
    return Read(path, contents);
}

Result ReadFileContents(const char *path, std::vector<std::byte> *contents)
{
    return Read(path, contents);
}

Result ReplaceFileContents(const char *path, std::string_view contents)
{
    return Replace(path, contents.data(), contents.size());
}

Result ReplaceFileContents(const char *path, std::span<const std::byte> contents)
{
    return Replace(path, contents.data(), contents.size());
}

// --- Files replaced in pieces

FileReplacement::~FileReplacement()
{
    if (file == nullptr)
        return;
    std::fclose(file);
    std::remove(temporaryPath.c_str());
}

Result FileReplacement::Begin(const char *target)
{
    if (file != nullptr) {
        std::fclose(file);
        std::remove(temporaryPath.c_str());
        file = nullptr;
    }
    path = target;
    temporaryPath = path + ".tmp";
    if (FileNameLength(temporaryPath) > FATX_NAME_CHARACTERS)
        return Result::NAME_TOO_LONG;
    file = std::fopen(temporaryPath.c_str(), "wb+");
    return file != nullptr ? Result::SUCCESS : Result::WRITE_FAILED;
}

Result FileReplacement::Write(std::span<const std::byte> data)
{
    if (file == nullptr)
        return Result::WRITE_FAILED;
    return std::fwrite(data.data(), 1, data.size(), file) == data.size() ? Result::SUCCESS : Result::WRITE_FAILED;
}

Result FileReplacement::Commit()
{
    if (file == nullptr)
        return Result::WRITE_FAILED;
    bool flushed = std::fflush(file) == 0 && fsync(fileno(file)) == 0;
    bool closed = std::fclose(file) == 0;
    file = nullptr;
    if (!flushed || !closed || std::rename(temporaryPath.c_str(), path.c_str()) != 0) {
        std::remove(temporaryPath.c_str());
        return Result::WRITE_FAILED;
    }
    return Result::SUCCESS;
}

std::FILE *FileReplacement::GetFile()
{
    return file;
}

}  // namespace xodk::runtime::files::safe_save
