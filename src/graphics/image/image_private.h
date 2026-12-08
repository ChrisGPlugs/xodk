// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// What the image module's C API, the OpenGL engine and the host tools share with its C++ API (src/graphics/image).
// Everything but CreateTextureFromPixels builds on the build machine too (tools/texture_compressor, tests/image_host).

#pragma once

#include <cstdint>
#include <span>
#include <vector>
#include <xodk/graphics/image.hpp>

namespace xodk::graphics::image {

// CreateTexture on pixels that are not in an Image (the C API's).
[[nodiscard]] void *CreateTextureFromPixels(uint32_t width, uint32_t height, const uint32_t *pixels, TextureLayout layout);

// The whole file at path into bytes (file_reading.cpp).
[[nodiscard]] LoadResult ReadWholeFile(const char *path, std::vector<uint8_t> *bytes);

// --- Compressed images (compressed_images.cpp, dds_files.cpp)

// A compressed image whose blocks are held elsewhere (a CompressedImage's, or the C API's).
struct CompressedImageView {
    uint32_t width = 0;
    uint32_t height = 0;
    CompressedFormat format = CompressedFormat::DXT1;
    bool premultipliedAlpha = false;
    uint32_t faceCount = 1;
    uint32_t levelCount = 0;
    const uint8_t *blocks = nullptr;
    size_t bytes = 0;
};

[[nodiscard]] CompressedImageView ViewOf(const CompressedImage &image);

// The bytes of one block of format, and of a level of width x height texels.
[[nodiscard]] uint32_t BytesPerBlock(CompressedFormat format);
[[nodiscard]] size_t LevelBytes(CompressedFormat format, uint32_t width, uint32_t height);

// The bytes all of an image's faces and levels take; 0 when no level fits the size (a level count above the full chain).
[[nodiscard]] size_t ImageBytes(CompressedFormat format, uint32_t width, uint32_t height, uint32_t faceCount, uint32_t levelCount);

[[nodiscard]] CompressedLevel FindLevel(const CompressedImageView &image, uint32_t face, uint32_t level);
[[nodiscard]] bool SaveDDS(const CompressedImageView &image, const char *path);

// Compress and CompressCubeMap on pixels that are not in Images: faces (1 or 6) of width x height A8R8G8B8 pixels each.
[[nodiscard]] bool CompressPixels(std::span<const uint32_t *const> faces, uint32_t width, uint32_t height, CompressedFormat format, Mipmaps mipmaps,
                                  CompressionQuality quality, CompressedImage *compressed);
[[nodiscard]] CompressedFormat ChooseCompressedFormat(const uint32_t *pixels, size_t count);

// --- DXT blocks (block_compression.cpp)

// Compresses 4 x 4 texels of R, G, B, A bytes (row after row) into one block of format. DXT1 ignores alpha;
// DXT1_WITH_ALPHA makes texels with alpha below 128 transparent.
void CompressBlock(const uint8_t *rgba, CompressedFormat format, CompressionQuality quality, uint8_t *block);

}  // namespace xodk::graphics::image
