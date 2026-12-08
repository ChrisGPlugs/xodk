// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Reading an image file whole (image_private.h), for the decoders and the DDS reader.

#include "graphics/image/image_private.h"

#include <cstdio>
#include <memory>

namespace xodk::graphics::image {

namespace {

struct FileCloser {
    void operator()(FILE *file) const
    {
        fclose(file);
    }
};

}  // namespace

LoadResult ReadWholeFile(const char *path, std::vector<uint8_t> *bytes)
{
    std::unique_ptr<FILE, FileCloser> file(fopen(path, "rb"));
    if (file == nullptr)
        return LoadResult::CANNOT_OPEN;
    if (fseek(file.get(), 0, SEEK_END) != 0)
        return LoadResult::READ_FAILED;
    long size = ftell(file.get());
    if (size < 0 || fseek(file.get(), 0, SEEK_SET) != 0)
        return LoadResult::READ_FAILED;
    bytes->resize(static_cast<size_t>(size));
    if (fread(bytes->data(), 1, bytes->size(), file.get()) != bytes->size())
        return LoadResult::READ_FAILED;
    return LoadResult::SUCCESS;
}

}  // namespace xodk::graphics::image
