// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The generated textures kept on the hard disk, so only the first run makes them (21 s on a console's 733 MHz CPU,
// 2026-11-27): E:\TDATA\<title ID>\textures.bin holds each texture's level 0 as uploaded (a compressed one's blocks of
// every mipmap level, so a later run neither makes nor compresses it), which Textures member it is,
// the finale sign's letters and the texture bytes, behind a header whose version names the generator's build. A
// missing, short or other-version file is ignored and the textures are made again, then written anew.
//
// While the textures are made, every upload is recorded (RecordTexture) and written into a temporary file at once, so
// nothing is held in memory; FinishTextureCache adds the table and renames it into place.

#pragma once

#include <GL/gl.h>
#include <cstddef>

#include "procedural_textures.hpp"

namespace neon_alley {

// How a texture was made: its target (GL_TEXTURE_2D, or GL_TEXTURE_CUBE_MAP with its six faces one after the other in
// the data), formats (an S3TC internal format: the data is its blocks, level after level), size, and whether it
// repeats and has mipmaps.
struct TextureDescription {
    GLenum target;
    GLint internalFormat;
    GLenum format;
    GLenum type;
    int width;
    int height;
    bool mipmapped;
    bool repeat;
};

// Loads every texture from the cache into textures (on the GL thread through RunOnGraphicsThread); false, with nothing
// left made, when there is no valid cache.
[[nodiscard]] bool LoadTexturesFromCache(Textures &textures);

// Whether internalFormat is one of S3TC's (DXT1, DXT3, DXT5), and the bytes of a level of width x height in it.
[[nodiscard]] bool IsCompressedFormat(GLint internalFormat);
[[nodiscard]] size_t CompressedLevelBytes(GLint internalFormat, int width, int height);

// Starts recording the uploads into a new cache (a failure to write leaves the textures as they are, uncached).
void StartTextureCache();
// Records one upload: the GL texture it made, how, and its texels (size bytes).
void RecordTexture(GLuint texture, const TextureDescription &description, const void *texels, size_t size);
// Ends the recording and puts the cache in place, matching the recorded textures to textures' members.
void FinishTextureCache(const Textures &textures);

}  // namespace neon_alley
