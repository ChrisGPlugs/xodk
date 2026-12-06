// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of safe saves (<xodk/runtime/files/safe_save.h>): each function is one call into its C++ twin
// (docs/cpp_style.md section 8).

#include <cstdlib>
#include <cstring>
#include <span>
#include <vector>
#include <xodk/runtime/files/safe_save.h>
#include <xodk/runtime/files/safe_save.hpp>

using namespace xodk::runtime::files;

static_assert(XODK_SAFE_SAVE_NAME_TOO_LONG == static_cast<int>(safe_save::Result::NAME_TOO_LONG));
static_assert(XODK_SAFE_SAVE_FATX_NAME_CHARACTERS == safe_save::FATX_NAME_CHARACTERS);

extern "C" const char *xodk_safe_save_describe_result(xodk_safe_save_result result)
{
    return safe_save::DescribeResult(static_cast<safe_save::Result>(result));
}

extern "C" xodk_safe_save_result xodk_safe_save_read_file_contents(const char *path, void **data, size_t *size)
{
    *data = nullptr;
    *size = 0;
    std::vector<std::byte> contents;
    safe_save::Result result = safe_save::ReadFileContents(path, &contents);
    if (result != safe_save::Result::SUCCESS)
        return static_cast<xodk_safe_save_result>(result);
    // One byte more, so an empty file still gets a pointer to free.
    *data = std::malloc(contents.size() + 1);
    if (*data == nullptr)
        return XODK_SAFE_SAVE_READ_FAILED;
    std::memcpy(*data, contents.data(), contents.size());
    *size = contents.size();
    return XODK_SAFE_SAVE_SUCCESS;
}

extern "C" xodk_safe_save_result xodk_safe_save_replace_file_contents(const char *path, const void *data, size_t size)
{
    std::span<const std::byte> contents(static_cast<const std::byte *>(data), size);
    return static_cast<xodk_safe_save_result>(safe_save::ReplaceFileContents(path, contents));
}
