// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// S3TC compression on upload (texture/textures.h): glTexImage2D with a GL_COMPRESSED_*_S3TC_* internal format and
// uncompressed pixels stores DXT1, DXT3 or DXT5 blocks, as a driver with a compressor does, so the texture takes the
// GPU memory of its blocks (a quarter or an eighth of A8R8G8B8). The NV2A samples the blocks directly. The blocks are
// the image module's (src/graphics/image/block_compression.cpp), in its fast mode.

#include "engines/opengl/texture/textures.h"

#include "graphics/image/image_private.h"

namespace xodk::graphics::gl {

std::optional<InternalFormat> FindCompressingFormat(GLenum internalFormat)
{
    switch (internalFormat) {
    case GL_COMPRESSED_RGB_S3TC_DXT1_EXT:
        return InternalFormat{BaseFormat::RGB, Storage::DXT1, true};
    case GL_COMPRESSED_RGBA_S3TC_DXT1_EXT:
        return InternalFormat{BaseFormat::RGBA, Storage::DXT1, true};
    case GL_COMPRESSED_RGBA_S3TC_DXT3_EXT:
        return InternalFormat{BaseFormat::RGBA, Storage::DXT3, true};
    case GL_COMPRESSED_RGBA_S3TC_DXT5_EXT:
        return InternalFormat{BaseFormat::RGBA, Storage::DXT5, true};
    default:
        return std::nullopt;
    }
}

void CompressBlock(const uint8_t *rgba, Storage storage, BaseFormat base, uint8_t *block)
{
    switch (storage) {
    case Storage::DXT1:
        image::CompressBlock(rgba, base == BaseFormat::RGBA ? image::CompressedFormat::DXT1_WITH_ALPHA : image::CompressedFormat::DXT1,
                             image::CompressionQuality::FAST, block);
        return;
    case Storage::DXT3:
        image::CompressBlock(rgba, image::CompressedFormat::DXT3, image::CompressionQuality::FAST, block);
        return;
    case Storage::DXT5:
        image::CompressBlock(rgba, image::CompressedFormat::DXT5, image::CompressionQuality::FAST, block);
        return;
    default:
        return;
    }
}

}  // namespace xodk::graphics::gl
