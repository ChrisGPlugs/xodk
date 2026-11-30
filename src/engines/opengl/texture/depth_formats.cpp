// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// ARB_depth_texture's formats (texture/textures.h): depth textures laid out as the
// NV2A's depth buffers, Z16 (16-bit words) and Z24S8 (32-bit words, the stencil in the low byte and the depth above it),
// so a framebuffer object draws into them as its depth buffer. Sampled with ARB_shadow's compare, the stage reads them
// as the depth formats (SZ_DEPTH_Y16, SZ_DEPTH_X8_Y24 and the linear LU_IMAGE_DEPTH ones) and compares each texel with
// the coordinate r in the depth buffer's units, which the texture matrix scales GL's 0 to 1 to (emit/emit_textures.cpp);
// the result is 1 or 0 in every channel. Without the compare the NV2A has no depth luminance: the 16-bit depth samples as
// A8Y8 and the 24-bit depth as A8R8G8B8, whose alpha holds the depth's top 8 bits, and the texture environment reads the
// alpha for the colour too (texture/environment.cpp). (Y16 would keep 16 bits, but xemu does not have it.)

#include "engines/opengl/texture/textures.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace xodk::graphics::gl {

namespace {

constexpr uint32_t DEPTH16_MAXIMUM = 0xFFFF;
constexpr uint32_t DEPTH24_MAXIMUM = 0xFFFFFF;

uint32_t ReadWord(const uint8_t *source, uint32_t bytes, bool swap)
{
    uint32_t value = 0;
    for (uint32_t index = 0; index < bytes; index++) {
        uint32_t byte = source[swap ? bytes - 1 - index : index];
        value |= byte << (8 * index);
    }
    return value;
}

// A depth component of type as 0 to 1.
double DepthComponent(const uint8_t *source, GLenum type, bool swap)
{
    switch (type) {
    case GL_UNSIGNED_BYTE:
        return source[0] / 255.0;
    case GL_BYTE:
        return std::max(static_cast<int8_t>(source[0]) / 127.0, 0.0);
    case GL_UNSIGNED_SHORT:
        return ReadWord(source, 2, swap) / 65535.0;
    case GL_SHORT:
        return std::max(static_cast<int16_t>(ReadWord(source, 2, swap)) / 32767.0, 0.0);
    case GL_UNSIGNED_INT:
        return ReadWord(source, 4, swap) / 4294967295.0;
    case GL_INT:
        return std::max(static_cast<int32_t>(ReadWord(source, 4, swap)) / 2147483647.0, 0.0);
    default: {
        uint32_t bits = ReadWord(source, 4, swap);
        float value;
        std::memcpy(&value, &bits, sizeof(value));
        return std::clamp(static_cast<double>(value), 0.0, 1.0);
    }
    }
}

uint32_t ComponentBytesOf(GLenum type)
{
    switch (type) {
    case GL_UNSIGNED_BYTE:
    case GL_BYTE:
        return 1;
    case GL_UNSIGNED_SHORT:
    case GL_SHORT:
        return 2;
    default:
        return 4;
    }
}

void StoreDepth(uint8_t *texel, Storage storage, uint32_t depth, uint32_t stencil)
{
    if (storage == Storage::DEPTH16) {
        texel[0] = static_cast<uint8_t>(depth);
        texel[1] = static_cast<uint8_t>(depth >> 8);
        return;
    }
    uint32_t word = (depth << 8) | (stencil & 0xFF);
    std::memcpy(texel, &word, sizeof(word));
}

// The depth of a texel as its top 8 bits.
uint8_t DepthTopByte(const uint8_t *texel, Storage storage)
{
    return storage == Storage::DEPTH16 ? texel[1] : texel[3];
}

}  // namespace

std::optional<InternalFormat> FindDepthInternalFormat(GLenum internalFormat)
{
    switch (internalFormat) {
    case GL_DEPTH_COMPONENT16:
        return InternalFormat{BaseFormat::DEPTH, Storage::DEPTH16, false};
    case GL_DEPTH_COMPONENT:
    case GL_DEPTH_COMPONENT24:
    case GL_DEPTH_COMPONENT32:
    case GL_DEPTH_STENCIL_EXT:
    case GL_DEPTH24_STENCIL8_EXT:
        return InternalFormat{BaseFormat::DEPTH, Storage::DEPTH24_STENCIL8, false};
    default:
        return std::nullopt;
    }
}

bool IsDepthStorage(Storage storage)
{
    return storage == Storage::DEPTH16 || storage == Storage::DEPTH24_STENCIL8;
}

bool IsDepthPixelFormat(GLenum format)
{
    return format == GL_DEPTH_COMPONENT || format == GL_DEPTH_STENCIL_EXT;
}

bool IsValidDepthPixelFormat(GLenum format, GLenum type)
{
    if (format == GL_DEPTH_STENCIL_EXT)
        return type == GL_UNSIGNED_INT_24_8_EXT;
    if (format != GL_DEPTH_COMPONENT)
        return false;
    return type == GL_UNSIGNED_BYTE || type == GL_BYTE || type == GL_UNSIGNED_SHORT || type == GL_SHORT || type == GL_UNSIGNED_INT || type == GL_INT
           || type == GL_FLOAT;
}

float DepthMaximumOf(Storage storage)
{
    return static_cast<float>(storage == Storage::DEPTH16 ? DEPTH16_MAXIMUM : DEPTH24_MAXIMUM);
}

gpu::TextureFormat DepthHardwareFormat(Storage storage, bool swizzled, bool compare)
{
    using gpu::TextureFormat;
    bool depth16 = storage == Storage::DEPTH16;
    if (compare) {
        if (depth16)
            return swizzled ? TextureFormat::DEPTH_Y16_SWIZZLED : TextureFormat::DEPTH_Y16;
        return swizzled ? TextureFormat::DEPTH_X8_Y24_SWIZZLED : TextureFormat::DEPTH_X8_Y24;
    }
    if (depth16)
        return swizzled ? TextureFormat::A8Y8_SWIZZLED : TextureFormat::A8Y8;
    return swizzled ? TextureFormat::A8R8G8B8_SWIZZLED : TextureFormat::A8R8G8B8;
}

bool DepthReadsAlpha(const TextureObject &texture)
{
    return IsDepthStorage(texture.storage.format) && texture.compareMode == GL_NONE;
}

bool ComparesDepth(const TextureObject &texture)
{
    return IsDepthStorage(texture.storage.format) && texture.compareMode == GL_COMPARE_R_TO_TEXTURE;
}

void ConvertDepthRow(const uint8_t *source, GLenum format, GLenum type, bool swapBytes, uint32_t count, Storage storage, uint8_t *texels)
{
    uint32_t texelBytes = BytesPerTexel(storage);
    uint32_t maximum = storage == Storage::DEPTH16 ? DEPTH16_MAXIMUM : DEPTH24_MAXIMUM;
    for (uint32_t pixel = 0; pixel < count; pixel++) {
        uint8_t *texel = texels + static_cast<size_t>(pixel) * texelBytes;
        if (format == GL_DEPTH_STENCIL_EXT) {
            // GL_UNSIGNED_INT_24_8_EXT: the depth in the top 24 bits, the stencil in the low 8, as Z24S8 holds them.
            uint32_t word = ReadWord(source + static_cast<size_t>(pixel) * 4, 4, swapBytes);
            uint32_t depth = word >> 8;
            StoreDepth(texel, storage, storage == Storage::DEPTH16 ? depth >> 8 : depth, word);
            continue;
        }
        double value = DepthComponent(source + static_cast<size_t>(pixel) * ComponentBytesOf(type), type, swapBytes);
        StoreDepth(texel, storage, static_cast<uint32_t>(std::lround(value * maximum)), 0);
    }
}

void DecodeDepthTexels(const uint8_t *texels, uint32_t count, Storage storage, uint8_t *rgba)
{
    uint32_t texelBytes = BytesPerTexel(storage);
    for (uint32_t pixel = 0; pixel < count; pixel++) {
        uint8_t value = DepthTopByte(texels + static_cast<size_t>(pixel) * texelBytes, storage);
        uint8_t *to = rgba + static_cast<size_t>(pixel) * 4;
        to[0] = to[1] = to[2] = to[3] = value;
    }
}

void EncodeDepthTexels(const uint8_t *rgba, uint32_t count, Storage storage, uint8_t *texels)
{
    uint32_t texelBytes = BytesPerTexel(storage);
    uint32_t maximum = storage == Storage::DEPTH16 ? DEPTH16_MAXIMUM : DEPTH24_MAXIMUM;
    for (uint32_t pixel = 0; pixel < count; pixel++) {
        uint32_t depth = (static_cast<uint32_t>(rgba[static_cast<size_t>(pixel) * 4]) * maximum + 127) / 255;
        StoreDepth(texels + static_cast<size_t>(pixel) * texelBytes, storage, depth, 0);
    }
}

}  // namespace xodk::graphics::gl
