// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// NV_texture_shader's texture formats (texture/textures.h; the extension's §3.8.1 and tables 3.16 and 3.17) on the
// NV2A's texel formats with the texture filter's per-channel signed flags (NV097_SET_TEXTURE_FILTER_RSIGNED and friends,
// <xodk/graphics/gpu/nv2a_methods.h>):
//   - the signed colour formats are A8R8G8B8, every channel signed (alpha unsigned for GL_SIGNED_RGB_UNSIGNED_ALPHA_NV);
//     a base without alpha stores 1 there, one without colour stores 0;
//   - GL_DSDT_NV is G8B8 with ds in the low byte (read as blue) and dt in the high byte (green), as xemu describes the
//     bump-environment stages reading their input; GL_DSDT_MAG_NV adds the magnitude in red (X8R8G8B8), and
//     GL_DSDT_MAG_INTENSITY_NV the intensity in alpha (A8R8G8B8);
//   - GL_HILO_NV is YB16YA16, lo in the low half and hi in the high half (xemu's HILO dot mapping reads them so).
// Values from client memory convert as GL 1.5 table 2.9 says: unsigned integers to 0 to 1, signed ones to -1 to 1 by
// (2c + 1) / (2^b - 1); signed texels keep 127 (32767) steps per side.

#include "engines/opengl/texture/textures.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace xodk::graphics::gl {

namespace {

// --- Components

// A texel's components as the base format has them: red, green, blue, alpha for colours; hi and lo for HILO; ds, dt,
// magnitude and intensity (or vibrance) for the texture offset groups.
struct Components {
    float values[4];
};

bool IsColorBase(BaseFormat base)
{
    return base != BaseFormat::HILO && base != BaseFormat::DSDT && base != BaseFormat::DSDT_MAG && base != BaseFormat::DSDT_MAG_INTENSITY;
}

uint32_t ComponentsOfFormat(GLenum format)
{
    switch (format) {
    case GL_HILO_NV:
    case GL_DSDT_NV:
    case GL_LUMINANCE_ALPHA:
        return 2;
    case GL_DSDT_MAG_NV:
    case GL_RGB:
    case GL_BGR:
        return 3;
    case GL_DSDT_MAG_VIB_NV:
    case GL_RGBA:
    case GL_BGRA:
        return 4;
    default:
        return 1;
    }
}

uint32_t BytesOfType(GLenum type)
{
    switch (type) {
    case GL_BYTE:
    case GL_UNSIGNED_BYTE:
        return 1;
    case GL_SHORT:
    case GL_UNSIGNED_SHORT:
        return 2;
    default:
        return 4;
    }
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

// One component of a type that is not packed as a value (GL 1.5 table 2.9).
float ReadValue(const uint8_t *source, GLenum type, bool swap)
{
    uint32_t raw = ReadInteger(source, BytesOfType(type), swap);
    switch (type) {
    case GL_UNSIGNED_BYTE:
        return static_cast<float>(raw) / 255.0f;
    case GL_BYTE:
        return (2.0f * static_cast<float>(static_cast<int8_t>(raw)) + 1.0f) / 255.0f;
    case GL_UNSIGNED_SHORT:
        return static_cast<float>(raw) / 65535.0f;
    case GL_SHORT:
        return (2.0f * static_cast<float>(static_cast<int16_t>(raw)) + 1.0f) / 65535.0f;
    case GL_UNSIGNED_INT:
        return static_cast<float>(static_cast<double>(raw) / 4294967295.0);
    case GL_INT:
        return static_cast<float>((2.0 * static_cast<double>(static_cast<int32_t>(raw)) + 1.0) / 4294967295.0);
    default: {
        float value;
        std::memcpy(&value, &raw, sizeof(value));
        return value;
    }
    }
}

// The components of a pixel given in format (its own order) as a colour (red, green, blue, alpha; GL's conversion to
// RGBA, §3.6.4) or, for GL_HILO_NV and the DSDT formats, as the components themselves.
Components FromFormat(GLenum format, const float *given)
{
    switch (format) {
    case GL_RGBA:
        return Components{{given[0], given[1], given[2], given[3]}};
    case GL_BGRA:
        return Components{{given[2], given[1], given[0], given[3]}};
    case GL_RGB:
        return Components{{given[0], given[1], given[2], 1.0f}};
    case GL_BGR:
        return Components{{given[2], given[1], given[0], 1.0f}};
    case GL_LUMINANCE:
        return Components{{given[0], given[0], given[0], 1.0f}};
    case GL_LUMINANCE_ALPHA:
        return Components{{given[0], given[0], given[0], given[1]}};
    case GL_RED:
        return Components{{given[0], 0.0f, 0.0f, 1.0f}};
    case GL_GREEN:
        return Components{{0.0f, given[0], 0.0f, 1.0f}};
    case GL_BLUE:
        return Components{{0.0f, 0.0f, given[0], 1.0f}};
    case GL_ALPHA:
        return Components{{0.0f, 0.0f, 0.0f, given[0]}};
    case GL_HILO_NV:
    case GL_DSDT_NV:
        return Components{{given[0], given[1], 0.0f, 0.0f}};
    case GL_DSDT_MAG_NV:
        return Components{{given[0], given[1], given[2], 0.0f}};
    default:
        // GL_DSDT_MAG_VIB_NV.
        return Components{{given[0], given[1], given[2], given[3]}};
    }
}

// A colour as the base format keeps it (GL 1.5 table 3.15): luminance and intensity take red; no alpha is 1, no colour 0.
Components ToBase(const Components &color, BaseFormat base)
{
    const float *value = color.values;
    switch (base) {
    case BaseFormat::ALPHA:
        return Components{{0.0f, 0.0f, 0.0f, value[3]}};
    case BaseFormat::LUMINANCE:
        return Components{{value[0], value[0], value[0], 1.0f}};
    case BaseFormat::LUMINANCE_ALPHA:
        return Components{{value[0], value[0], value[0], value[3]}};
    case BaseFormat::INTENSITY:
        return Components{{value[0], value[0], value[0], value[0]}};
    case BaseFormat::RGB:
        return Components{{value[0], value[1], value[2], 1.0f}};
    default:
        return color;
    }
}

// --- Texels

int8_t SignedByte(float value)
{
    return static_cast<int8_t>(std::lround(std::clamp(value, -1.0f, 1.0f) * 127.0f));
}

uint8_t UnsignedByte(float value)
{
    return static_cast<uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
}

float FromSignedByte(uint8_t byte)
{
    return std::max(static_cast<float>(static_cast<int8_t>(byte)) / 127.0f, -1.0f);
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

void Encode(const Components &components, Storage storage, uint8_t *texel)
{
    const float *value = components.values;
    switch (storage) {
    case Storage::SIGNED_BGRA8:
    case Storage::SIGNED_RGB_BGRA8:
        texel[0] = static_cast<uint8_t>(SignedByte(value[2]));
        texel[1] = static_cast<uint8_t>(SignedByte(value[1]));
        texel[2] = static_cast<uint8_t>(SignedByte(value[0]));
        texel[3] = storage == Storage::SIGNED_BGRA8 ? static_cast<uint8_t>(SignedByte(value[3])) : UnsignedByte(value[3]);
        break;
    case Storage::DSDT8:
        texel[0] = static_cast<uint8_t>(SignedByte(value[0]));
        texel[1] = static_cast<uint8_t>(SignedByte(value[1]));
        break;
    case Storage::DSDT8_MAG8:
    case Storage::DSDT8_MAG8_INTENSITY8:
        texel[0] = static_cast<uint8_t>(SignedByte(value[0]));
        texel[1] = static_cast<uint8_t>(SignedByte(value[1]));
        texel[2] = UnsignedByte(value[2]);
        texel[3] = storage == Storage::DSDT8_MAG8 ? 255 : UnsignedByte(value[3]);
        break;
    case Storage::HILO16:
        Store16(texel, static_cast<uint32_t>(std::lround(std::clamp(value[1], 0.0f, 1.0f) * 65535.0f)));
        Store16(texel + 2, static_cast<uint32_t>(std::lround(std::clamp(value[0], 0.0f, 1.0f) * 65535.0f)));
        break;
    default:
        // SIGNED_HILO16.
        Store16(texel, static_cast<uint32_t>(static_cast<int32_t>(std::lround(std::clamp(value[1], -1.0f, 1.0f) * 32767.0f))) & 0xFFFF);
        Store16(texel + 2, static_cast<uint32_t>(static_cast<int32_t>(std::lround(std::clamp(value[0], -1.0f, 1.0f) * 32767.0f))) & 0xFFFF);
        break;
    }
}

Components Decode(const uint8_t *texel, Storage storage)
{
    switch (storage) {
    case Storage::SIGNED_BGRA8:
    case Storage::SIGNED_RGB_BGRA8: {
        float alpha = storage == Storage::SIGNED_BGRA8 ? FromSignedByte(texel[3]) : static_cast<float>(texel[3]) / 255.0f;
        return Components{{FromSignedByte(texel[2]), FromSignedByte(texel[1]), FromSignedByte(texel[0]), alpha}};
    }
    case Storage::DSDT8:
        return Components{{FromSignedByte(texel[0]), FromSignedByte(texel[1]), 0.0f, 0.0f}};
    case Storage::DSDT8_MAG8:
    case Storage::DSDT8_MAG8_INTENSITY8: {
        float fourth = storage == Storage::DSDT8_MAG8 ? 0.0f : static_cast<float>(texel[3]) / 255.0f;
        return Components{{FromSignedByte(texel[0]), FromSignedByte(texel[1]), static_cast<float>(texel[2]) / 255.0f, fourth}};
    }
    case Storage::HILO16:
        return Components{{static_cast<float>(Load16(texel + 2)) / 65535.0f, static_cast<float>(Load16(texel)) / 65535.0f, 0.0f, 0.0f}};
    default: {
        auto hi = static_cast<int16_t>(Load16(texel + 2));
        auto lo = static_cast<int16_t>(Load16(texel));
        return Components{{std::max(static_cast<float>(hi) / 32767.0f, -1.0f), std::max(static_cast<float>(lo) / 32767.0f, -1.0f), 0.0f, 0.0f}};
    }
    }
}

}  // namespace

// --- Internal formats

std::optional<InternalFormat> FindShaderInternalFormat(GLenum internalFormat)
{
    switch (internalFormat) {
    case GL_SIGNED_RGBA_NV:
    case GL_SIGNED_RGBA8_NV:
        return InternalFormat{BaseFormat::RGBA, Storage::SIGNED_BGRA8, false};
    case GL_SIGNED_RGB_NV:
    case GL_SIGNED_RGB8_NV:
        return InternalFormat{BaseFormat::RGB, Storage::SIGNED_BGRA8, false};
    case GL_SIGNED_LUMINANCE_NV:
    case GL_SIGNED_LUMINANCE8_NV:
        return InternalFormat{BaseFormat::LUMINANCE, Storage::SIGNED_BGRA8, false};
    case GL_SIGNED_LUMINANCE_ALPHA_NV:
    case GL_SIGNED_LUMINANCE8_ALPHA8_NV:
        return InternalFormat{BaseFormat::LUMINANCE_ALPHA, Storage::SIGNED_BGRA8, false};
    case GL_SIGNED_ALPHA_NV:
    case GL_SIGNED_ALPHA8_NV:
        return InternalFormat{BaseFormat::ALPHA, Storage::SIGNED_BGRA8, false};
    case GL_SIGNED_INTENSITY_NV:
    case GL_SIGNED_INTENSITY8_NV:
        return InternalFormat{BaseFormat::INTENSITY, Storage::SIGNED_BGRA8, false};
    case GL_SIGNED_RGB_UNSIGNED_ALPHA_NV:
    case GL_SIGNED_RGB8_UNSIGNED_ALPHA8_NV:
        return InternalFormat{BaseFormat::RGBA, Storage::SIGNED_RGB_BGRA8, false};
    case GL_HILO_NV:
    case GL_HILO16_NV:
        return InternalFormat{BaseFormat::HILO, Storage::HILO16, false};
    case GL_SIGNED_HILO_NV:
    case GL_SIGNED_HILO16_NV:
        return InternalFormat{BaseFormat::HILO, Storage::SIGNED_HILO16, false};
    case GL_DSDT_NV:
    case GL_DSDT8_NV:
        return InternalFormat{BaseFormat::DSDT, Storage::DSDT8, false};
    case GL_DSDT_MAG_NV:
    case GL_DSDT8_MAG8_NV:
        return InternalFormat{BaseFormat::DSDT_MAG, Storage::DSDT8_MAG8, false};
    case GL_DSDT_MAG_INTENSITY_NV:
    case GL_DSDT8_MAG8_INTENSITY8_NV:
        return InternalFormat{BaseFormat::DSDT_MAG_INTENSITY, Storage::DSDT8_MAG8_INTENSITY8, false};
    default:
        return std::nullopt;
    }
}

bool IsShaderStorage(Storage storage)
{
    switch (storage) {
    case Storage::SIGNED_BGRA8:
    case Storage::SIGNED_RGB_BGRA8:
    case Storage::DSDT8:
    case Storage::DSDT8_MAG8:
    case Storage::DSDT8_MAG8_INTENSITY8:
    case Storage::HILO16:
    case Storage::SIGNED_HILO16:
        return true;
    default:
        return false;
    }
}

SignedChannels SignedChannelsOf(Storage storage)
{
    switch (storage) {
    case Storage::SIGNED_BGRA8:
    case Storage::SIGNED_HILO16:
        return SignedChannels{true, true, true, true};
    case Storage::SIGNED_RGB_BGRA8:
        return SignedChannels{true, true, true, false};
    case Storage::DSDT8:
    case Storage::DSDT8_MAG8:
    case Storage::DSDT8_MAG8_INTENSITY8:
        // ds in blue, dt in green.
        return SignedChannels{false, true, true, false};
    default:
        return SignedChannels{false, false, false, false};
    }
}

bool PixelFormatFitsBase(GLenum format, BaseFormat base)
{
    // ARB_depth_texture: depth textures take depth pixels only, and only they do.
    if ((base == BaseFormat::DEPTH) != IsDepthPixelFormat(format))
        return false;
    bool hiloFormat = format == GL_HILO_NV;
    bool offsetFormat = format == GL_DSDT_NV || format == GL_DSDT_MAG_NV || format == GL_DSDT_MAG_VIB_NV;
    if (base == BaseFormat::HILO)
        return hiloFormat;
    if (base == BaseFormat::DSDT)
        return format == GL_DSDT_NV;
    if (base == BaseFormat::DSDT_MAG)
        return format == GL_DSDT_MAG_NV;
    if (base == BaseFormat::DSDT_MAG_INTENSITY)
        return format == GL_DSDT_MAG_VIB_NV;
    return !hiloFormat && !offsetFormat;
}

ShaderResultType ShaderResultTypeOf(Storage storage)
{
    switch (storage) {
    case Storage::SIGNED_BGRA8:
        return ShaderResultType::SIGNED_RGBA;
    case Storage::SIGNED_RGB_BGRA8:
        return ShaderResultType::MIXED_RGBA;
    case Storage::HILO16:
        return ShaderResultType::UNSIGNED_HILO;
    case Storage::SIGNED_HILO16:
        return ShaderResultType::SIGNED_HILO;
    case Storage::DSDT8:
        return ShaderResultType::DSDT;
    case Storage::DSDT8_MAG8:
        return ShaderResultType::DSDT_MAG;
    case Storage::DSDT8_MAG8_INTENSITY8:
        return ShaderResultType::DSDT_MAG_INTENSITY;
    default:
        return ShaderResultType::UNSIGNED_RGBA;
    }
}

// --- Conversions

void ConvertShaderRow(const uint8_t *source, GLenum format, GLenum type, bool swapBytes, uint32_t count, Storage storage, BaseFormat base,
                      uint8_t *texels)
{
    uint32_t texelBytes = BytesPerTexel(storage);
    bool signedType = type == GL_BYTE || type == GL_SHORT || type == GL_INT || type == GL_FLOAT;
    if (!signedType && IsColorBase(base)) {
        // Unsigned and packed colours read as GL's colour conversion does (0 to 1).
        std::vector<uint8_t> rgba(size_t{count} * 4);
        UnpackRow(source, format, type, swapBytes, count, rgba.data());
        EncodeShaderTexels(rgba.data(), count, storage, base, texels);
        return;
    }
    uint32_t components = ComponentsOfFormat(format);
    uint32_t componentBytes = BytesOfType(type);
    for (uint32_t pixel = 0; pixel < count; pixel++) {
        const uint8_t *from = source + size_t{pixel} * components * componentBytes;
        float given[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        for (uint32_t component = 0; component < components; component++)
            given[component] = ReadValue(from + component * componentBytes, type, swapBytes);
        Components value = FromFormat(format, given);
        if (IsColorBase(base))
            value = ToBase(value, base);
        Encode(value, storage, texels + size_t{pixel} * texelBytes);
    }
}

void EncodeShaderTexels(const uint8_t *rgba, uint32_t count, Storage storage, BaseFormat base, uint8_t *texels)
{
    uint32_t texelBytes = BytesPerTexel(storage);
    for (uint32_t pixel = 0; pixel < count; pixel++) {
        const uint8_t *from = rgba + size_t{pixel} * 4;
        Components value{{from[0] / 255.0f, from[1] / 255.0f, from[2] / 255.0f, from[3] / 255.0f}};
        if (IsColorBase(base))
            value = ToBase(value, base);
        Encode(value, storage, texels + size_t{pixel} * texelBytes);
    }
}

void DecodeShaderTexels(const uint8_t *texels, uint32_t count, Storage storage, uint8_t *rgba)
{
    uint32_t texelBytes = BytesPerTexel(storage);
    for (uint32_t pixel = 0; pixel < count; pixel++) {
        Components value = Decode(texels + size_t{pixel} * texelBytes, storage);
        for (int channel = 0; channel < 4; channel++)
            rgba[size_t{pixel} * 4 + static_cast<size_t>(channel)] = UnsignedByte(value.values[channel]);
    }
}

std::vector<uint8_t> DownsampleShaderTexels(const std::vector<uint8_t> &texels, uint32_t width, uint32_t height, uint32_t depth, Storage storage)
{
    uint32_t texelBytes = BytesPerTexel(storage);
    uint32_t nextWidth = std::max(width / 2, 1u);
    uint32_t nextHeight = std::max(height / 2, 1u);
    uint32_t nextDepth = std::max(depth / 2, 1u);
    uint32_t stepX = width > 1 ? 2 : 1;
    uint32_t stepY = height > 1 ? 2 : 1;
    uint32_t stepZ = depth > 1 ? 2 : 1;
    uint32_t samples = stepX * stepY * stepZ;
    std::vector<uint8_t> next(size_t{nextWidth} * nextHeight * nextDepth * texelBytes);
    for (uint32_t z = 0; z < nextDepth; z++) {
        for (uint32_t y = 0; y < nextHeight; y++) {
            for (uint32_t x = 0; x < nextWidth; x++) {
                Components sum{{0.0f, 0.0f, 0.0f, 0.0f}};
                for (uint32_t sample = 0; sample < samples; sample++) {
                    uint32_t sx = x * stepX + sample % stepX;
                    uint32_t sy = y * stepY + (sample / stepX) % stepY;
                    uint32_t sz = z * stepZ + sample / (stepX * stepY);
                    Components value = Decode(texels.data() + ((size_t{sz} * height + sy) * width + sx) * texelBytes, storage);
                    for (int channel = 0; channel < 4; channel++)
                        sum.values[channel] += value.values[channel];
                }
                for (float &channel : sum.values)
                    channel /= static_cast<float>(samples);
                Encode(sum, storage, next.data() + ((size_t{z} * nextHeight + y) * nextWidth + x) * texelBytes);
            }
        }
    }
    return next;
}

}  // namespace xodk::graphics::gl
