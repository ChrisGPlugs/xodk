// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The texture cache (texture_cache.hpp). The file:
//     header      magic "NATX", the version (the generator's build), the number of entries, the table's offset
//     entries     each a description, the GL name it had when made, the data's size, the texels
//     table       per Textures member (TextureMembers' order) its entry's number or -1; the finale's letter spans; the
//                 texture bytes
// written through SDL's I/O streams.

#include "texture_cache.hpp"

#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <xodk.hpp>
#include <string>
#include <vector>

#include "loading.hpp"

namespace neon_alley {

namespace {

constexpr uint32_t MAGIC = 0x58544E41;  // "ANTX" read as a little-endian number: "NATX" in the file
constexpr size_t VERSION_BYTES = 32;

struct Header {
    uint32_t magic;
    char version[VERSION_BYTES];
    uint32_t entries;
    uint64_t tableOffset;
};

struct EntryHeader {
    uint32_t target;
    int32_t internalFormat;
    uint32_t format;
    uint32_t type;
    int32_t width;
    int32_t height;
    uint32_t mipmapped;
    uint32_t repeat;
    uint32_t name;
    uint64_t size;
};

// --- The members

constexpr int MEMBERS = 20;

// Textures' GL texture members, in the table's order.
std::array<GLuint *, MEMBERS> TextureMembers(Textures &textures)
{
    return {&textures.cobbleDiffuse,        &textures.cobbleNormal,    &textures.rippleOffsets,   &textures.wallDiffuse,
            &textures.wallNormal,           &textures.grimeDiffuse,    &textures.grimeNormal,     &textures.backingDiffuse,
            &textures.neonSigns[0],         &textures.normalizationCubeMap, &textures.haloFlare,  &textures.steamPuff,
            &textures.finaleSign,           &textures.neonAtlas,       &textures.bannerPrints[0], &textures.bannerPrints[1],
            &textures.bannerPrints[2],      &textures.rippleRing,      &textures.mistNoise,       &textures.puddleMask};
}

std::string CacheFolder()
{
    char folder[64];
    std::snprintf(folder, sizeof(folder), "E:\\TDATA\\%08x\\", static_cast<unsigned>(xodk::title::GetTitleId()));
    return folder;
}

// --- Recording

// The cache being written: its temporary file and the entries so far; null when not recording.
SDL_IOStream *recording = nullptr;
uint32_t recordedEntries = 0;
// Each entry's GL name, in the order written.
std::vector<GLuint> recordedNames;

void StopRecording()
{
    if (recording != nullptr)
        SDL_CloseIO(recording);
    recording = nullptr;
    recordedEntries = 0;
    recordedNames.clear();
}

bool Write(const void *data, size_t size)
{
    return recording != nullptr && SDL_WriteIO(recording, data, size) == size;
}

// --- Loading

bool Read(SDL_IOStream *file, void *data, size_t size)
{
    return SDL_ReadIO(file, data, size) == size;
}

// Uploads a compressed entry's blocks, level after level (the bound texture's).
void UploadCompressedLevels(const EntryHeader &entry, const std::vector<uint8_t> &blocks)
{
    glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_FALSE);
    int width = entry.width;
    int height = entry.height;
    size_t offset = 0;
    for (int level = 0;; level++) {
        size_t size = CompressedLevelBytes(entry.internalFormat, width, height);
        if (offset + size > blocks.size())
            return;
        glCompressedTexImage2D(GL_TEXTURE_2D, level, static_cast<GLenum>(entry.internalFormat), width, height, 0, static_cast<GLsizei>(size),
                               blocks.data() + offset);
        offset += size;
        if (entry.mipmapped == 0 || (width == 1 && height == 1))
            return;
        width = std::max(width / 2, 1);
        height = std::max(height / 2, 1);
    }
}

// Uploads one entry's texels on the GL thread, as the generator did.
GLuint Upload(const EntryHeader &entry, const std::vector<uint8_t> &texels)
{
    GLuint texture = 0;
    RunOnGraphicsThread([&] {
        glGenTextures(1, &texture);
        GLenum target = entry.target;
        glBindTexture(target, texture);
        GLint wrap = entry.repeat != 0 ? GL_REPEAT : GL_CLAMP_TO_EDGE;
        glTexParameteri(target, GL_TEXTURE_WRAP_S, wrap);
        glTexParameteri(target, GL_TEXTURE_WRAP_T, wrap);
        glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(target, GL_TEXTURE_MIN_FILTER, entry.mipmapped != 0 ? GL_LINEAR_MIPMAP_NEAREST : GL_LINEAR);
        glTexParameteri(target, GL_GENERATE_MIPMAP, entry.mipmapped != 0 ? GL_TRUE : GL_FALSE);
        if (IsCompressedFormat(entry.internalFormat)) {
            UploadCompressedLevels(entry, texels);
            return;
        }
        if (target != GL_TEXTURE_CUBE_MAP) {
            glTexImage2D(GL_TEXTURE_2D, 0, entry.internalFormat, entry.width, entry.height, 0, entry.format, entry.type, texels.data());
            return;
        }
        size_t face = texels.size() / 6;
        for (int index = 0; index < 6; index++) {
            glTexImage2D(static_cast<GLenum>(GL_TEXTURE_CUBE_MAP_POSITIVE_X + index), 0, entry.internalFormat, entry.width, entry.height, 0, entry.format,
                         entry.type, texels.data() + face * static_cast<size_t>(index));
        }
    });
    return texture;
}

bool LoadFrom(SDL_IOStream *file, Textures &textures)
{
    Header header{};
    if (!Read(file, &header, sizeof(header)) || header.magic != MAGIC)
        return false;
    if (std::strncmp(header.version, TextureGeneratorVersion(), VERSION_BYTES - 1) != 0)
        return false;
    // The table first, to know which entry is which member.
    std::array<int32_t, MEMBERS> table{};
    if (SDL_SeekIO(file, static_cast<Sint64>(header.tableOffset), SDL_IO_SEEK_SET) < 0 || !Read(file, table.data(), sizeof(table)) ||
        !Read(file, textures.finaleLetters, sizeof(textures.finaleLetters)))
        return false;
    uint64_t bytes = 0;
    if (!Read(file, &bytes, sizeof(bytes)) || SDL_SeekIO(file, sizeof(header), SDL_IO_SEEK_SET) < 0)
        return false;
    std::vector<GLuint> names(header.entries);
    std::vector<uint8_t> texels;
    for (uint32_t index = 0; index < header.entries; index++) {
        EntryHeader entry{};
        if (!Read(file, &entry, sizeof(entry)) || entry.size > 16u * 1024u * 1024u)
            return false;
        texels.resize(static_cast<size_t>(entry.size));
        if (!Read(file, texels.data(), texels.size()))
            return false;
        names[index] = Upload(entry, texels);
    }
    std::array<GLuint *, MEMBERS> members = TextureMembers(textures);
    for (size_t member = 0; member < MEMBERS; member++) {
        int32_t entry = table[member];
        *members[member] = entry >= 0 && static_cast<uint32_t>(entry) < header.entries ? names[static_cast<size_t>(entry)] : 0;
    }
    textures.bytes = static_cast<size_t>(bytes);
    return true;
}

}  // namespace

bool IsCompressedFormat(GLint internalFormat)
{
    return internalFormat == GL_COMPRESSED_RGB_S3TC_DXT1_EXT || internalFormat == GL_COMPRESSED_RGBA_S3TC_DXT1_EXT ||
           internalFormat == GL_COMPRESSED_RGBA_S3TC_DXT3_EXT || internalFormat == GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
}

size_t CompressedLevelBytes(GLint internalFormat, int width, int height)
{
    bool eightByteBlocks = internalFormat == GL_COMPRESSED_RGB_S3TC_DXT1_EXT || internalFormat == GL_COMPRESSED_RGBA_S3TC_DXT1_EXT;
    size_t blocks = static_cast<size_t>(std::max((width + 3) / 4, 1) * std::max((height + 3) / 4, 1));
    return blocks * (eightByteBlocks ? 8u : 16u);
}

bool LoadTexturesFromCache(Textures &textures)
{
    std::string path = CacheFolder() + "textures.bin";
    SDL_IOStream *file = SDL_IOFromFile(path.c_str(), "rb");
    if (file == nullptr)
        return false;
    textures = {};
    bool loaded = LoadFrom(file, textures);
    SDL_CloseIO(file);
    if (!loaded) {
        std::printf("neon_alley: the texture cache %s is stale or damaged: making the textures\n", path.c_str());
        DestroyTextures(textures);
    }
    return loaded;
}

void StartTextureCache()
{
    StopRecording();
    std::string root = "E:\\TDATA\\";
    std::string folder = CacheFolder();
    // The saves' preparation maps E: when a title unmapped it.
    std::string savesFolder;
    static_cast<void>(xodk::console::saves::PrepareTitleFolder(&savesFolder));
    SDL_CreateDirectory(root.c_str());
    SDL_CreateDirectory(folder.c_str());
    recording = SDL_IOFromFile((folder + "textures.tmp").c_str(), "wb");
    if (recording == nullptr) {
        std::printf("neon_alley: the texture cache cannot be written: %s\n", SDL_GetError());
        return;
    }
    Header header{};
    if (!Write(&header, sizeof(header)))
        StopRecording();
}

void RecordTexture(GLuint texture, const TextureDescription &description, const void *texels, size_t size)
{
    if (recording == nullptr)
        return;
    EntryHeader entry{static_cast<uint32_t>(description.target), description.internalFormat, static_cast<uint32_t>(description.format),
                      static_cast<uint32_t>(description.type),   description.width,          description.height,
                      description.mipmapped ? 1u : 0u,          description.repeat ? 1u : 0u, texture, static_cast<uint64_t>(size)};
    if (!Write(&entry, sizeof(entry)) || !Write(texels, size)) {
        std::printf("neon_alley: the texture cache could not be written (disk full?)\n");
        StopRecording();
        return;
    }
    recordedNames.push_back(texture);
    recordedEntries++;
}

void FinishTextureCache(const Textures &textures)
{
    if (recording == nullptr)
        return;
    Textures copy = textures;
    std::array<GLuint *, MEMBERS> members = TextureMembers(copy);
    std::array<int32_t, MEMBERS> table{};
    for (size_t member = 0; member < MEMBERS; member++) {
        table[member] = -1;
        for (size_t entry = 0; entry < recordedNames.size(); entry++) {
            if (recordedNames[entry] == *members[member])
                table[member] = static_cast<int32_t>(entry);
        }
    }
    Sint64 tableOffset = SDL_TellIO(recording);
    uint64_t bytes = textures.bytes;
    Header header{MAGIC, {}, recordedEntries, static_cast<uint64_t>(tableOffset)};
    std::strncpy(header.version, TextureGeneratorVersion(), VERSION_BYTES - 1);
    bool written = tableOffset >= 0 && Write(table.data(), sizeof(table)) && Write(textures.finaleLetters, sizeof(textures.finaleLetters)) &&
                   Write(&bytes, sizeof(bytes)) && SDL_SeekIO(recording, 0, SDL_IO_SEEK_SET) == 0 && Write(&header, sizeof(header));
    Sint64 size = SDL_GetIOSize(recording);
    StopRecording();
    std::string folder = CacheFolder();
    std::string temporary = folder + "textures.tmp";
    std::string path = folder + "textures.bin";
    SDL_RemovePath(path.c_str());
    if (!written || !SDL_RenamePath(temporary.c_str(), path.c_str())) {
        std::printf("neon_alley: the texture cache could not be written\n");
        SDL_RemovePath(temporary.c_str());
        return;
    }
    std::printf("neon_alley: texture cache written: %s, %.1f MB\n", path.c_str(), static_cast<double>(size) / 1048576.0);
}

}  // namespace neon_alley
