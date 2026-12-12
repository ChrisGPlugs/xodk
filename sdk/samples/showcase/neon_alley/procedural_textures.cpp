// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The alley's textures (procedural_textures.hpp), made from tileable value noise, cellular noise and SDL_ttf's glyphs.
// Height fields become normal maps through a Sobel filter; every 2D texture but the neon signs repeats, and the GL
// generates their mipmaps.

#include "procedural_textures.hpp"

#include "loading.hpp"
#include "signs.hpp"
#include "texture_cache.hpp"

#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_ttf.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <numbers>
#include <xodk.hpp>
#include <vector>

namespace neon_alley {

namespace {

using xodk::math::Vector3;

// --- Images

// RGBA8 texels, row after row from the top (texture coordinate t = 0).
struct Image {
    int width;
    int height;
    std::vector<uint8_t> texels;

    Image(int imageWidth, int imageHeight) : width(imageWidth), height(imageHeight), texels(static_cast<size_t>(imageWidth * imageHeight) * 4) {}

    uint8_t *At(int x, int y)
    {
        return &texels[static_cast<size_t>(y * width + x) * 4];
    }
};

// A square height field, read with its edges wrapping round.
struct HeightField {
    int size;
    std::vector<float> heights;

    explicit HeightField(int fieldSize) : size(fieldSize), heights(static_cast<size_t>(fieldSize * fieldSize)) {}

    float &At(int x, int y)
    {
        return heights[static_cast<size_t>(y * size + x)];
    }

    float Wrapped(int x, int y) const
    {
        int wrappedX = (x % size + size) % size;
        int wrappedY = (y % size + size) % size;
        return heights[static_cast<size_t>(wrappedY * size + wrappedX)];
    }
};

uint8_t ToByte(float value)
{
    return static_cast<uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
}

// A direction of -1 to 1 as a byte of 0 to 255.
uint8_t EncodeSigned(float value)
{
    return ToByte(value * 0.5f + 0.5f);
}

void StoreTexel(Image &image, int x, int y, Vector3 color, float alpha)
{
    uint8_t *texel = image.At(x, y);
    texel[0] = ToByte(color.x);
    texel[1] = ToByte(color.y);
    texel[2] = ToByte(color.z);
    texel[3] = ToByte(alpha);
}

// The tangent-space normal map of a height field: x along s (to the right), y along t (down the rows), z out of the
// surface; strength scales the slopes.
Image MakeNormalMap(const HeightField &field, float strength)
{
    Image image(field.size, field.size);
    for (int y = 0; y < field.size; y++) {
        for (int x = 0; x < field.size; x++) {
            float slopeX = field.Wrapped(x + 1, y - 1) + 2.0f * field.Wrapped(x + 1, y) + field.Wrapped(x + 1, y + 1) - field.Wrapped(x - 1, y - 1) -
                           2.0f * field.Wrapped(x - 1, y) - field.Wrapped(x - 1, y + 1);
            float slopeY = field.Wrapped(x - 1, y + 1) + 2.0f * field.Wrapped(x, y + 1) + field.Wrapped(x + 1, y + 1) - field.Wrapped(x - 1, y - 1) -
                           2.0f * field.Wrapped(x, y - 1) - field.Wrapped(x + 1, y - 1);
            Vector3 normal = xodk::math::Normalize(Vector3{-slopeX * strength, -slopeY * strength, 1.0f});
            uint8_t *texel = image.At(x, y);
            texel[0] = EncodeSigned(normal.x);
            texel[1] = EncodeSigned(normal.y);
            texel[2] = EncodeSigned(normal.z);
            texel[3] = 255;
        }
    }
    return image;
}

// The bytes a texture of width x height RGBA8 texels takes, with its mipmaps when mipmapped.
size_t TextureBytes(int width, int height, bool mipmapped)
{
    size_t bytes = 0;
    for (;;) {
        bytes += static_cast<size_t>(width * height) * 4;
        if (!mipmapped || (width == 1 && height == 1))
            return bytes;
        width = std::max(width / 2, 1);
        height = std::max(height / 2, 1);
    }
}

// How a texture is kept on the GPU: as its texels (A8R8G8B8) or compressed to DXT5 blocks (a byte a texel: a quarter
// of the memory and of the bandwidth to read it).
enum class TextureStorage : uint8_t { TEXELS, DXT5 };

// Reads the bound texture's compressed levels back (the SDK compressed them on upload, and made the mipmaps), level
// after level, for the cache.
std::vector<uint8_t> ReadCompressedLevels(int width, int height, bool mipmapped)
{
    std::vector<uint8_t> blocks;
    for (int level = 0;; level++) {
        size_t size = CompressedLevelBytes(GL_COMPRESSED_RGBA_S3TC_DXT5_EXT, width, height);
        size_t offset = blocks.size();
        blocks.resize(offset + size);
        glGetCompressedTexImage(GL_TEXTURE_2D, level, blocks.data() + offset);
        if (!mipmapped || (width == 1 && height == 1))
            return blocks;
        width = std::max(width / 2, 1);
        height = std::max(height / 2, 1);
    }
}

// A 2D texture of image: repeating (or clamped at its edges), with mipmaps (the nearest level read) or bilinear
// without, kept as storage says. The GL calls run on the GL thread (loading.hpp), so the textures can be made on a
// loading thread.
GLuint UploadTexture(const Image &image, bool mipmapped, bool repeat, size_t &bytes, TextureStorage storage = TextureStorage::TEXELS)
{
    GLuint texture = 0;
    bool compressed = storage == TextureStorage::DXT5;
    GLint internalFormat = compressed ? GL_COMPRESSED_RGBA_S3TC_DXT5_EXT : GL_RGBA8;
    std::vector<uint8_t> blocks;
    RunOnGraphicsThread([&] {
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        GLint wrap = repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        // The nearest mipmap level, not a blend of two: half the texture reads (renderer.cpp's SetMipmapBlending).
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mipmapped ? GL_LINEAR_MIPMAP_NEAREST : GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, mipmapped ? GL_TRUE : GL_FALSE);
        glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, image.width, image.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, image.texels.data());
        if (compressed)
            blocks = ReadCompressedLevels(image.width, image.height, mipmapped);
    });
    TextureDescription description{GL_TEXTURE_2D, internalFormat, GL_RGBA, GL_UNSIGNED_BYTE, image.width, image.height, mipmapped, repeat};
    if (compressed) {
        RecordTexture(texture, description, blocks.data(), blocks.size());
        bytes += blocks.size();
    } else {
        RecordTexture(texture, description, image.texels.data(), image.texels.size());
        bytes += TextureBytes(image.width, image.height, mipmapped);
    }
    return texture;
}

// An alpha-only texture (a byte a texel), mipmapped and repeating, recorded for the cache as UploadTexture's are.
GLuint UploadAlphaTexture(const std::vector<uint8_t> &alphas, int size, size_t &bytes)
{
    GLuint texture = 0;
    RunOnGraphicsThread([&] {
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA8, size, size, 0, GL_ALPHA, GL_UNSIGNED_BYTE, alphas.data());
    });
    RecordTexture(texture, TextureDescription{GL_TEXTURE_2D, GL_ALPHA8, GL_ALPHA, GL_UNSIGNED_BYTE, size, size, true, true}, alphas.data(),
                  alphas.size());
    bytes += TextureBytes(size, size, true) / 4;
    return texture;
}

// --- Noise

uint32_t Hash(int32_t x, int32_t y, uint32_t seed)
{
    uint32_t hash = static_cast<uint32_t>(x) * 0x8DA6B343u ^ static_cast<uint32_t>(y) * 0xD8163841u ^ (seed + 1u) * 0xCB1AB31Fu;
    hash ^= hash >> 13;
    hash *= 0x5BD1E995u;
    hash ^= hash >> 15;
    return hash;
}

// A number from 0 to 1 (not reaching 1) for a lattice point.
float HashUnit(int32_t x, int32_t y, uint32_t seed)
{
    return static_cast<float>(Hash(x, y, seed) & 0xFFFFFFu) / 16777216.0f;
}

int WrapLattice(int value, int period)
{
    return (value % period + period) % period;
}

// Value noise from 0 to 1 at (x, y) in lattice units, repeating every period lattice cells.
float ValueNoise(float x, float y, int period, uint32_t seed)
{
    float cellX = std::floor(x);
    float cellY = std::floor(y);
    int left = WrapLattice(static_cast<int>(cellX), period);
    int top = WrapLattice(static_cast<int>(cellY), period);
    int right = (left + 1) % period;
    int bottom = (top + 1) % period;
    float amountX = SmoothStep(0.0f, 1.0f, x - cellX);
    float amountY = SmoothStep(0.0f, 1.0f, y - cellY);
    float upper = std::lerp(HashUnit(left, top, seed), HashUnit(right, top, seed), amountX);
    float lower = std::lerp(HashUnit(left, bottom, seed), HashUnit(right, bottom, seed), amountX);
    return std::lerp(upper, lower, amountY);
}

// Octaves of value noise from 0 to 1 at (u, v) in texture units (0 to 1 across the texture), its coarsest octave
// period cells across, every octave repeating with the texture.
float FractalNoise(float u, float v, int period, int octaves, uint32_t seed)
{
    float sum = 0.0f;
    float amplitude = 0.5f;
    float total = 0.0f;
    for (int octave = 0; octave < octaves; octave++) {
        int octavePeriod = period << octave;
        float scale = static_cast<float>(octavePeriod);
        sum += amplitude * ValueNoise(u * scale, v * scale, octavePeriod, seed + static_cast<uint32_t>(octave));
        total += amplitude;
        amplitude *= 0.5f;
    }
    return sum / total;
}

// The distances from (u, v) (in cell units) to the nearest and second-nearest feature points of cellular noise with
// cells x cells cells repeating, and the nearest point's cell.
struct CellDistances {
    float nearest;
    float second;
    int cellX;
    int cellY;
};

CellDistances FindCells(float u, float v, int cells, uint32_t seed)
{
    CellDistances result{1e9f, 1e9f, 0, 0};
    int baseX = static_cast<int>(std::floor(u));
    int baseY = static_cast<int>(std::floor(v));
    for (int offsetY = -1; offsetY <= 1; offsetY++) {
        for (int offsetX = -1; offsetX <= 1; offsetX++) {
            int cellX = baseX + offsetX;
            int cellY = baseY + offsetY;
            int wrappedX = WrapLattice(cellX, cells);
            int wrappedY = WrapLattice(cellY, cells);
            float pointX = static_cast<float>(cellX) + 0.2f + 0.6f * HashUnit(wrappedX, wrappedY, seed);
            float pointY = static_cast<float>(cellY) + 0.2f + 0.6f * HashUnit(wrappedX, wrappedY, seed + 1);
            float distance = std::hypot(u - pointX, v - pointY);
            if (distance < result.nearest) {
                result.second = result.nearest;
                result.nearest = distance;
                result.cellX = wrappedX;
                result.cellY = wrappedY;
            } else if (distance < result.second) {
                result.second = distance;
            }
        }
    }
    return result;
}

// --- Cobblestones

constexpr int COBBLE_SIZE = 512;
constexpr int COBBLE_CELLS = 8;
constexpr uint32_t COBBLE_SEED = 11;

void MakeCobbles(Textures &textures)
{
    Image diffuse(COBBLE_SIZE, COBBLE_SIZE);
    HeightField field(COBBLE_SIZE);
    for (int y = 0; y < COBBLE_SIZE; y++) {
        for (int x = 0; x < COBBLE_SIZE; x++) {
            float u = (static_cast<float>(x) + 0.5f) / COBBLE_SIZE;
            float v = (static_cast<float>(y) + 0.5f) / COBBLE_SIZE;
            CellDistances cells = FindCells(u * COBBLE_CELLS, v * COBBLE_CELLS, COBBLE_CELLS, COBBLE_SEED);
            // 0 in the mortar between two stones, 1 on a stone's crown.
            float shape = std::clamp((cells.second - cells.nearest) / 0.35f, 0.0f, 1.0f);
            float crown = 1.0f - (1.0f - shape) * (1.0f - shape);
            float detail = FractalNoise(u, v, 32, 3, COBBLE_SEED + 2);
            float puddle = SmoothStep(0.46f, 0.56f, FractalNoise(u, v, 3, 3, COBBLE_SEED + 3));
            // Water fills the hollows to a level and is flat there.
            float height = crown * 0.85f + detail * 0.15f;
            height = std::lerp(height, std::max(height, 0.62f), puddle);
            field.At(x, y) = height;

            float tone = 0.36f + 0.25f * HashUnit(cells.cellX, cells.cellY, COBBLE_SEED + 4);
            float warmth = HashUnit(cells.cellX, cells.cellY, COBBLE_SEED + 5);
            Vector3 stone = Vector3{tone * (0.92f + 0.2f * warmth), tone * (0.92f + 0.08f * warmth), tone * (1.05f - 0.1f * warmth)};
            stone = stone * ((0.6f + 0.4f * crown) * (0.8f + 0.4f * detail));
            Vector3 mortar{0.06f, 0.06f, 0.07f};
            Vector3 color = xodk::math::Lerp(mortar, stone, SmoothStep(0.04f, 0.14f, shape));
            // Wet stone is darker and deeper in colour, pooled water darker still.
            float grey = (color.x + color.y + color.z) / 3.0f;
            color = (color * 1.25f - Vector3{grey, grey, grey} * 0.25f) * (0.8f - 0.4f * puddle);
            // The wetness (the puddle mask): every stone a little wet, the crevices more, the pools fully.
            float wetness = std::max({puddle, (1.0f - SmoothStep(0.0f, 0.2f, shape)) * 0.7f, 0.3f});
            StoreTexel(diffuse, x, y, color, wetness);
        }
    }
    textures.cobbleDiffuse = UploadTexture(diffuse, true, true, textures.bytes, TextureStorage::DXT5);
    textures.cobbleNormal = UploadTexture(MakeNormalMap(field, 3.0f), true, true, textures.bytes);
    // The puddle mask: each 2 x 2 texels' wetness averaged.
    constexpr int MASK_SIZE = COBBLE_SIZE / 2;
    std::vector<uint8_t> mask(static_cast<size_t>(MASK_SIZE * MASK_SIZE));
    for (int y = 0; y < MASK_SIZE; y++) {
        for (int x = 0; x < MASK_SIZE; x++) {
            int sum = diffuse.At(2 * x, 2 * y)[3] + diffuse.At(2 * x + 1, 2 * y)[3] + diffuse.At(2 * x, 2 * y + 1)[3] + diffuse.At(2 * x + 1, 2 * y + 1)[3];
            mask[static_cast<size_t>(y * MASK_SIZE + x)] = static_cast<uint8_t>((sum + 2) / 4);
        }
    }
    textures.puddleMask = UploadAlphaTexture(mask, MASK_SIZE, textures.bytes);
}

// --- Bricks

constexpr int WALL_SIZE = 512;
constexpr int BRICK_WIDTH = 128;
constexpr int BRICK_HEIGHT = 64;
constexpr uint32_t WALL_SEED = 23;

void MakeWall(Textures &textures)
{
    Image diffuse(WALL_SIZE, WALL_SIZE);
    HeightField field(WALL_SIZE);
    for (int y = 0; y < WALL_SIZE; y++) {
        for (int x = 0; x < WALL_SIZE; x++) {
            float u = (static_cast<float>(x) + 0.5f) / WALL_SIZE;
            float v = (static_cast<float>(y) + 0.5f) / WALL_SIZE;
            int row = y / BRICK_HEIGHT;
            int shifted = (x + (row % 2 == 1 ? BRICK_WIDTH / 2 : 0)) % WALL_SIZE;
            int column = shifted / BRICK_WIDTH;
            int localX = shifted % BRICK_WIDTH;
            int localY = y % BRICK_HEIGHT;
            int edge = std::min({localX, BRICK_WIDTH - 1 - localX, localY, BRICK_HEIGHT - 1 - localY});
            float brick = SmoothStep(2.5f, 7.0f, static_cast<float>(edge));
            float chips = FractalNoise(u, v, 16, 3, WALL_SEED + 1);
            float height = brick * (0.75f + 0.25f * SmoothStep(0.3f, 0.6f, chips));
            field.At(x, y) = height;

            float tone = HashUnit(column, row, WALL_SEED + 2);
            Vector3 clay{0.42f + 0.18f * tone, 0.16f + 0.08f * tone, 0.11f + 0.05f * tone};
            if (HashUnit(column, row, WALL_SEED + 3) < 0.15f)
                clay = clay * 0.55f;
            Vector3 mortar{0.30f, 0.29f, 0.27f};
            Vector3 color = xodk::math::Lerp(mortar, clay, brick);
            float grime = FractalNoise(u, v, 4, 4, WALL_SEED + 4);
            float streaks = FractalNoise(u, v * 0.25f, 24, 2, WALL_SEED + 5);
            color = color * ((0.45f + 0.55f * grime) * (0.75f + 0.35f * streaks));
            // The gloss: rain runs down in streaks, and the mortar stays wet.
            float gloss = 0.12f + 0.4f * SmoothStep(0.45f, 0.7f, streaks) + 0.2f * (1.0f - brick);
            StoreTexel(diffuse, x, y, color, gloss);
        }
    }
    textures.wallDiffuse = UploadTexture(diffuse, true, true, textures.bytes, TextureStorage::DXT5);
    textures.wallNormal = UploadTexture(MakeNormalMap(field, 2.5f), true, true, textures.bytes);
}

// --- Metal and concrete

constexpr int GRIME_SIZE = 256;
constexpr int PANEL_SIZE = 128;
constexpr uint32_t GRIME_SEED = 37;

void MakeGrime(Textures &textures)
{
    Image diffuse(GRIME_SIZE, GRIME_SIZE);
    Image paint(GRIME_SIZE, GRIME_SIZE);
    HeightField field(GRIME_SIZE);
    for (int y = 0; y < GRIME_SIZE; y++) {
        for (int x = 0; x < GRIME_SIZE; x++) {
            float u = (static_cast<float>(x) + 0.5f) / GRIME_SIZE;
            float v = (static_cast<float>(y) + 0.5f) / GRIME_SIZE;
            int localX = x % PANEL_SIZE;
            int localY = y % PANEL_SIZE;
            int edge = std::min({localX, PANEL_SIZE - 1 - localX, localY, PANEL_SIZE - 1 - localY});
            float seam = SmoothStep(1.0f, 3.0f, static_cast<float>(edge));
            // A rivet near each corner of a panel.
            float rivetX = static_cast<float>(std::min(localX, PANEL_SIZE - 1 - localX)) - 9.0f;
            float rivetY = static_cast<float>(std::min(localY, PANEL_SIZE - 1 - localY)) - 9.0f;
            float rivet = std::max(0.0f, 1.0f - (rivetX * rivetX + rivetY * rivetY) / 16.0f);
            float noise = FractalNoise(u, v, 8, 4, GRIME_SEED);
            field.At(x, y) = 0.5f * seam + 0.1f * noise + 0.4f * std::sqrt(rivet);

            float rust = SmoothStep(0.55f, 0.75f, FractalNoise(u, v, 4, 4, GRIME_SEED + 1));
            Vector3 metal = Vector3{0.30f, 0.32f, 0.35f} * (0.7f + 0.5f * noise);
            Vector3 color = xodk::math::Lerp(metal, Vector3{0.36f, 0.19f, 0.09f}, rust) * (0.4f + 0.6f * seam);
            // The gloss: wet metal shines, rust does not.
            StoreTexel(diffuse, x, y, color, 0.3f + 0.45f * (1.0f - rust));
            // The signs' backings: the same metal under dark blue-black paint, the rust showing through.
            Vector3 painted = xodk::math::Lerp(Vector3{0.05f, 0.055f, 0.07f}, color * 0.5f, rust) * (0.5f + 0.5f * seam);
            StoreTexel(paint, x, y, painted, 0.5f * (1.0f - rust));
        }
    }
    textures.grimeDiffuse = UploadTexture(diffuse, true, true, textures.bytes, TextureStorage::DXT5);
    textures.backingDiffuse = UploadTexture(paint, true, true, textures.bytes, TextureStorage::DXT5);
    textures.grimeNormal = UploadTexture(MakeNormalMap(field, 2.0f), true, true, textures.bytes);
}

// --- Raindrop ripples

constexpr int RIPPLE_SIZE = 256;
constexpr int RIPPLE_RINGS = 9;
constexpr uint32_t RIPPLE_SEED = 41;

void MakeRipples(Textures &textures)
{
    HeightField field(RIPPLE_SIZE);
    for (int y = 0; y < RIPPLE_SIZE; y++) {
        for (int x = 0; x < RIPPLE_SIZE; x++) {
            float u = (static_cast<float>(x) + 0.5f) / RIPPLE_SIZE;
            float v = (static_cast<float>(y) + 0.5f) / RIPPLE_SIZE;
            float height = 0.0f;
            for (int ring = 0; ring < RIPPLE_RINGS; ring++) {
                float centerU = HashUnit(ring, 0, RIPPLE_SEED);
                float centerV = HashUnit(ring, 1, RIPPLE_SEED);
                // The distance on the torus the texture repeats on.
                float distanceU = std::fabs(u - centerU);
                float distanceV = std::fabs(v - centerV);
                distanceU = std::min(distanceU, 1.0f - distanceU);
                distanceV = std::min(distanceV, 1.0f - distanceV);
                float radius = std::hypot(distanceU, distanceV);
                float wave = std::sin(radius * 2.0f * std::numbers::pi_v<float> * 18.0f - HashUnit(ring, 2, RIPPLE_SEED) * 6.0f);
                height += wave * std::exp(-radius * 14.0f) * (1.0f - SmoothStep(0.2f, 0.3f, radius));
            }
            field.At(x, y) = height * 0.5f;
        }
    }
    // Signed offsets (ds, dt) for NV_texture_shader's offset stage: 0 is no offset, so still water stays still.
    std::vector<int8_t> offsets(static_cast<size_t>(RIPPLE_SIZE * RIPPLE_SIZE * 2));
    for (int y = 0; y < RIPPLE_SIZE; y++) {
        for (int x = 0; x < RIPPLE_SIZE; x++) {
            float offsetU = (field.Wrapped(x - 1, y) - field.Wrapped(x + 1, y)) * 4.0f;
            float offsetV = (field.Wrapped(x, y - 1) - field.Wrapped(x, y + 1)) * 4.0f;
            size_t index = static_cast<size_t>(y * RIPPLE_SIZE + x) * 2;
            offsets[index] = static_cast<int8_t>(std::lround(std::clamp(offsetU, -1.0f, 1.0f) * 127.0f));
            offsets[index + 1] = static_cast<int8_t>(std::lround(std::clamp(offsetV, -1.0f, 1.0f) * 127.0f));
        }
    }
    RunOnGraphicsThread([&] {
        glGenTextures(1, &textures.rippleOffsets);
        glBindTexture(GL_TEXTURE_2D, textures.rippleOffsets);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DSDT8_NV, RIPPLE_SIZE, RIPPLE_SIZE, 0, GL_DSDT_NV, GL_BYTE, offsets.data());
    });
    RecordTexture(textures.rippleOffsets, TextureDescription{GL_TEXTURE_2D, GL_DSDT8_NV, GL_DSDT_NV, GL_BYTE, RIPPLE_SIZE, RIPPLE_SIZE, false, true},
                  offsets.data(), offsets.size());
    textures.bytes += static_cast<size_t>(RIPPLE_SIZE * RIPPLE_SIZE * 2);
}

// --- The normalization cube map

constexpr int CUBE_SIZE = 64;

// The direction of the texel at (s, t) (-1 to 1) of a cube map face, as the GL's cube map face table has it.
Vector3 CubeFaceDirection(int face, float s, float t)
{
    switch (face) {
    case 0:
        return {1.0f, -t, -s};
    case 1:
        return {-1.0f, -t, s};
    case 2:
        return {s, 1.0f, t};
    case 3:
        return {s, -1.0f, -t};
    case 4:
        return {s, -t, 1.0f};
    default:
        return {-s, -t, -1.0f};
    }
}

// Makes the cube map and returns its six faces' texels, one after the other.
std::vector<uint8_t> MakeNormalizationCubeMap(Textures &textures)
{
    std::vector<uint8_t> faces;
    glGenTextures(1, &textures.normalizationCubeMap);
    glBindTexture(GL_TEXTURE_CUBE_MAP, textures.normalizationCubeMap);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    Image image(CUBE_SIZE, CUBE_SIZE);
    for (int face = 0; face < 6; face++) {
        for (int y = 0; y < CUBE_SIZE; y++) {
            for (int x = 0; x < CUBE_SIZE; x++) {
                float s = 2.0f * (static_cast<float>(x) + 0.5f) / CUBE_SIZE - 1.0f;
                float t = 2.0f * (static_cast<float>(y) + 0.5f) / CUBE_SIZE - 1.0f;
                Vector3 direction = xodk::math::Normalize(CubeFaceDirection(face, s, t));
                uint8_t *texel = image.At(x, y);
                texel[0] = EncodeSigned(direction.x);
                texel[1] = EncodeSigned(direction.y);
                texel[2] = EncodeSigned(direction.z);
                texel[3] = 255;
            }
        }
        glTexImage2D(static_cast<GLenum>(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face), 0, GL_RGBA8, CUBE_SIZE, CUBE_SIZE, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     image.texels.data());
        textures.bytes += TextureBytes(CUBE_SIZE, CUBE_SIZE, false);
        faces.insert(faces.end(), image.texels.begin(), image.texels.end());
    }
    return faces;
}

// --- Sprites

constexpr int HALO_SIZE = 128;
constexpr int PUFF_SIZE = 64;

void MakeHalo(Textures &textures)
{
    Image image(HALO_SIZE, HALO_SIZE);
    for (int y = 0; y < HALO_SIZE; y++) {
        for (int x = 0; x < HALO_SIZE; x++) {
            float dx = 2.0f * (static_cast<float>(x) + 0.5f) / HALO_SIZE - 1.0f;
            float dy = 2.0f * (static_cast<float>(y) + 0.5f) / HALO_SIZE - 1.0f;
            float radius = std::hypot(dx, dy);
            float glow = 0.85f * std::exp(-radius * radius * 10.0f) + 0.25f * std::exp(-radius * 4.0f);
            float streak = 0.7f * std::exp(-dy * dy * 600.0f) * std::exp(-std::fabs(dx) * 2.5f);
            float brightness = std::clamp(glow + streak, 0.0f, 1.0f) * (1.0f - SmoothStep(0.85f, 1.0f, radius));
            StoreTexel(image, x, y, Vector3{brightness, brightness, brightness}, brightness);
        }
    }
    textures.haloFlare = UploadTexture(image, true, false, textures.bytes);
}

// A ripple ring: a thin bright circle with a fainter one inside, soft edged, alpha its brightness.
void MakeRippleRing(Textures &textures)
{
    Image image(PUFF_SIZE, PUFF_SIZE);
    for (int y = 0; y < PUFF_SIZE; y++) {
        for (int x = 0; x < PUFF_SIZE; x++) {
            float radius = std::hypot(2.0f * (static_cast<float>(x) + 0.5f) / PUFF_SIZE - 1.0f, 2.0f * (static_cast<float>(y) + 0.5f) / PUFF_SIZE - 1.0f);
            float outer = std::exp(-std::pow((radius - 0.88f) / 0.05f, 2.0f));
            float inner = 0.45f * std::exp(-std::pow((radius - 0.62f) / 0.05f, 2.0f));
            float ring = std::min(1.0f, outer + inner);
            StoreTexel(image, x, y, Vector3{1.0f, 1.0f, 1.0f}, ring);
        }
    }
    textures.rippleRing = UploadTexture(image, true, false, textures.bytes);
}

// The ground mist's noise: soft, tileable value noise, white, alpha its density.
constexpr int MIST_SIZE = 128;

void MakeMistNoise(Textures &textures)
{
    Image image(MIST_SIZE, MIST_SIZE);
    for (int y = 0; y < MIST_SIZE; y++) {
        for (int x = 0; x < MIST_SIZE; x++) {
            float u = (static_cast<float>(x) + 0.5f) / MIST_SIZE;
            float v = (static_cast<float>(y) + 0.5f) / MIST_SIZE;
            float density = 0.3f + 0.7f * SmoothStep(0.25f, 0.75f, FractalNoise(u, v, 4, 4, 71));
            StoreTexel(image, x, y, Vector3{1.0f, 1.0f, 1.0f}, density);
        }
    }
    textures.mistNoise = UploadTexture(image, true, true, textures.bytes);
}

void MakeSteamPuff(Textures &textures)
{
    Image image(PUFF_SIZE, PUFF_SIZE);
    for (int y = 0; y < PUFF_SIZE; y++) {
        for (int x = 0; x < PUFF_SIZE; x++) {
            float u = (static_cast<float>(x) + 0.5f) / PUFF_SIZE;
            float v = (static_cast<float>(y) + 0.5f) / PUFF_SIZE;
            float radius = std::hypot(2.0f * u - 1.0f, 2.0f * v - 1.0f);
            float falloff = std::max(0.0f, 1.0f - radius * radius);
            float density = falloff * falloff * (0.55f + 0.45f * FractalNoise(u, v, 4, 3, 53));
            StoreTexel(image, x, y, Vector3{0.85f, 0.87f, 0.9f}, density);
        }
    }
    textures.steamPuff = UploadTexture(image, true, false, textures.bytes);
}

// --- Neon signs

// The signs' font, built in: the title reads no files (Roboto, OFL-1.1, THIRD_PARTY.md).
constexpr unsigned char FONT[] = {
#embed "assets/Roboto-Regular.ttf"
};
static_assert(std::char_traits<char>::length(FINALE_TEXT) == FINALE_LETTERS);

constexpr int SIGN_MARGIN = 40;
constexpr int TUBE_OUTLINE = 5;
constexpr int GLOW_RADIUS = 7;
constexpr int GLOW_PASSES = 3;

// A canvas of coverage (0 to 1) for each texel of a sign.
struct Coverage {
    int width;
    int height;
    std::vector<float> values;

    Coverage(int canvasWidth, int canvasHeight) : width(canvasWidth), height(canvasHeight), values(static_cast<size_t>(canvasWidth * canvasHeight)) {}

    float &At(int x, int y)
    {
        return values[static_cast<size_t>(y * width + x)];
    }
};

// Adds surface's alpha into coverage with its top left corner at (left, top), times scale.
void AddCoverage(Coverage &coverage, SDL_Surface *surface, int left, int top, float scale)
{
    SDL_Surface *converted = SDL_ConvertSurface(surface, SDL_PIXELFORMAT_RGBA32);
    if (converted == nullptr)
        return;
    for (int y = 0; y < converted->h; y++) {
        int canvasY = top + y;
        if (canvasY < 0 || canvasY >= coverage.height)
            continue;
        const uint8_t *row = static_cast<const uint8_t *>(converted->pixels) + static_cast<ptrdiff_t>(y) * converted->pitch;
        for (int x = 0; x < converted->w; x++) {
            int canvasX = left + x;
            if (canvasX < 0 || canvasX >= coverage.width)
                continue;
            float &texel = coverage.At(canvasX, canvasY);
            texel = std::clamp(texel + scale * static_cast<float>(row[x * 4 + 3]) / 255.0f, 0.0f, 1.0f);
        }
    }
    SDL_DestroySurface(converted);
}

// One pass of a box blur of radius GLOW_RADIUS along x or y, zero beyond the edges.
void BoxBlur(Coverage &coverage, bool alongX)
{
    Coverage blurred(coverage.width, coverage.height);
    int length = alongX ? coverage.width : coverage.height;
    int lines = alongX ? coverage.height : coverage.width;
    for (int line = 0; line < lines; line++) {
        for (int position = 0; position < length; position++) {
            float sum = 0.0f;
            for (int offset = -GLOW_RADIUS; offset <= GLOW_RADIUS; offset++) {
                int sample = position + offset;
                if (sample < 0 || sample >= length)
                    continue;
                sum += alongX ? coverage.At(sample, line) : coverage.At(line, sample);
            }
            float &to = alongX ? blurred.At(position, line) : blurred.At(line, position);
            to = sum / static_cast<float>(2 * GLOW_RADIUS + 1);
        }
    }
    coverage = std::move(blurred);
}

// The text as glass tubes (the outline of each glyph) with a glow of the tubes' colour around them, on black, in a
// width x height texture: drawn with additive blending, so the black adds nothing. When letters is given, it receives
// each character's span across the texture (s from 0 to 1; a space's span is empty).
GLuint MakeNeonSign(TTF_Font *font, const char *text, const float tubeColor[3], int width, int height, LetterSpan *letters, size_t &bytes)
{
    float pointSize = 150.0f;
    int textWidth = 0;
    int textHeight = 0;
    for (;;) {
        TTF_SetFontSize(font, pointSize);
        TTF_GetStringSize(font, text, 0, &textWidth, &textHeight);
        bool fits = textWidth <= width - 2 * SIGN_MARGIN && textHeight <= height - SIGN_MARGIN;
        if (fits || pointSize <= 24.0f)
            break;
        pointSize -= 8.0f;
    }
    int left = (width - textWidth) / 2;
    int top = (height - textHeight) / 2;
    constexpr SDL_Color WHITE{255, 255, 255, 255};

    // The tubes: each glyph widened by the outline, less the glyph itself.
    Coverage tubes(width, height);
    TTF_SetFontOutline(font, TUBE_OUTLINE);
    if (SDL_Surface *outlined = TTF_RenderText_Blended(font, text, 0, WHITE)) {
        AddCoverage(tubes, outlined, left - TUBE_OUTLINE, top - TUBE_OUTLINE, 1.0f);
        SDL_DestroySurface(outlined);
    }
    TTF_SetFontOutline(font, 0);
    Coverage letterFaces(width, height);
    if (SDL_Surface *filled = TTF_RenderText_Blended(font, text, 0, WHITE)) {
        AddCoverage(tubes, filled, left, top, -1.0f);
        AddCoverage(letterFaces, filled, left, top, 1.0f);
        SDL_DestroySurface(filled);
    }
    Coverage glow = tubes;
    for (int pass = 0; pass < GLOW_PASSES; pass++) {
        BoxBlur(glow, true);
        BoxBlur(glow, false);
    }
    if (letters != nullptr) {
        size_t length = std::strlen(text);
        for (size_t index = 0; index < length; index++) {
            int before = 0;
            int through = 0;
            // A length of 0 means the whole string to SDL_ttf: the first letter starts at 0 without asking.
            if (index > 0)
                TTF_GetStringSize(font, text, index, &before, nullptr);
            TTF_GetStringSize(font, text, index + 1, &through, nullptr);
            float start = static_cast<float>(left + before) / static_cast<float>(width);
            float end = static_cast<float>(left + through) / static_cast<float>(width);
            letters[index] = text[index] == ' ' ? LetterSpan{start, start} : LetterSpan{start, end};
        }
    }

    Vector3 color{tubeColor[0], tubeColor[1], tubeColor[2]};
    Vector3 hotCore = Vector3{0.75f, 0.75f, 0.75f} + color * 0.25f;
    Image image(width, height);
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            float halo = std::min(1.0f, glow.At(x, y) * 2.2f);
            // The letters' faces catch a little of their tubes' light.
            Vector3 texel = color * (halo * 0.8f + letterFaces.At(x, y) * 0.18f) + hotCore * tubes.At(x, y);
            StoreTexel(image, x, y, texel, std::max({tubes.At(x, y), halo, letterFaces.At(x, y) * 0.3f}));
        }
    }
    return UploadTexture(image, true, false, bytes);
}

// --- The neon atlas (signs.hpp): tubes stroked along paths or drawn from glyphs, white, each cell with its own glow

constexpr float TUBE_HALF_WIDTH = 2.6f;
constexpr float SCRIPT_HALF_WIDTH = 2.0f;
constexpr int CELL_MARGIN = 22;

struct Point {
    float x;
    float y;
};

// Strokes a tube from a to b (texels) into tubes, keeping the brighter of what is there.
void StrokeSegment(Coverage &tubes, Point a, Point b, float halfWidth)
{
    int left = std::max(0, static_cast<int>(std::floor(std::min(a.x, b.x) - halfWidth - 1.0f)));
    int right = std::min(tubes.width - 1, static_cast<int>(std::ceil(std::max(a.x, b.x) + halfWidth + 1.0f)));
    int top = std::max(0, static_cast<int>(std::floor(std::min(a.y, b.y) - halfWidth - 1.0f)));
    int bottom = std::min(tubes.height - 1, static_cast<int>(std::ceil(std::max(a.y, b.y) + halfWidth + 1.0f)));
    float alongX = b.x - a.x;
    float alongY = b.y - a.y;
    float lengthSquared = std::max(alongX * alongX + alongY * alongY, 1e-6f);
    for (int y = top; y <= bottom; y++) {
        for (int x = left; x <= right; x++) {
            float pixelX = static_cast<float>(x) + 0.5f - a.x;
            float pixelY = static_cast<float>(y) + 0.5f - a.y;
            float along = std::clamp((pixelX * alongX + pixelY * alongY) / lengthSquared, 0.0f, 1.0f);
            float distance = std::hypot(pixelX - along * alongX, pixelY - along * alongY);
            float &texel = tubes.At(x, y);
            texel = std::max(texel, std::clamp(halfWidth + 0.5f - distance, 0.0f, 1.0f));
        }
    }
}

// Strokes the path through points (closed back to its first point when closed).
void StrokePath(Coverage &tubes, std::initializer_list<Point> points, bool closed, float halfWidth = TUBE_HALF_WIDTH)
{
    const Point *previous = nullptr;
    for (const Point &point : points) {
        if (previous != nullptr)
            StrokeSegment(tubes, *previous, point, halfWidth);
        previous = &point;
    }
    if (closed && points.size() > 2)
        StrokeSegment(tubes, *previous, *points.begin(), halfWidth);
}

// Strokes the curve point(t) for t from 0 to 1 in steps pieces.
template <typename Curve>
void StrokeCurve(Coverage &tubes, Curve point, int steps, float halfWidth = TUBE_HALF_WIDTH)
{
    for (int step = 0; step < steps; step++) {
        float t0 = static_cast<float>(step) / static_cast<float>(steps);
        float t1 = static_cast<float>(step + 1) / static_cast<float>(steps);
        StrokeSegment(tubes, point(t0), point(t1), halfWidth);
    }
}

void StrokeCircle(Coverage &tubes, Point center, float radius, float halfWidth = TUBE_HALF_WIDTH)
{
    StrokeCurve(tubes, [center, radius](float t) {
        float angle = 2.0f * std::numbers::pi_v<float> * t;
        return Point{center.x + radius * std::cos(angle), center.y + radius * std::sin(angle)};
    }, 32, halfWidth);
}

// The text as tubes (each glyph's outline less the glyph) fitted inside a width x height cell with margin texels
// around it.
Coverage TextTubes(TTF_Font *font, const char *text, int width, int height, int outline)
{
    float pointSize = 120.0f;
    int textWidth = 0;
    int textHeight = 0;
    for (;;) {
        TTF_SetFontSize(font, pointSize);
        TTF_GetStringSize(font, text, 0, &textWidth, &textHeight);
        if ((textWidth <= width - 2 * CELL_MARGIN && textHeight <= height - CELL_MARGIN) || pointSize <= 12.0f)
            break;
        pointSize -= 4.0f;
    }
    int left = (width - textWidth) / 2;
    int top = (height - textHeight) / 2;
    constexpr SDL_Color WHITE{255, 255, 255, 255};
    Coverage tubes(width, height);
    TTF_SetFontOutline(font, outline);
    if (SDL_Surface *outlined = TTF_RenderText_Blended(font, text, 0, WHITE)) {
        AddCoverage(tubes, outlined, left - outline, top - outline, 1.0f);
        SDL_DestroySurface(outlined);
    }
    TTF_SetFontOutline(font, 0);
    if (SDL_Surface *filled = TTF_RenderText_Blended(font, text, 0, WHITE)) {
        AddCoverage(tubes, filled, left, top, -1.0f);
        SDL_DestroySurface(filled);
    }
    return tubes;
}

// Puts a cell's tubes and their glow into the atlas at rect: white, alpha the light.
void BakeCell(Image &atlasImage, const AtlasRect &rect, const Coverage &tubes)
{
    Coverage glow = tubes;
    for (int pass = 0; pass < GLOW_PASSES; pass++) {
        BoxBlur(glow, true);
        BoxBlur(glow, false);
    }
    for (int y = 0; y < rect.height; y++) {
        for (int x = 0; x < rect.width; x++) {
            float tube = tubes.values[static_cast<size_t>(y * tubes.width + x)];
            float halo = std::min(1.0f, glow.At(x, y) * 2.2f);
            float light = std::min(1.0f, halo * 0.8f + tube);
            StoreTexel(atlasImage, rect.x + x, rect.y + y, Vector3{light, light, light}, std::max(tube, halo));
        }
    }
}

// Two of a sign's shapes, in a 128 x 128 cell.
Coverage BowlTubes()
{
    Coverage tubes(128, 128);
    StrokePath(tubes, {{18.0f, 58.0f}, {110.0f, 58.0f}}, false);
    StrokeCurve(tubes, [](float t) {
        float angle = std::numbers::pi_v<float> * t;
        return Point{64.0f + 46.0f * std::cos(angle), 58.0f + 40.0f * std::sin(angle)};
    }, 16);
    StrokePath(tubes, {{48.0f, 106.0f}, {80.0f, 106.0f}}, false);
    StrokePath(tubes, {{72.0f, 54.0f}, {112.0f, 12.0f}}, false);
    StrokePath(tubes, {{82.0f, 54.0f}, {120.0f, 22.0f}}, false);
    return tubes;
}

// Three wavy lines of steam rising, their waves moved on by frame.
Coverage SteamTubes(int frame)
{
    Coverage tubes(128, 128);
    for (int line = 0; line < 3; line++) {
        float baseX = 40.0f + 24.0f * static_cast<float>(line);
        float phase = 2.1f * static_cast<float>(frame) + 1.3f * static_cast<float>(line);
        StrokeCurve(tubes, [baseX, phase](float t) {
            float y = 116.0f - 100.0f * t;
            return Point{baseX + 7.0f * std::sin(y * 0.11f + phase), y};
        }, 14);
    }
    return tubes;
}

Coverage CocktailTubes()
{
    Coverage tubes(128, 128);
    StrokePath(tubes, {{16.0f, 20.0f}, {112.0f, 20.0f}, {64.0f, 72.0f}}, true);
    StrokePath(tubes, {{64.0f, 72.0f}, {64.0f, 106.0f}}, false);
    StrokePath(tubes, {{38.0f, 108.0f}, {90.0f, 108.0f}}, false);
    StrokeCircle(tubes, {80.0f, 38.0f}, 8.0f);
    StrokePath(tubes, {{50.0f, 46.0f}, {100.0f, 6.0f}}, false);
    return tubes;
}

Coverage ArrowTubes()
{
    Coverage tubes(128, 128);
    StrokePath(tubes, {{12.0f, 64.0f}, {96.0f, 64.0f}}, false);
    StrokePath(tubes, {{74.0f, 40.0f}, {112.0f, 64.0f}, {74.0f, 88.0f}}, false);
    return tubes;
}

// A plus sign's outline around the cell's centre: arms halfArm wide either side, reaching extent from the centre.
Coverage CrossTubes(float halfArm, float extent)
{
    Coverage tubes(128, 128);
    float low = 64.0f - halfArm;
    float high = 64.0f + halfArm;
    float nearEnd = 64.0f - extent;
    float farEnd = 64.0f + extent;
    StrokePath(tubes, {{low, nearEnd}, {high, nearEnd}, {high, low}, {farEnd, low}, {farEnd, high}, {high, high}, {high, farEnd}, {low, farEnd},
                       {low, high}, {nearEnd, high}, {nearEnd, low}, {low, low}}, true);
    return tubes;
}

Coverage EyeOutlineTubes()
{
    Coverage tubes(128, 128);
    for (float side : {-1.0f, 1.0f}) {
        StrokeCurve(tubes, [side](float t) {
            return Point{10.0f + 108.0f * t, 64.0f + side * 38.0f * std::sin(std::numbers::pi_v<float> * t)};
        }, 20);
    }
    return tubes;
}

// The iris and pupil looking left (0), ahead (1) or right (2).
Coverage IrisTubes(int direction)
{
    Coverage tubes(128, 128);
    Point center{44.0f + 20.0f * static_cast<float>(direction), 64.0f};
    StrokeCircle(tubes, center, 19.0f);
    StrokeCircle(tubes, center, 6.0f);
    return tubes;
}

Coverage LidTubes()
{
    Coverage tubes(128, 128);
    StrokeCurve(tubes, [](float t) {
        return Point{12.0f + 104.0f * t, 64.0f + 10.0f * std::sin(std::numbers::pi_v<float> * t)};
    }, 16);
    for (float t : {0.25f, 0.42f, 0.58f, 0.75f}) {
        float x = 12.0f + 104.0f * t;
        float y = 64.0f + 10.0f * std::sin(std::numbers::pi_v<float> * t);
        StrokePath(tubes, {{x, y}, {x - 4.0f, y + 11.0f}}, false);
    }
    return tubes;
}

// A strip of eight made-up glyphs (64 x 64 each), two to four strokes each from a small set, seeded by strip.
Coverage ScriptTubes(int strip)
{
    Coverage tubes(64, 512);
    for (int glyph = 0; glyph < atlas::SCRIPT_GLYPHS; glyph++) {
        float top = static_cast<float>(glyph * 64);
        uint32_t seed = static_cast<uint32_t>(strip * 100 + glyph);
        int strokes = 2 + static_cast<int>(HashUnit(glyph, 0, seed) * 3.0f);
        for (int stroke = 0; stroke < strokes; stroke++) {
            float a = 14.0f + 36.0f * HashUnit(glyph, stroke * 4 + 1, seed);
            float b = 14.0f + 36.0f * HashUnit(glyph, stroke * 4 + 2, seed);
            int shape = static_cast<int>(HashUnit(glyph, stroke * 4 + 3, seed) * 5.0f);
            if (shape == 0)
                StrokePath(tubes, {{14.0f, top + a}, {50.0f, top + a}}, false, SCRIPT_HALF_WIDTH);
            else if (shape == 1)
                StrokePath(tubes, {{a, top + 12.0f}, {a, top + 52.0f}}, false, SCRIPT_HALF_WIDTH);
            else if (shape == 2)
                StrokePath(tubes, {{14.0f, top + a}, {50.0f, top + b}}, false, SCRIPT_HALF_WIDTH);
            else if (shape == 3)
                StrokePath(tubes, {{a, top + 14.0f}, {a, top + b}, {50.0f, top + b}}, false, SCRIPT_HALF_WIDTH);
            else
                StrokePath(tubes, {{24.0f, top + 22.0f}, {40.0f, top + 22.0f}, {40.0f, top + 40.0f}, {24.0f, top + 40.0f}}, true, SCRIPT_HALF_WIDTH);
        }
    }
    return tubes;
}

GLuint MakeNeonAtlas(TTF_Font *font, size_t &bytes)
{
    Image atlasImage(ATLAS_WIDTH, ATLAS_HEIGHT);
    constexpr const char *HOTEL[5] = {"H", "O", "T", "E", "L"};
    for (int letter = 0; letter < 5; letter++)
        BakeCell(atlasImage, atlas::HOTEL_LETTERS[letter], TextTubes(font, HOTEL[letter], 128, 128, 3));
    BakeCell(atlasImage, atlas::OPEN_TEXT, TextTubes(font, "OPEN", 256, 128, 3));
    BakeCell(atlasImage, atlas::BOWL, BowlTubes());
    for (int frame = 0; frame < 3; frame++)
        BakeCell(atlasImage, atlas::STEAM_FRAMES[frame], SteamTubes(frame));
    BakeCell(atlasImage, atlas::COCKTAIL, CocktailTubes());
    BakeCell(atlasImage, atlas::ARROW, ArrowTubes());
    BakeCell(atlasImage, atlas::CROSS_OUTER, CrossTubes(17.0f, 50.0f));
    BakeCell(atlasImage, atlas::CROSS_INNER, CrossTubes(7.0f, 30.0f));
    BakeCell(atlasImage, atlas::EYE_OUTLINE, EyeOutlineTubes());
    for (int direction = 0; direction < 3; direction++)
        BakeCell(atlasImage, atlas::IRISES[direction], IrisTubes(direction));
    BakeCell(atlasImage, atlas::LID, LidTubes());
    for (int strip = 0; strip < 2; strip++)
        BakeCell(atlasImage, atlas::SCRIPT_STRIPS[strip], ScriptTubes(strip));
    return UploadTexture(atlasImage, true, false, bytes);
}

// --- The banners' prints: printed vinyl, faded, grimy and torn (alpha 0 where it is torn away)

constexpr int PRINT_WIDTH = 512;
constexpr int PRINT_HEIGHT = 256;

// Adds text, filled, fitted inside the box (left, top, width, height) of a print-sized coverage.
void AddPrintText(Coverage &coverage, TTF_Font *font, const char *text, int left, int top, int width, int height)
{
    float pointSize = 140.0f;
    int textWidth = 0;
    int textHeight = 0;
    for (;;) {
        TTF_SetFontSize(font, pointSize);
        TTF_GetStringSize(font, text, 0, &textWidth, &textHeight);
        if ((textWidth <= width && textHeight <= height) || pointSize <= 10.0f)
            break;
        pointSize -= 4.0f;
    }
    TTF_SetFontOutline(font, 0);
    if (SDL_Surface *filled = TTF_RenderText_Blended(font, text, 0, SDL_Color{255, 255, 255, 255})) {
        AddCoverage(coverage, filled, left + (width - textWidth) / 2, top + (height - textHeight) / 2, 1.0f);
        SDL_DestroySurface(filled);
    }
}

// The texel's colour in a print, before weathering.
Vector3 ReadColor(Image &image, int x, int y)
{
    const uint8_t *texel = image.At(x, y);
    return Vector3{static_cast<float>(texel[0]) / 255.0f, static_cast<float>(texel[1]) / 255.0f, static_cast<float>(texel[2]) / 255.0f};
}

// Hazard stripes along the top and bottom, a stencilled warning between them.
void PrintHazard(Image &image, TTF_Font *font)
{
    Coverage big(PRINT_WIDTH, PRINT_HEIGHT);
    AddPrintText(big, font, "DANGER", 40, 44, 432, 112);
    Coverage small(PRINT_WIDTH, PRINT_HEIGHT);
    AddPrintText(small, font, "HIGH VOLTAGE  /  KEEP OUT", 50, 160, 412, 40);
    for (int y = 0; y < PRINT_HEIGHT; y++) {
        for (int x = 0; x < PRINT_WIDTH; x++) {
            Vector3 color{0.13f, 0.13f, 0.12f};
            if (y < 36 || y >= 214)
                color = ((x + y) / 22) % 2 == 0 ? Vector3{0.95f, 0.72f, 0.05f} : Vector3{0.05f, 0.05f, 0.05f};
            color = xodk::math::Lerp(color, Vector3{0.98f, 0.78f, 0.1f}, big.At(x, y));
            color = xodk::math::Lerp(color, Vector3{0.9f, 0.88f, 0.82f}, small.At(x, y));
            StoreTexel(image, x, y, color, 1.0f);
        }
    }
}

// Faded poster art: a dusk sky, a striped sun and a skyline, with a market's name.
void PrintPoster(Image &image, TTF_Font *font)
{
    Coverage title(PRINT_WIDTH, PRINT_HEIGHT);
    AddPrintText(title, font, "NIGHT MARKET", 30, 12, 452, 58);
    for (int y = 0; y < PRINT_HEIGHT; y++) {
        for (int x = 0; x < PRINT_WIDTH; x++) {
            float height = static_cast<float>(y) / PRINT_HEIGHT;
            Vector3 color = xodk::math::Lerp(Vector3{0.42f, 0.05f, 0.35f}, Vector3{0.95f, 0.45f, 0.15f}, std::min(1.0f, height * 1.4f));
            float sunX = static_cast<float>(x) - 256.0f;
            float sunY = static_cast<float>(y) - 150.0f;
            bool inSun = sunX * sunX + sunY * sunY < 70.0f * 70.0f && !(sunY > 0.0f && y % 14 > 9);
            if (inSun)
                color = Vector3{1.0f, 0.82f, 0.3f};
            // The skyline: buildings 16 to 40 texels wide, 30 to 110 tall, a few windows lit.
            int building = x / 24;
            int roof = PRINT_HEIGHT - 30 - static_cast<int>(HashUnit(building, 0, 77) * 80.0f);
            if (y > roof) {
                bool window = (x % 6 < 2) && (y % 9 < 3) && HashUnit(x / 6, y / 9, 78) < 0.18f;
                color = window ? Vector3{1.0f, 0.85f, 0.4f} : Vector3{0.04f, 0.03f, 0.06f};
            }
            color = xodk::math::Lerp(color, Vector3{0.65f, 0.95f, 1.0f}, title.At(x, y));
            StoreTexel(image, x, y, color, 1.0f);
        }
    }
}

// A glitch print: a barcode, a code with its colours split and rows slipped sideways, static speckle.
void PrintGlitch(Image &image, TTF_Font *font)
{
    Coverage code(PRINT_WIDTH, PRINT_HEIGHT);
    AddPrintText(code, font, "DATA//NODE 07", 196, 40, 296, 80);
    Coverage digits(PRINT_WIDTH, PRINT_HEIGHT);
    AddPrintText(digits, font, "4 8151 62342", 24, 202, 168, 30);
    for (int y = 0; y < PRINT_HEIGHT; y++) {
        // Rows in a few bands slip sideways.
        int slip = HashUnit(y / 6, 0, 91) < 0.18f ? static_cast<int>(HashUnit(y / 6, 1, 91) * 40.0f) - 20 : 0;
        for (int x = 0; x < PRINT_WIDTH; x++) {
            int source = std::clamp(x - slip, 0, PRINT_WIDTH - 1);
            Vector3 color{0.03f, 0.12f, 0.13f};
            if (source >= 24 && source < 184 && y >= 40 && y < 196) {
                int bar = (source - 24) / 3;
                if (HashUnit(bar, 0, 92) < 0.5f)
                    color = Vector3{0.88f, 0.9f, 0.86f};
            }
            float red = code.At(std::clamp(source - 4, 0, PRINT_WIDTH - 1), y);
            float green = code.At(source, y);
            float blue = code.At(std::clamp(source + 4, 0, PRINT_WIDTH - 1), y);
            color = color + Vector3{red, green * 0.9f, blue} * 0.9f;
            color = xodk::math::Lerp(color, Vector3{0.85f, 0.9f, 0.85f}, digits.At(source, y));
            if (HashUnit(x, y, 93) < 0.004f)
                color = Vector3{0.9f, 0.95f, 1.0f};
            StoreTexel(image, x, y, Vector3{std::min(color.x, 1.0f), std::min(color.y, 1.0f), std::min(color.z, 1.0f)}, 1.0f);
        }
    }
}

// Ages a print: the ink fades in patches towards the vinyl's grey, rain streaks it with grime, folds darken across it,
// and the bottom edge is ragged, with holes and a rip up from the bottom (alpha 0).
void Weather(Image &image, uint32_t seed)
{
    float ripX = 120.0f + 280.0f * HashUnit(0, 0, seed);
    float ripHeight = 50.0f + 50.0f * HashUnit(1, 0, seed);
    for (int y = 0; y < PRINT_HEIGHT; y++) {
        for (int x = 0; x < PRINT_WIDTH; x++) {
            float u = (static_cast<float>(x) + 0.5f) / PRINT_WIDTH;
            float v = (static_cast<float>(y) + 0.5f) / PRINT_HEIGHT;
            Vector3 color = ReadColor(image, x, y);
            float fade = SmoothStep(0.4f, 0.75f, FractalNoise(u, v, 3, 4, seed));
            float grey = (color.x + color.y + color.z) / 3.0f;
            color = xodk::math::Lerp(color, Vector3{grey, grey, grey} * 0.8f + Vector3{0.12f, 0.12f, 0.12f}, 0.6f * fade);
            float streaks = FractalNoise(u, v * 0.2f, 16, 2, seed + 1);
            color = color * (0.7f + 0.3f * streaks);
            if (std::abs(y - 128) < 2)
                color = color * 0.75f;
            float ragged = 4.0f + 26.0f * FractalNoise(u, 0.5f, 12, 3, seed + 2);
            bool torn = static_cast<float>(y) > PRINT_HEIGHT - ragged;
            float ripWidth = (static_cast<float>(y) - (PRINT_HEIGHT - ripHeight)) * 0.08f + 2.0f * FractalNoise(u, v, 32, 2, seed + 3);
            torn = torn || (static_cast<float>(y) > PRINT_HEIGHT - ripHeight && std::fabs(static_cast<float>(x) - ripX) < ripWidth);
            for (int hole = 0; hole < 3; hole++) {
                float holeX = 40.0f + 430.0f * HashUnit(hole, 2, seed);
                float holeY = 40.0f + 170.0f * HashUnit(hole, 3, seed);
                float radius = 4.0f + 8.0f * HashUnit(hole, 4, seed) + 3.0f * FractalNoise(u, v, 32, 2, seed + 4);
                torn = torn || std::hypot(static_cast<float>(x) - holeX, static_cast<float>(y) - holeY) < radius;
            }
            StoreTexel(image, x, y, color, torn ? 0.0f : 1.0f);
        }
    }
}

GLuint MakeBannerPrint(TTF_Font *font, int print, size_t &bytes)
{
    Image image(PRINT_WIDTH, PRINT_HEIGHT);
    if (print == 0)
        PrintHazard(image, font);
    else if (print == 1)
        PrintPoster(image, font);
    else
        PrintGlitch(image, font);
    Weather(image, 300u + static_cast<uint32_t>(print));
    // Uncompressed: a 512 x 256 DXT5 texture compressed on upload draws right, but its blocks read back and uploaded
    // again from the cache came out as one flat colour (2026-11-27, xemu).
    return UploadTexture(image, true, false, bytes);
}

}  // namespace

// --- The textures

float StreetWetness(float x, float z)
{
    float u = (x + 4.5f) / 1.5f;
    float v = -z / 1.5f;
    u -= std::floor(u);
    v -= std::floor(v);
    float puddle = SmoothStep(0.46f, 0.56f, FractalNoise(u, v, 3, 3, COBBLE_SEED + 3));
    float across = std::fabs(x);
    float pooling = std::clamp(std::max(1.0f - 0.45f * across, 1.2f * across - 4.6f), 0.0f, 1.0f);
    return std::max(puddle, pooling);
}

TTF_Font *OpenEmbeddedFont(float pointSize)
{
    TTF_Font *font = TTF_OpenFontIO(SDL_IOFromConstMem(FONT, sizeof(FONT)), true, pointSize);
    if (font != nullptr)
        TTF_SetFontStyle(font, TTF_STYLE_BOLD);
    return font;
}

std::span<const unsigned char> GetEmbeddedFont()
{
    return std::span<const unsigned char>(FONT, sizeof(FONT));
}

const char *TextureGeneratorVersion()
{
    return "2 " __DATE__ " " __TIME__;
}

namespace {

bool GenerateTextures(Textures &textures)
{
    textures = {};
    TTF_Font *font = OpenEmbeddedFont(150.0f);
    if (font == nullptr) {
        std::printf("neon_alley: font: %s\n", SDL_GetError());
        return false;
    }
    StartTextureCache();
    for (int sign = 0; sign < NEON_SIGN_COUNT; sign++)
        textures.neonSigns[sign] = MakeNeonSign(font, NEON_SIGNS[sign].text, NEON_SIGNS[sign].color, 512, 256, nullptr, textures.bytes);
    textures.finaleSign = MakeNeonSign(font, FINALE_TEXT, FINALE_COLOR, 1024, 256, textures.finaleLetters, textures.bytes);
    textures.neonAtlas = MakeNeonAtlas(font, textures.bytes);
    for (int print = 0; print < BANNER_PRINTS; print++)
        textures.bannerPrints[print] = MakeBannerPrint(font, print, textures.bytes);
    TTF_CloseFont(font);

    MakeCobbles(textures);
    MakeWall(textures);
    MakeGrime(textures);
    MakeRipples(textures);
    // Small (6 x 64 x 64 texels) and GL throughout: made on the GL thread as a whole, its faces kept for the cache.
    std::vector<uint8_t> faces;
    RunOnGraphicsThread([&textures, &faces] {
        faces = MakeNormalizationCubeMap(textures);
    });
    RecordTexture(textures.normalizationCubeMap,
                  TextureDescription{GL_TEXTURE_CUBE_MAP, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, CUBE_SIZE, CUBE_SIZE, false, false}, faces.data(),
                  faces.size());
    MakeHalo(textures);
    MakeSteamPuff(textures);
    MakeRippleRing(textures);
    MakeMistNoise(textures);
    FinishTextureCache(textures);
    return true;
}

// The bricks' normal map read half a mipmap level coarser: fewer texels on the walls, where it hardly shows.
void SetTextureBiases(const Textures &textures)
{
    RunOnGraphicsThread([&textures] {
        glBindTexture(GL_TEXTURE_2D, textures.wallNormal);
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_LOD_BIAS, 0.5f);
        glBindTexture(GL_TEXTURE_2D, 0);
    });
}

}  // namespace

bool CreateTextures(Textures &textures)
{
    bool made = true;
    if (LoadTexturesFromCache(textures))
        std::printf("neon_alley: textures loaded from the cache\n");
    else
        made = GenerateTextures(textures);
    if (made)
        SetTextureBiases(textures);
    return made;
}

void DestroyTextures(Textures &textures)
{
    const GLuint names[] = {textures.cobbleDiffuse,   textures.cobbleNormal,         textures.rippleOffsets, textures.wallDiffuse,
                            textures.wallNormal,      textures.grimeDiffuse,         textures.grimeNormal,  textures.neonSigns[0],
                            textures.normalizationCubeMap, textures.haloFlare,       textures.steamPuff,    textures.finaleSign,
                            textures.neonAtlas,       textures.bannerPrints[0],      textures.bannerPrints[1], textures.bannerPrints[2],
                            textures.backingDiffuse, textures.rippleRing,        textures.mistNoise,     textures.puddleMask};
    glDeleteTextures(static_cast<GLsizei>(std::size(names)), names);
    textures = {};
}

}  // namespace neon_alley
