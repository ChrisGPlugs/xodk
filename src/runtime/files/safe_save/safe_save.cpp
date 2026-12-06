// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Whole files read and replaced safely (safe_save.hpp).

#include "runtime/files/safe_save/safe_save.hpp"

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <string>
#include <unistd.h>

namespace xodk::runtime::files::safe_save {

namespace {

// Where the last part of path, its file name, starts.
size_t FileNameStart(std::string_view path)
{
    size_t separator = path.find_last_of("\\/");
    return separator == std::string_view::npos ? 0 : separator + 1;
}

// FNV-1a, 32 bits (the FNV hash's public description by Fowler, Noll and Vo): spreads names over the temporary names.
uint32_t HashName(std::string_view name)
{
    constexpr uint32_t OFFSET_BASIS = 2166136261u;
    constexpr uint32_t PRIME = 16777619u;
    uint32_t hash = OFFSET_BASIS;
    for (char character : name) {
        hash ^= static_cast<uint8_t>(character);
        hash *= PRIME;
    }
    return hash;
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
        return "the file's name is longer than its drive allows";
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

size_t GetLongestNameCharacters(const char *path)
{
    std::string current = path;
    while (!current.empty()) {
        long longest = pathconf(current.c_str(), _PC_NAME_MAX);
        if (longest > 0)
            return static_cast<size_t>(longest);
        while (!current.empty() && (current.back() == '\\' || current.back() == '/'))
            current.pop_back();
        size_t separator = current.find_last_of("\\/");
        if (separator == std::string::npos)
            break;
        current.resize(separator + 1);
    }
    return FATX_NAME_CHARACTERS;
}

std::string MakeTemporaryPath(std::string_view path)
{
    size_t nameStart = FileNameStart(path);
    char name[18];
    std::snprintf(name, sizeof(name), "xodk_%08x.tmp", static_cast<unsigned int>(HashName(path.substr(nameStart))));
    return std::string(path.substr(0, nameStart)) + name;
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
    if (path.size() - FileNameStart(path) > GetLongestNameCharacters(target))
        return Result::NAME_TOO_LONG;
    temporaryPath = MakeTemporaryPath(path);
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
