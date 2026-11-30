// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Texture formats (texture/textures.h): GL 1.5's internal formats on the NV2A's texel formats (every internal format
// maps to the nearest one the hardware has: 8-bit channels for the 10- to 16-bit ones, A8R8G8B8 or A8B8G8R8 for RGB),
// pixels in client memory (GL 1.5 §3.6.4: the formats and types of tables 3.5-3.8, the unpack state) converted to RGBA
// bytes, and RGBA bytes to and from each storage. The channel layouts of Y8, A8, AY8 and A8Y8 follow xemu's description
// of the hardware (luminance, alpha with colour 1, intensity, luminance then alpha).

#include "engines/opengl/texture/textures.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace xodk::graphics::gl {

namespace {

// --- Internal formats

bool IsAnyOf(GLenum value, std::initializer_list<GLenum> values)
{
    return std::find(values.begin(), values.end(), value) != values.end();
}

// RGB and RGBA textures keep the layout of the pixels they are given when it is one of the hardware's.
Storage EightBitStorage(GLenum userFormat)
{
    return userFormat == GL_BGRA || userFormat == GL_BGR ? Storage::BGRA8 : Storage::RGBA8;
}

// --- Unpacking

// A packed type's components: how many, and each one's lowest bit and width, first component first (GL 1.5 table 3.8).
struct PackedLayout {
    uint32_t bytes;
    uint32_t components;
    uint8_t shift[4];
    uint8_t bits[4];
};

std::optional<PackedLayout> PackedLayoutOf(GLenum type)
{
    switch (type) {
    case GL_UNSIGNED_BYTE_3_3_2:
        return PackedLayout{1, 3, {5, 2, 0, 0}, {3, 3, 2, 0}};
    case GL_UNSIGNED_BYTE_2_3_3_REV:
        return PackedLayout{1, 3, {0, 3, 6, 0}, {3, 3, 2, 0}};
    case GL_UNSIGNED_SHORT_5_6_5:
        return PackedLayout{2, 3, {11, 5, 0, 0}, {5, 6, 5, 0}};
    case GL_UNSIGNED_SHORT_5_6_5_REV:
        return PackedLayout{2, 3, {0, 5, 11, 0}, {5, 6, 5, 0}};
    case GL_UNSIGNED_SHORT_4_4_4_4:
        return PackedLayout{2, 4, {12, 8, 4, 0}, {4, 4, 4, 4}};
    case GL_UNSIGNED_SHORT_4_4_4_4_REV:
        return PackedLayout{2, 4, {0, 4, 8, 12}, {4, 4, 4, 4}};
    case GL_UNSIGNED_SHORT_5_5_5_1:
        return PackedLayout{2, 4, {11, 6, 1, 0}, {5, 5, 5, 1}};
    case GL_UNSIGNED_SHORT_1_5_5_5_REV:
        return PackedLayout{2, 4, {0, 5, 10, 15}, {5, 5, 5, 1}};
    case GL_UNSIGNED_INT_8_8_8_8:
        return PackedLayout{4, 4, {24, 16, 8, 0}, {8, 8, 8, 8}};
    case GL_UNSIGNED_INT_8_8_8_8_REV:
        return PackedLayout{4, 4, {0, 8, 16, 24}, {8, 8, 8, 8}};
    case GL_UNSIGNED_INT_10_10_10_2:
        return PackedLayout{4, 4, {22, 12, 2, 0}, {10, 10, 10, 2}};
    case GL_UNSIGNED_INT_2_10_10_10_REV:
        return PackedLayout{4, 4, {0, 10, 20, 30}, {10, 10, 10, 2}};
    default:
        return std::nullopt;
    }
}

uint32_t ComponentCount(GLenum format)
{
    switch (format) {
    case GL_LUMINANCE_ALPHA:
    case GL_HILO_NV:
    case GL_DSDT_NV:
        return 2;
    case GL_RGB:
    case GL_BGR:
    case GL_DSDT_MAG_NV:
        return 3;
    case GL_RGBA:
    case GL_BGRA:
    case GL_DSDT_MAG_VIB_NV:
        return 4;
    default:
        return 1;
    }
}

uint32_t ComponentBytes(GLenum type)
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

// A value of 0 to maximum as a byte, rounded.
uint8_t ScaleToByte(uint32_t value, uint32_t maximum)
{
    return static_cast<uint8_t>((value * 255u + maximum / 2) / maximum);
}

uint8_t FloatToByte(float value)
{
    return static_cast<uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
}

// bytes bytes at source as a little-endian integer, reversed first when swap.
uint32_t ReadInteger(const uint8_t *source, uint32_t bytes, bool swap)
{
    uint32_t value = 0;
    for (uint32_t index = 0; index < bytes; index++) {
        uint32_t byte = source[swap ? bytes - 1 - index : index];
        value |= byte << (8 * index);
    }
    return value;
}

// One component of a type that is not packed, as a byte (an index keeps its low 8 bits).
uint8_t ReadComponent(const uint8_t *source, GLenum type, bool swap, bool index)
{
    uint32_t raw = ReadInteger(source, ComponentBytes(type), swap);
    switch (type) {
    case GL_UNSIGNED_BYTE:
        return static_cast<uint8_t>(raw);
    case GL_BYTE: {
        auto value = static_cast<int8_t>(raw);
        return index ? static_cast<uint8_t>(value) : ScaleToByte(static_cast<uint32_t>(std::max<int>(value, 0)), 127);
    }
    case GL_UNSIGNED_SHORT:
        return index ? static_cast<uint8_t>(raw) : ScaleToByte(raw, 0xFFFF);
    case GL_SHORT: {
        auto value = static_cast<int16_t>(raw);
        return index ? static_cast<uint8_t>(value) : ScaleToByte(static_cast<uint32_t>(std::max<int>(value, 0)), 0x7FFF);
    }
    case GL_UNSIGNED_INT:
        return index ? static_cast<uint8_t>(raw) : static_cast<uint8_t>((static_cast<uint64_t>(raw) * 255u + 0x7FFFFFFFu) / 0xFFFFFFFFu);
    case GL_INT: {
        auto value = static_cast<int32_t>(raw);
        if (index)
            return static_cast<uint8_t>(value);
        return static_cast<uint8_t>((static_cast<uint64_t>(std::max(value, 0)) * 255u + 0x3FFFFFFFu) / 0x7FFFFFFFu);
    }
    default: {
        float value;
        std::memcpy(&value, &raw, sizeof(value));
        return index ? static_cast<uint8_t>(static_cast<int>(value)) : FloatToByte(value);
    }
    }
}

// Components in a format's order as red, green, blue, alpha.
void ComponentsToRgba(GLenum format, const uint8_t *components, uint8_t *rgba)
{
    switch (format) {
    case GL_RGBA:
        std::memcpy(rgba, components, 4);
        return;
    case GL_BGRA:
        rgba[0] = components[2];
        rgba[1] = components[1];
        rgba[2] = components[0];
        rgba[3] = components[3];
        return;
    case GL_RGB:
        rgba[0] = components[0];
        rgba[1] = components[1];
        rgba[2] = components[2];
        rgba[3] = 255;
        return;
    case GL_BGR:
        rgba[0] = components[2];
        rgba[1] = components[1];
        rgba[2] = components[0];
        rgba[3] = 255;
        return;
    case GL_LUMINANCE:
        rgba[0] = rgba[1] = rgba[2] = components[0];
        rgba[3] = 255;
        return;
    case GL_LUMINANCE_ALPHA:
        rgba[0] = rgba[1] = rgba[2] = components[0];
        rgba[3] = components[1];
        return;
    case GL_RED:
        rgba[0] = components[0];
        rgba[1] = rgba[2] = 0;
        rgba[3] = 255;
        return;
    case GL_GREEN:
        rgba[0] = rgba[2] = 0;
        rgba[1] = components[0];
        rgba[3] = 255;
        return;
    case GL_BLUE:
        rgba[0] = rgba[1] = 0;
        rgba[2] = components[0];
        rgba[3] = 255;
        return;
    case GL_ALPHA:
        rgba[0] = rgba[1] = rgba[2] = 0;
        rgba[3] = components[0];
        return;
    default:
        // GL_COLOR_INDEX: the index in every channel.
        rgba[0] = rgba[1] = rgba[2] = rgba[3] = components[0];
        return;
    }
}

// --- Texels

// A byte as a channel of bits bits, rounded.
uint32_t ToBits(uint8_t value, uint32_t bits)
{
    uint32_t maximum = (1u << bits) - 1;
    return (value * maximum + 127u) / 255u;
}

uint8_t FromBits(uint32_t value, uint32_t bits)
{
    return ScaleToByte(value, (1u << bits) - 1);
}

void Store16(uint8_t *texel, uint32_t value)
{
    texel[0] = static_cast<uint8_t>(value);
    texel[1] = static_cast<uint8_t>(value >> 8);
}

uint32_t Load16(const uint8_t *texel)
{
    return texel[0] | (static_cast<uint32_t>(texel[1]) << 8);
}

}  // namespace

// --- Internal formats

std::optional<InternalFormat> FindInternalFormat(GLenum internalFormat, GLenum userFormat, GLenum userType, bool compressedUpload)
{
    switch (internalFormat) {
    case GL_COMPRESSED_RGB_S3TC_DXT1_EXT:
        return compressedUpload ? InternalFormat{BaseFormat::RGB, Storage::DXT1, true} : InternalFormat{BaseFormat::RGB, EightBitStorage(userFormat), false};
    case GL_COMPRESSED_RGBA_S3TC_DXT1_EXT:
        return compressedUpload ? InternalFormat{BaseFormat::RGBA, Storage::DXT1, true} : InternalFormat{BaseFormat::RGBA, EightBitStorage(userFormat), false};
    case GL_COMPRESSED_RGBA_S3TC_DXT3_EXT:
        return compressedUpload ? InternalFormat{BaseFormat::RGBA, Storage::DXT3, true} : InternalFormat{BaseFormat::RGBA, EightBitStorage(userFormat), false};
    case GL_COMPRESSED_RGBA_S3TC_DXT5_EXT:
        return compressedUpload ? InternalFormat{BaseFormat::RGBA, Storage::DXT5, true} : InternalFormat{BaseFormat::RGBA, EightBitStorage(userFormat), false};
    default:
        break;
    }
    // Only the S3TC formats come compressed.
    if (compressedUpload)
        return std::nullopt;
    // NV_texture_shader's signed, HILO and texture offset formats (shader_formats.cpp), ARB_depth_texture's
    // (depth_formats.cpp).
    if (std::optional<InternalFormat> shaderFormat = FindShaderInternalFormat(internalFormat))
        return shaderFormat;
    if (std::optional<InternalFormat> depthFormat = FindDepthInternalFormat(internalFormat))
        return depthFormat;
    if (IsAnyOf(internalFormat, {GL_ALPHA, GL_ALPHA4, GL_ALPHA8, GL_ALPHA12, GL_ALPHA16, GL_COMPRESSED_ALPHA}))
        return InternalFormat{BaseFormat::ALPHA, Storage::A8, false};
    if (IsAnyOf(internalFormat, {1, GL_LUMINANCE, GL_LUMINANCE4, GL_LUMINANCE8, GL_LUMINANCE12, GL_LUMINANCE16, GL_COMPRESSED_LUMINANCE}))
        return InternalFormat{BaseFormat::LUMINANCE, Storage::L8, false};
    if (IsAnyOf(internalFormat, {2, GL_LUMINANCE_ALPHA, GL_LUMINANCE4_ALPHA4, GL_LUMINANCE6_ALPHA2, GL_LUMINANCE8_ALPHA8, GL_LUMINANCE12_ALPHA4,
                                 GL_LUMINANCE12_ALPHA12, GL_LUMINANCE16_ALPHA16, GL_COMPRESSED_LUMINANCE_ALPHA}))
        return InternalFormat{BaseFormat::LUMINANCE_ALPHA, Storage::L8A8, false};
    if (IsAnyOf(internalFormat, {GL_INTENSITY, GL_INTENSITY4, GL_INTENSITY8, GL_INTENSITY12, GL_INTENSITY16, GL_COMPRESSED_INTENSITY}))
        return InternalFormat{BaseFormat::INTENSITY, Storage::I8, false};
    if (IsAnyOf(internalFormat, {GL_RGB4, GL_RGB5, GL_R3_G3_B2}))
        return InternalFormat{BaseFormat::RGB, Storage::R5G6B5, false};
    if (IsAnyOf(internalFormat, {3, GL_RGB, GL_RGB8, GL_RGB10, GL_RGB12, GL_RGB16, GL_COMPRESSED_RGB})) {
        bool packed565 = userFormat == GL_RGB && userType == GL_UNSIGNED_SHORT_5_6_5;
        return InternalFormat{BaseFormat::RGB, packed565 ? Storage::R5G6B5 : EightBitStorage(userFormat), false};
    }
    if (IsAnyOf(internalFormat, {GL_RGBA2, GL_RGBA4}))
        return InternalFormat{BaseFormat::RGBA, Storage::A4R4G4B4, false};
    if (internalFormat == GL_RGB5_A1)
        return InternalFormat{BaseFormat::RGBA, Storage::A1R5G5B5, false};
    if (IsAnyOf(internalFormat, {4, GL_RGBA, GL_RGBA8, GL_RGB10_A2, GL_RGBA12, GL_RGBA16, GL_COMPRESSED_RGBA}))
        return InternalFormat{BaseFormat::RGBA, EightBitStorage(userFormat), false};
    // Paletted textures sample the palette's colours (stored with alpha, 1 when the palette has none).
    if (IsAnyOf(internalFormat,
                {GL_COLOR_INDEX1_EXT, GL_COLOR_INDEX2_EXT, GL_COLOR_INDEX4_EXT, GL_COLOR_INDEX8_EXT, GL_COLOR_INDEX12_EXT, GL_COLOR_INDEX16_EXT}))
        return InternalFormat{BaseFormat::RGBA, Storage::INDEX8, false};
    return std::nullopt;
}

uint32_t BytesPerTexel(Storage storage)
{
    switch (storage) {
    case Storage::BGRA8:
    case Storage::RGBA8:
    case Storage::SIGNED_BGRA8:
    case Storage::SIGNED_RGB_BGRA8:
    case Storage::DSDT8_MAG8:
    case Storage::DSDT8_MAG8_INTENSITY8:
    case Storage::HILO16:
    case Storage::SIGNED_HILO16:
    case Storage::DEPTH24_STENCIL8:
        return 4;
    case Storage::DEPTH16:
    case Storage::R5G6B5:
    case Storage::A1R5G5B5:
    case Storage::A4R4G4B4:
    case Storage::L8A8:
    case Storage::DSDT8:
        return 2;
    case Storage::L8:
    case Storage::A8:
    case Storage::I8:
    case Storage::INDEX8:
        return 1;
    default:
        return 0;
    }
}

uint32_t BytesPerBlock(Storage storage)
{
    switch (storage) {
    case Storage::DXT1:
        return 8;
    case Storage::DXT3:
    case Storage::DXT5:
        return 16;
    default:
        return 0;
    }
}

bool IsCompressed(Storage storage)
{
    return BytesPerBlock(storage) != 0;
}

std::optional<gpu::TextureFormat> HardwareFormat(Storage storage, bool swizzled)
{
    using gpu::TextureFormat;
    switch (storage) {
    case Storage::BGRA8:
        return swizzled ? TextureFormat::A8R8G8B8_SWIZZLED : TextureFormat::A8R8G8B8;
    case Storage::RGBA8:
        return swizzled ? TextureFormat::A8B8G8R8_SWIZZLED : TextureFormat::A8B8G8R8;
    case Storage::R5G6B5:
        return swizzled ? TextureFormat::R5G6B5_SWIZZLED : TextureFormat::R5G6B5;
    case Storage::A1R5G5B5:
        return swizzled ? TextureFormat::A1R5G5B5_SWIZZLED : TextureFormat::A1R5G5B5;
    case Storage::A4R4G4B4:
        return swizzled ? TextureFormat::A4R4G4B4_SWIZZLED : TextureFormat::A4R4G4B4;
    case Storage::L8:
        return swizzled ? TextureFormat::Y8_SWIZZLED : TextureFormat::Y8;
    case Storage::A8:
        return swizzled ? TextureFormat::A8_SWIZZLED : TextureFormat::A8;
    case Storage::I8:
        return swizzled ? TextureFormat::AY8_SWIZZLED : TextureFormat::AY8;
    case Storage::L8A8:
        return swizzled ? TextureFormat::A8Y8_SWIZZLED : TextureFormat::A8Y8;
    case Storage::INDEX8:
        return swizzled ? std::optional(TextureFormat::I8_A8R8G8B8_SWIZZLED) : std::nullopt;
    case Storage::DXT1:
        return TextureFormat::DXT1;
    case Storage::DXT3:
        return TextureFormat::DXT3;
    case Storage::DXT5:
        return TextureFormat::DXT5;
    case Storage::SIGNED_BGRA8:
    case Storage::SIGNED_RGB_BGRA8:
    case Storage::DSDT8_MAG8_INTENSITY8:
        return swizzled ? TextureFormat::A8R8G8B8_SWIZZLED : TextureFormat::A8R8G8B8;
    case Storage::DSDT8_MAG8:
        return swizzled ? TextureFormat::X8R8G8B8_SWIZZLED : TextureFormat::X8R8G8B8;
    case Storage::DSDT8:
        return swizzled ? TextureFormat::G8B8_SWIZZLED : TextureFormat::G8B8;
    case Storage::HILO16:
    case Storage::SIGNED_HILO16:
        return swizzled ? TextureFormat::YB16YA16_SWIZZLED : TextureFormat::YB16YA16;
    case Storage::DEPTH16:
    case Storage::DEPTH24_STENCIL8:
        return DepthHardwareFormat(storage, swizzled, true);
    }
    return std::nullopt;
}

ChannelSizes ChannelSizesOf(Storage storage, BaseFormat base)
{
    ChannelSizes sizes{0, 0, 0, 0, 0, 0};
    int red = 8;
    int green = 8;
    int blue = 8;
    int alpha = 8;
    switch (storage) {
    case Storage::R5G6B5:
    case Storage::DXT1:
        red = 5;
        green = 6;
        blue = 5;
        alpha = storage == Storage::DXT1 ? 1 : 0;
        break;
    case Storage::DXT3:
    case Storage::DXT5:
        red = 5;
        green = 6;
        blue = 5;
        break;
    case Storage::A1R5G5B5:
        red = green = blue = 5;
        alpha = 1;
        break;
    case Storage::A4R4G4B4:
        red = green = blue = alpha = 4;
        break;
    default:
        break;
    }
    switch (base) {
    case BaseFormat::ALPHA:
        sizes.alpha = 8;
        break;
    case BaseFormat::LUMINANCE:
        sizes.luminance = 8;
        break;
    case BaseFormat::LUMINANCE_ALPHA:
        sizes.luminance = 8;
        sizes.alpha = 8;
        break;
    case BaseFormat::INTENSITY:
        sizes.intensity = 8;
        break;
    case BaseFormat::RGB:
        sizes.red = red;
        sizes.green = green;
        sizes.blue = blue;
        break;
    case BaseFormat::RGBA:
        sizes.red = red;
        sizes.green = green;
        sizes.blue = blue;
        sizes.alpha = alpha;
        break;
    default:
        // HILO and the texture offset groups have no colour channels.
        break;
    }
    return sizes;
}

// --- Pixels in client memory

bool IsValidPixelFormat(GLenum format, GLenum type)
{
    if (IsDepthPixelFormat(format))
        return IsValidDepthPixelFormat(format, type);
    bool validFormat = IsAnyOf(format, {GL_COLOR_INDEX, GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA, GL_RGB, GL_BGR, GL_RGBA, GL_BGRA, GL_LUMINANCE,
                                        GL_LUMINANCE_ALPHA});
    // NV_texture_shader's HILO and texture offset pixels come in the plain types only.
    bool shaderFormat = IsAnyOf(format, {GL_HILO_NV, GL_DSDT_NV, GL_DSDT_MAG_NV, GL_DSDT_MAG_VIB_NV});
    if (!validFormat && !shaderFormat)
        return false;
    if (IsAnyOf(type, {GL_UNSIGNED_BYTE, GL_BYTE, GL_UNSIGNED_SHORT, GL_SHORT, GL_UNSIGNED_INT, GL_INT, GL_FLOAT}))
        return true;
    if (shaderFormat)
        return false;
    std::optional<PackedLayout> packed = PackedLayoutOf(type);
    if (!packed)
        return false;
    // A packed type has the format's number of components.
    return packed->components == 3 ? format == GL_RGB || format == GL_BGR : format == GL_RGBA || format == GL_BGRA;
}

uint32_t PixelBytes(GLenum format, GLenum type)
{
    if (std::optional<PackedLayout> packed = PackedLayoutOf(type))
        return packed->bytes;
    return ComponentCount(format) * ComponentBytes(type);
}

PixelLayout LayoutOf(const PixelStore &store, const void *pixels, GLsizei width, GLsizei height, GLenum format, GLenum type)
{
    uint32_t pixelBytes = PixelBytes(format, type);
    size_t rowPixels = static_cast<size_t>(store.rowLength > 0 ? store.rowLength : width);
    auto alignment = static_cast<size_t>(std::max(store.alignment, 1));
    size_t rowBytes = (rowPixels * pixelBytes + alignment - 1) / alignment * alignment;
    size_t imageRows = static_cast<size_t>(store.imageHeight > 0 ? store.imageHeight : height);
    size_t imageBytes = rowBytes * imageRows;
    size_t skip = static_cast<size_t>(store.skipImages) * imageBytes + static_cast<size_t>(store.skipRows) * rowBytes
                  + static_cast<size_t>(store.skipPixels) * pixelBytes;
    return PixelLayout{static_cast<const uint8_t *>(pixels) + skip, rowBytes, imageBytes, pixelBytes};
}

size_t ImageBytes(const PixelStore &store, GLsizei width, GLsizei height, GLsizei depth, GLenum format, GLenum type)
{
    if (width <= 0 || height <= 0 || depth <= 0)
        return 0;
    PixelLayout layout = LayoutOf(store, nullptr, width, height, format, type);
    auto skip = reinterpret_cast<uintptr_t>(layout.pixels);
    return skip + static_cast<size_t>(depth - 1) * layout.imageBytes + static_cast<size_t>(height - 1) * layout.rowBytes
           + static_cast<size_t>(width) * layout.pixelBytes;
}

void UnpackRow(const uint8_t *source, GLenum format, GLenum type, bool swapBytes, uint32_t count, uint8_t *rgba)
{
    if (format == GL_RGBA && type == GL_UNSIGNED_BYTE) {
        std::memcpy(rgba, source, static_cast<size_t>(count) * 4);
        return;
    }
    uint8_t components[4] = {0, 0, 0, 0};
    if (std::optional<PackedLayout> packed = PackedLayoutOf(type)) {
        for (uint32_t pixel = 0; pixel < count; pixel++) {
            uint32_t value = ReadInteger(source + static_cast<size_t>(pixel) * packed->bytes, packed->bytes, swapBytes);
            for (uint32_t component = 0; component < packed->components; component++) {
                uint32_t bits = packed->bits[component];
                components[component] = FromBits((value >> packed->shift[component]) & ((1u << bits) - 1), bits);
            }
            ComponentsToRgba(format, components, rgba + static_cast<size_t>(pixel) * 4);
        }
        return;
    }
    uint32_t componentCount = ComponentCount(format);
    uint32_t componentBytes = ComponentBytes(type);
    bool index = format == GL_COLOR_INDEX;
    for (uint32_t pixel = 0; pixel < count; pixel++) {
        const uint8_t *from = source + static_cast<size_t>(pixel) * componentCount * componentBytes;
        for (uint32_t component = 0; component < componentCount; component++)
            components[component] = ReadComponent(from + component * componentBytes, type, swapBytes, index);
        ComponentsToRgba(format, components, rgba + static_cast<size_t>(pixel) * 4);
    }
}

bool IsStorageLayout(GLenum format, GLenum type, Storage storage)
{
    bool bytes = type == GL_UNSIGNED_BYTE;
    switch (storage) {
    case Storage::RGBA8:
        return format == GL_RGBA && (bytes || type == GL_UNSIGNED_INT_8_8_8_8_REV);
    case Storage::BGRA8:
        return format == GL_BGRA && (bytes || type == GL_UNSIGNED_INT_8_8_8_8_REV);
    case Storage::R5G6B5:
        return format == GL_RGB && type == GL_UNSIGNED_SHORT_5_6_5;
    case Storage::A1R5G5B5:
        return format == GL_BGRA && type == GL_UNSIGNED_SHORT_1_5_5_5_REV;
    case Storage::A4R4G4B4:
        return format == GL_BGRA && type == GL_UNSIGNED_SHORT_4_4_4_4_REV;
    case Storage::L8:
    case Storage::I8:
        return (format == GL_LUMINANCE || format == GL_RED) && bytes;
    case Storage::A8:
        return format == GL_ALPHA && bytes;
    case Storage::L8A8:
        return format == GL_LUMINANCE_ALPHA && bytes;
    case Storage::INDEX8:
        return format == GL_COLOR_INDEX && bytes;
    default:
        return false;
    }
}

// --- Texels

void EncodeTexels(const uint8_t *rgba, uint32_t count, Storage storage, BaseFormat base, uint8_t *texels)
{
    if (IsShaderStorage(storage)) {
        EncodeShaderTexels(rgba, count, storage, base, texels);
        return;
    }
    if (IsDepthStorage(storage)) {
        EncodeDepthTexels(rgba, count, storage, texels);
        return;
    }
    bool opaque = base == BaseFormat::RGB || base == BaseFormat::LUMINANCE;
    uint32_t texelBytes = BytesPerTexel(storage);
    for (uint32_t pixel = 0; pixel < count; pixel++) {
        const uint8_t *from = rgba + static_cast<size_t>(pixel) * 4;
        uint8_t alpha = opaque ? 255 : from[3];
        uint8_t *texel = texels + static_cast<size_t>(pixel) * texelBytes;
        switch (storage) {
        case Storage::BGRA8:
            texel[0] = from[2];
            texel[1] = from[1];
            texel[2] = from[0];
            texel[3] = alpha;
            break;
        case Storage::RGBA8:
            texel[0] = from[0];
            texel[1] = from[1];
            texel[2] = from[2];
            texel[3] = alpha;
            break;
        case Storage::R5G6B5:
            Store16(texel, (ToBits(from[0], 5) << 11) | (ToBits(from[1], 6) << 5) | ToBits(from[2], 5));
            break;
        case Storage::A1R5G5B5:
            Store16(texel, (alpha >= 128 ? 0x8000u : 0u) | (ToBits(from[0], 5) << 10) | (ToBits(from[1], 5) << 5) | ToBits(from[2], 5));
            break;
        case Storage::A4R4G4B4:
            Store16(texel, (ToBits(alpha, 4) << 12) | (ToBits(from[0], 4) << 8) | (ToBits(from[1], 4) << 4) | ToBits(from[2], 4));
            break;
        case Storage::A8:
            texel[0] = alpha;
            break;
        case Storage::L8A8:
            texel[0] = from[0];
            texel[1] = alpha;
            break;
        default:
            // L8, I8 and INDEX8 take red (the luminance, the intensity, or the index).
            texel[0] = from[0];
            break;
        }
    }
}

void DecodeTexels(const uint8_t *texels, uint32_t count, Storage storage, uint8_t *rgba)
{
    if (IsShaderStorage(storage)) {
        DecodeShaderTexels(texels, count, storage, rgba);
        return;
    }
    if (IsDepthStorage(storage)) {
        DecodeDepthTexels(texels, count, storage, rgba);
        return;
    }
    uint32_t texelBytes = BytesPerTexel(storage);
    for (uint32_t pixel = 0; pixel < count; pixel++) {
        const uint8_t *texel = texels + static_cast<size_t>(pixel) * texelBytes;
        uint8_t *to = rgba + static_cast<size_t>(pixel) * 4;
        switch (storage) {
        case Storage::BGRA8:
            to[0] = texel[2];
            to[1] = texel[1];
            to[2] = texel[0];
            to[3] = texel[3];
            break;
        case Storage::RGBA8:
            std::memcpy(to, texel, 4);
            break;
        case Storage::R5G6B5: {
            uint32_t value = Load16(texel);
            to[0] = FromBits(value >> 11, 5);
            to[1] = FromBits((value >> 5) & 0x3F, 6);
            to[2] = FromBits(value & 0x1F, 5);
            to[3] = 255;
            break;
        }
        case Storage::A1R5G5B5: {
            uint32_t value = Load16(texel);
            to[0] = FromBits((value >> 10) & 0x1F, 5);
            to[1] = FromBits((value >> 5) & 0x1F, 5);
            to[2] = FromBits(value & 0x1F, 5);
            to[3] = (value & 0x8000) != 0 ? 255 : 0;
            break;
        }
        case Storage::A4R4G4B4: {
            uint32_t value = Load16(texel);
            to[0] = FromBits((value >> 8) & 0xF, 4);
            to[1] = FromBits((value >> 4) & 0xF, 4);
            to[2] = FromBits(value & 0xF, 4);
            to[3] = FromBits(value >> 12, 4);
            break;
        }
        case Storage::L8:
            to[0] = to[1] = to[2] = texel[0];
            to[3] = 255;
            break;
        case Storage::A8:
            to[0] = to[1] = to[2] = 255;
            to[3] = texel[0];
            break;
        case Storage::L8A8:
            to[0] = to[1] = to[2] = texel[0];
            to[3] = texel[1];
            break;
        default:
            // I8 and INDEX8: the value in every channel.
            to[0] = to[1] = to[2] = to[3] = texel[0];
            break;
        }
    }
}

bool PackRow(const uint8_t *rgba, uint32_t count, GLenum format, GLenum type, uint8_t *destination)
{
    bool floats = type == GL_FLOAT;
    bool bytes = type == GL_UNSIGNED_BYTE || (type == GL_UNSIGNED_INT_8_8_8_8_REV && (format == GL_RGBA || format == GL_BGRA));
    if (!floats && !bytes)
        return false;
    // Which RGBA channel each component takes (4: the luminance, red).
    int channels[4] = {0, 1, 2, 3};
    uint32_t components = ComponentCount(format);
    switch (format) {
    case GL_RGBA:
    case GL_RGB:
        break;
    case GL_BGRA:
    case GL_BGR:
        channels[0] = 2;
        channels[2] = 0;
        break;
    case GL_RED:
        channels[0] = 0;
        break;
    case GL_GREEN:
        channels[0] = 1;
        break;
    case GL_BLUE:
        channels[0] = 2;
        break;
    case GL_ALPHA:
        channels[0] = 3;
        break;
    case GL_LUMINANCE:
        channels[0] = 0;
        break;
    case GL_LUMINANCE_ALPHA:
        channels[0] = 0;
        channels[1] = 3;
        break;
    default:
        return false;
    }
    for (uint32_t pixel = 0; pixel < count; pixel++) {
        for (uint32_t component = 0; component < components; component++) {
            uint8_t value = rgba[static_cast<size_t>(pixel) * 4 + static_cast<size_t>(channels[component])];
            size_t index = static_cast<size_t>(pixel) * components + component;
            if (floats) {
                float number = static_cast<float>(value) / 255.0f;
                std::memcpy(destination + index * sizeof(float), &number, sizeof(number));
            } else {
                destination[index] = value;
            }
        }
    }
    return true;
}

}  // namespace xodk::graphics::gl
