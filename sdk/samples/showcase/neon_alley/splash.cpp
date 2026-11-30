// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The start-up splash (splash.hpp). The letters come from SDL_ttf, one glyph at a time at the screen's size: each
// glyph widened by an outline, less the glyph itself, is its tube; the edge of a narrower outline, softened, is the
// tube's hot core; the tubes at a quarter of the size, blurred, are the glow. The wall and the street are grids whose
// vertex colours carry the neon's light; the street is in perspective from a low camera, its horizon just below the
// letters, hazy at the kerb, with the tubes' light pooling on it. Everything adds light (blending GL_ONE) except the
// wall, the street and the kerb, which are opaque until the fade, and the scanlines and the vignette, which darken.

#include "splash.hpp"

#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_ttf.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <xodk.hpp>
#include <vector>

#include "procedural_textures.hpp"
#include "scene.hpp"
#include "sound.hpp"

namespace neon_alley {

namespace {

using xodk::math::Lerp;

constexpr const char *TITLE_TEXT = "NEON ALLEY";
constexpr const char *SUBTITLE_TEXT = "Built with XODK";
static_assert(sizeof("NEON ALLEY") - 1 == SPLASH_TITLE_LETTERS);
static_assert(sizeof("Built with XODK") - 1 == SPLASH_SUBTITLE_LETTERS);

// The tubes' colours: "NEON" magenta, "ALLEY" cyan, "Built with XODK" toxic green; unlit glass a dark violet.
constexpr Vector3 MAGENTA = {1.0f, 0.16f, 0.72f};
constexpr Vector3 CYAN = {0.12f, 0.86f, 1.0f};
constexpr Vector3 TOXIC_GREEN = {0.35f, 1.0f, 0.25f};
constexpr Vector3 GLASS = {0.08f, 0.065f, 0.11f};
constexpr int SUBTITLE_TUBE = SPLASH_TITLE_LETTERS;

// The geometry at 720 lines (scaled with the screen): the fonts' sizes, the tubes' outlines, the glow's room, the
// title's extra letter spacing (of its size) and its slant (pixels across per pixel up).
constexpr float TITLE_POINTS = 132.0f;
constexpr float SUBTITLE_POINTS = 56.0f;
constexpr float TITLE_OUTLINE = 6.0f;
constexpr float TITLE_CORE_OUTLINE = 3.0f;
constexpr float SUBTITLE_OUTLINE = 4.0f;
constexpr float SUBTITLE_CORE_OUTLINE = 2.0f;
constexpr float TITLE_MARGIN = 28.0f;
constexpr float SUBTITLE_MARGIN = 18.0f;
constexpr float TITLE_TRACKING = 0.1f;
constexpr float SUBTITLE_TRACKING = 0.05f;
constexpr float SLANT = 0.14f;
constexpr float MOST_OF_WIDTH = 0.86f;  // the title's widest share of the screen

// The wet street catches the wall's light like a rough mirror about the kerb, the sheen stretched down this much more
// towards the camera.
constexpr float SHEEN_STRETCH = 1.2f;
// How long the fade takes, and when in it the card has gone.
constexpr float FADE_SECONDS = 1.4f;

Vector3 TubeColor(int tube)
{
    if (tube == SUBTITLE_TUBE)
        return TOXIC_GREEN;
    return tube < 4 ? MAGENTA : CYAN;
}

// The glow's colour: the tube's, deeper and darker.
Vector3 DeepTubeColor(int tube)
{
    Vector3 color = TubeColor(tube);
    return Vector3{color.x * color.x, color.y * color.y, color.z * color.z} * 0.8f;
}

float Between(std::minstd_rand &random, float low, float high)
{
    return std::uniform_real_distribution<float>(low, high)(random);
}

// --- Textures

// Uploads 8-bit luminance (or luminance and alpha) texels: repeating or clamped, mipmapped or not.
GLuint UploadSplashTexture(GLenum format, int width, int height, const std::vector<uint8_t> &texels, bool repeat, bool mipmapped)
{
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    GLint wrap = repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mipmapped ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, mipmapped ? GL_TRUE : GL_FALSE);
    glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(format), width, height, 0, format, GL_UNSIGNED_BYTE, texels.data());
    return texture;
}

uint32_t HashTexel(uint32_t x, uint32_t y, uint32_t seed)
{
    uint32_t hash = x * 0x8DA6B343u ^ y * 0xD8163841u ^ seed * 0xCB1AB31Fu;
    hash ^= hash >> 13;
    hash *= 0x5BD1E995u;
    return hash ^ (hash >> 15);
}

float HashUnit(uint32_t x, uint32_t y, uint32_t seed)
{
    return static_cast<float>(HashTexel(x, y, seed) & 0xFFFFu) / 65535.0f;
}

// Dark, worn bricks (64 x 32 texels each, every other row shifted by half) in mortar, with grime running down.
GLuint MakeBricks()
{
    constexpr int WIDTH = 256;
    constexpr int HEIGHT = 128;
    constexpr int BRICK_WIDTH = 64;
    constexpr int BRICK_HEIGHT = 32;
    constexpr int MORTAR = 3;
    std::vector<uint8_t> texels(WIDTH * HEIGHT);
    for (int y = 0; y < HEIGHT; y++) {
        int row = y / BRICK_HEIGHT;
        for (int x = 0; x < WIDTH; x++) {
            int shifted = (x + (row % 2) * BRICK_WIDTH / 2) % WIDTH;
            int column = shifted / BRICK_WIDTH;
            bool mortar = shifted % BRICK_WIDTH < MORTAR || y % BRICK_HEIGHT < MORTAR;
            float brick = 0.55f + 0.3f * HashUnit(static_cast<uint32_t>(column), static_cast<uint32_t>(row), 7u);
            float grain = 0.12f * (HashUnit(static_cast<uint32_t>(x), static_cast<uint32_t>(y), 11u) - 0.5f);
            float grime = 0.2f * HashUnit(static_cast<uint32_t>(x / 3), 0u, 5u) * (static_cast<float>(y % BRICK_HEIGHT) / BRICK_HEIGHT);
            float value = mortar ? 0.22f + grain * 0.5f : brick + grain - grime;
            texels[static_cast<size_t>(y * WIDTH + x)] = static_cast<uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f);
        }
    }
    return UploadSplashTexture(GL_LUMINANCE, WIDTH, HEIGHT, texels, true, true);
}

// Wet asphalt: fine grain over larger, smoother patches (the puddles shine where it is brighter).
GLuint MakeAsphalt()
{
    constexpr int SIZE = 128;
    std::vector<uint8_t> texels(SIZE * SIZE);
    for (int y = 0; y < SIZE; y++) {
        for (int x = 0; x < SIZE; x++) {
            float grain = HashUnit(static_cast<uint32_t>(x), static_cast<uint32_t>(y), 3u);
            float patch = HashUnit(static_cast<uint32_t>(x / 16), static_cast<uint32_t>(y / 16), 9u);
            float value = 0.45f + 0.35f * grain * grain + 0.25f * patch;
            texels[static_cast<size_t>(y * SIZE + x)] = static_cast<uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f);
        }
    }
    return UploadSplashTexture(GL_LUMINANCE, SIZE, SIZE, texels, true, true);
}

// A soft round spot (the glow under the meter, the haze) or a thin ring (a raindrop's ripple), white with the shape in
// alpha, 64 x 64.
GLuint MakeRound(bool ring)
{
    constexpr int SIZE = 64;
    std::vector<uint8_t> texels(SIZE * SIZE * 2);
    for (int y = 0; y < SIZE; y++) {
        for (int x = 0; x < SIZE; x++) {
            float dx = (static_cast<float>(x) + 0.5f) / (SIZE / 2) - 1.0f;
            float dy = (static_cast<float>(y) + 0.5f) / (SIZE / 2) - 1.0f;
            float radius = std::sqrt(dx * dx + dy * dy);
            float alpha = 0.0f;
            if (ring) {
                float offRing = (radius - 0.8f) / 0.1f;
                alpha = radius < 1.0f ? std::exp(-offRing * offRing) : 0.0f;
            } else {
                alpha = std::exp(-radius * radius * 4.0f) * std::clamp((1.0f - radius) * 4.0f, 0.0f, 1.0f);
            }
            size_t index = static_cast<size_t>(y * SIZE + x) * 2;
            texels[index] = 255;
            texels[index + 1] = static_cast<uint8_t>(alpha * 255.0f);
        }
    }
    return UploadSplashTexture(GL_LUMINANCE_ALPHA, SIZE, SIZE, texels, false, false);
}

// Scanlines: every fourth row dark, the one above it a little (alpha), repeating down the screen.
GLuint MakeScanlines()
{
    constexpr int WIDTH = 64;
    constexpr int HEIGHT = 4;
    constexpr uint8_t ROW_ALPHAS[HEIGHT] = {0, 0, 40, 110};
    std::vector<uint8_t> texels(WIDTH * HEIGHT * 2);
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            texels[static_cast<size_t>(y * WIDTH + x) * 2] = 0;
            texels[static_cast<size_t>(y * WIDTH + x) * 2 + 1] = ROW_ALPHAS[y];
        }
    }
    GLuint texture = UploadSplashTexture(GL_LUMINANCE_ALPHA, WIDTH, HEIGHT, texels, true, false);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    return texture;
}

// --- The letters' atlas

// A glyph's coverage (0 to 1) in rows from the top.
struct Coverage {
    int width = 0;
    int height = 0;
    std::vector<float> values;

    float At(int x, int y) const
    {
        if (x < 0 || y < 0 || x >= width || y >= height)
            return 0.0f;
        return values[static_cast<size_t>(y * width + x)];
    }
};

Coverage RenderCoverage(TTF_Font *font, uint32_t character)
{
    Coverage coverage;
    SDL_Surface *glyph = TTF_RenderGlyph_Blended(font, character, SDL_Color{255, 255, 255, 255});
    if (glyph == nullptr)
        return coverage;
    SDL_Surface *converted = SDL_ConvertSurface(glyph, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(glyph);
    if (converted == nullptr)
        return coverage;
    coverage.width = converted->w;
    coverage.height = converted->h;
    coverage.values.resize(static_cast<size_t>(converted->w * converted->h));
    for (int y = 0; y < converted->h; y++) {
        const uint8_t *row = static_cast<const uint8_t *>(converted->pixels) + static_cast<ptrdiff_t>(y) * converted->pitch;
        for (int x = 0; x < converted->w; x++)
            coverage.values[static_cast<size_t>(y * converted->w + x)] = static_cast<float>(row[x * 4 + 3]) / 255.0f;
    }
    SDL_DestroySurface(converted);
    return coverage;
}

// A glyph as filled, widened by the tube's outline and by the core's.
struct GlyphShapes {
    Coverage filled;
    Coverage tube;
    Coverage core;
    int tubeOutline;
    int coreOutline;
};

// One font's glyphs for the characters of text, each once, appended to shapes and characters.
void RenderShapes(TTF_Font *font, const char *text, int tubeOutline, int coreOutline, std::vector<GlyphShapes> &shapes, std::vector<uint32_t> &characters)
{
    size_t first = shapes.size();
    for (const char *character = text; *character != '\0'; character++) {
        uint32_t code = static_cast<unsigned char>(*character);
        if (code == ' ' || std::find(characters.begin() + static_cast<ptrdiff_t>(first), characters.end(), code) != characters.end())
            continue;
        characters.push_back(code);
        shapes.push_back(GlyphShapes{});
        shapes.back().tubeOutline = tubeOutline;
        shapes.back().coreOutline = coreOutline;
    }
    // An outline change empties SDL_ttf's glyph cache: each outline once, for every glyph.
    TTF_SetFontOutline(font, 0);
    for (size_t index = first; index < shapes.size(); index++)
        shapes[index].filled = RenderCoverage(font, characters[index]);
    TTF_SetFontOutline(font, tubeOutline);
    for (size_t index = first; index < shapes.size(); index++)
        shapes[index].tube = RenderCoverage(font, characters[index]);
    TTF_SetFontOutline(font, coreOutline);
    for (size_t index = first; index < shapes.size(); index++)
        shapes[index].core = RenderCoverage(font, characters[index]);
    TTF_SetFontOutline(font, 0);
}

int NextPowerOfTwo(int value)
{
    int power = 1;
    while (power < value)
        power *= 2;
    return power;
}

// Writes a cell's tube (upper half of the atlas) and core (lower half): the tube is the widened glyph less the glyph;
// the core is the edge of the narrower widening, softened by a 3 x 3 box and kept inside the tube.
void BakeCell(std::vector<uint8_t> &atlas, int atlasWidth, int coreOffset, const SplashCell &cell, const GlyphShapes &shape)
{
    std::vector<float> edge(static_cast<size_t>(cell.width * cell.height));
    for (int y = 0; y < cell.height; y++) {
        for (int x = 0; x < cell.width; x++) {
            int glyphX = x - cell.margin;
            int glyphY = y - cell.margin;
            float filled = shape.filled.At(glyphX, glyphY);
            float tube = std::clamp(shape.tube.At(glyphX + shape.tubeOutline, glyphY + shape.tubeOutline) - filled, 0.0f, 1.0f);
            edge[static_cast<size_t>(y * cell.width + x)] = shape.core.At(glyphX + shape.coreOutline, glyphY + shape.coreOutline);
            size_t index = static_cast<size_t>((cell.y + y) * atlasWidth + cell.x + x) * 2;
            atlas[index + 1] = static_cast<uint8_t>(tube * 255.0f);
        }
    }
    for (int y = 1; y + 1 < cell.height; y++) {
        for (int x = 1; x + 1 < cell.width; x++) {
            float sum = 0.0f;
            for (int dy = -1; dy <= 1; dy++) {
                for (int dx = -1; dx <= 1; dx++)
                    sum += edge[static_cast<size_t>((y + dy) * cell.width + x + dx)];
            }
            float soft = sum / 9.0f;
            size_t tubeIndex = static_cast<size_t>((cell.y + y) * atlasWidth + cell.x + x) * 2;
            float tube = static_cast<float>(atlas[tubeIndex + 1]) / 255.0f;
            float core = std::clamp(5.0f * soft * (1.0f - soft), 0.0f, 1.0f) * tube;
            atlas[static_cast<size_t>((coreOffset + cell.y + y) * atlasWidth + cell.x + x) * 2 + 1] = static_cast<uint8_t>(core * 255.0f);
        }
    }
}

// One pass of a box blur of radius 2 along x or y.
void BlurGlow(std::vector<float> &glow, int width, int height, bool alongX)
{
    std::vector<float> blurred(glow.size());
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            float sum = 0.0f;
            for (int offset = -2; offset <= 2; offset++) {
                int sampleX = alongX ? x + offset : x;
                int sampleY = alongX ? y : y + offset;
                if (sampleX >= 0 && sampleY >= 0 && sampleX < width && sampleY < height)
                    sum += glow[static_cast<size_t>(sampleY * width + sampleX)];
            }
            blurred[static_cast<size_t>(y * width + x)] = sum / 5.0f;
        }
    }
    glow = std::move(blurred);
}

// The glow: the atlas's tubes at a quarter of the size, blurred twice each way and brought up to full strength.
GLuint MakeGlow(const std::vector<uint8_t> &atlas, int atlasWidth, int tubeHeight)
{
    int width = atlasWidth / 4;
    int height = tubeHeight / 4;
    std::vector<float> glow(static_cast<size_t>(width * height));
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            float sum = 0.0f;
            for (int dy = 0; dy < 4; dy++) {
                for (int dx = 0; dx < 4; dx++)
                    sum += static_cast<float>(atlas[static_cast<size_t>((y * 4 + dy) * atlasWidth + x * 4 + dx) * 2 + 1]);
            }
            glow[static_cast<size_t>(y * width + x)] = sum / (16.0f * 255.0f);
        }
    }
    for (int pass = 0; pass < 2; pass++) {
        BlurGlow(glow, width, height, true);
        BlurGlow(glow, width, height, false);
    }
    float peak = std::max(0.001f, *std::max_element(glow.begin(), glow.end()));
    std::vector<uint8_t> texels(static_cast<size_t>(width * height) * 2);
    for (size_t index = 0; index < glow.size(); index++) {
        texels[index * 2] = 255;
        texels[index * 2 + 1] = static_cast<uint8_t>(std::pow(std::min(1.0f, glow[index] / peak), 0.8f) * 255.0f);
    }
    return UploadSplashTexture(GL_LUMINANCE_ALPHA, width, height, texels, false, false);
}

// Packs the glyphs' cells in rows into the atlas (1024 texels wide; the tubes in the upper half, the cores at the same
// places in the lower half) and makes the atlas's and the glow's textures.
void MakeAtlas(Splash &splash, const std::vector<GlyphShapes> &shapes, const std::vector<uint32_t> &characters, const std::vector<int> &advances,
               size_t subtitleFirst, int titleMargin, int subtitleMargin)
{
    constexpr int ATLAS_WIDTH = 1024;
    int penX = 0;
    int penY = 0;
    int rowHeight = 0;
    splash.cellCount = 0;
    for (size_t index = 0; index < shapes.size() && splash.cellCount < SPLASH_CELLS; index++) {
        bool subtitle = index >= subtitleFirst;
        int margin = subtitle ? subtitleMargin : titleMargin;
        SplashCell cell{characters[index], subtitle, 0, 0, shapes[index].filled.width + 2 * margin, shapes[index].filled.height + 2 * margin, margin,
                        advances[index]};
        if (penX + cell.width > ATLAS_WIDTH) {
            penX = 0;
            penY += rowHeight;
            rowHeight = 0;
        }
        // Cells start on a multiple of 4 texels, so the glow's quarter-size texels line up with them.
        cell.x = penX;
        cell.y = penY;
        penX += (cell.width + 3) / 4 * 4;
        rowHeight = std::max(rowHeight, (cell.height + 3) / 4 * 4);
        splash.cells[static_cast<size_t>(splash.cellCount++)] = cell;
    }
    int tubeHeight = NextPowerOfTwo(penY + rowHeight);
    splash.atlasWidth = ATLAS_WIDTH;
    splash.atlasHeight = tubeHeight * 2;
    std::vector<uint8_t> atlas(static_cast<size_t>(splash.atlasWidth * splash.atlasHeight) * 2);
    for (size_t index = 0; index < atlas.size(); index += 2)
        atlas[index] = 255;
    for (int index = 0; index < splash.cellCount; index++)
        BakeCell(atlas, ATLAS_WIDTH, tubeHeight, splash.cells[static_cast<size_t>(index)], shapes[static_cast<size_t>(index)]);
    splash.tubeAtlas = UploadSplashTexture(GL_LUMINANCE_ALPHA, splash.atlasWidth, splash.atlasHeight, atlas, false, false);
    splash.glowTexture = MakeGlow(atlas, ATLAS_WIDTH, tubeHeight);
}

int FindCell(const Splash &splash, uint32_t character, bool subtitle)
{
    for (int index = 0; index < splash.cellCount; index++) {
        const SplashCell &cell = splash.cells[static_cast<size_t>(index)];
        if (cell.character == character && cell.subtitle == subtitle)
            return index;
    }
    return -1;
}

// Places a line of text centred across the screen with its glyphs' tops at top; returns the line's height (pixels).
float PlaceLine(Splash &splash, const char *text, bool subtitle, int firstLetter, float top, float tracking, float spaceAdvance)
{
    float scale = splash.letterScale;
    float width = 0.0f;
    float height = 0.0f;
    size_t length = std::strlen(text);
    for (size_t index = 0; index < length; index++) {
        int cell = FindCell(splash, static_cast<unsigned char>(text[index]), subtitle);
        width += cell >= 0 ? static_cast<float>(splash.cells[static_cast<size_t>(cell)].advance) * scale : spaceAdvance;
        if (cell >= 0)
            height = std::max(height, static_cast<float>(splash.cells[static_cast<size_t>(cell)].height - 2 * splash.cells[static_cast<size_t>(cell)].margin));
        if (index + 1 < length)
            width += tracking;
    }
    height *= scale;
    // The slant leans the tops to the right: half of it back keeps the line centred.
    float penX = (static_cast<float>(splash.screenWidth) - width) * 0.5f - SLANT * height * 0.5f;
    for (size_t index = 0; index < length; index++) {
        int cell = FindCell(splash, static_cast<unsigned char>(text[index]), subtitle);
        SplashLetter &letter = splash.letters[static_cast<size_t>(firstLetter) + index];
        letter.cell = cell;
        letter.tube = subtitle ? SUBTITLE_TUBE : static_cast<int>(index);
        if (cell >= 0) {
            float margin = static_cast<float>(splash.cells[static_cast<size_t>(cell)].margin) * scale;
            letter.x = penX - margin;
            letter.y = top - margin;
            penX += static_cast<float>(splash.cells[static_cast<size_t>(cell)].advance) * scale;
        } else {
            penX += spaceAdvance;
        }
        penX += tracking;
    }
    return height;
}

// --- The tubes

void StartTubes(Splash &splash)
{
    int order = 0;
    for (int tube = 0; tube < SPLASH_TITLE_LETTERS; tube++) {
        SplashTube &state = splash.tubes[static_cast<size_t>(tube)];
        state = {};
        if (TITLE_TEXT[tube] == ' ') {
            state.struck = true;
            state.dead = true;
            continue;
        }
        state.strikeAt = 0.2f + 0.12f * static_cast<float>(order++) + Between(splash.random, 0.0f, 0.06f);
        state.stutterSeconds = Between(splash.random, 0.12f, 0.32f);
        // The last N of NEON and the E of ALLEY are the bad tubes.
        state.bad = tube == 3 || tube == 8;
        if (state.bad)
            state.stutterSeconds += 0.3f;
        state.nextFault = Between(splash.random, 1.0f, 2.5f);
    }
    SplashTube &subtitle = splash.tubes[SUBTITLE_TUBE];
    subtitle = {};
    subtitle.strikeAt = 1.5f;
    subtitle.stutterSeconds = 0.45f;
    subtitle.nextFault = 1000.0f;
}

// Moves a stutter on: the tube switches on and off at random, crackling now and then as it does.
void Stutter(SplashTube &tube, std::minstd_rand &random, float seconds, float crackle, int &crackles)
{
    tube.flickerLeft -= seconds;
    if (tube.flickerLeft <= 0.0f) {
        tube.flickerOn = !tube.flickerOn;
        tube.flickerLeft = Between(random, 0.015f, tube.flickerOn ? 0.09f : 0.06f);
        tube.flickerLevel = Between(random, 0.3f, 0.95f);
        if (tube.flickerOn && crackles < 3 && Between(random, 0.0f, 1.0f) < 0.45f) {
            PlayCrackle(crackle);
            crackles++;
        }
    }
    tube.level = tube.flickerOn ? tube.flickerLevel : 0.02f;
}

// Returns true when a bad tube's dropout starts (the picture may glitch with it).
bool UpdateTube(Splash &splash, SplashTube &tube, float seconds, int &crackles)
{
    if (tube.dead) {
        tube.level = 0.0f;
        return false;
    }
    if (splash.fadeSeconds >= tube.dieAt && splash.fadeSeconds >= 0.0f) {
        if (splash.fadeSeconds < tube.dieAt + 0.22f) {
            Stutter(tube, splash.random, seconds, 0.5f, crackles);
            return false;
        }
        tube.dead = true;
        tube.level = 0.0f;
        PlayCrackle(0.7f);
        crackles++;
        return false;
    }
    float since = splash.ignitionSeconds - tube.strikeAt;
    if (splash.ignitionSeconds < 0.0f || since < 0.0f) {
        tube.level = 0.0f;
        return false;
    }
    if (!tube.struck) {
        if (since < tube.stutterSeconds) {
            Stutter(tube, splash.random, seconds, 0.3f, crackles);
            return false;
        }
        tube.struck = true;
        tube.overshoot = 0.5f;
        PlayPop();
    }
    tube.overshoot *= std::exp(-seconds / 0.18f);
    bool faultStarted = false;
    if (tube.bad) {
        tube.nextFault -= seconds;
        if (tube.nextFault <= 0.0f && tube.faultLeft <= 0.0f) {
            tube.faultLeft = Between(splash.random, 0.12f, 0.5f);
            tube.nextFault = Between(splash.random, 1.6f, 4.0f);
            faultStarted = true;
        }
    }
    if (tube.faultLeft > 0.0f) {
        tube.faultLeft -= seconds;
        Stutter(tube, splash.random, seconds, 0.55f, crackles);
        return faultStarted;
    }
    // A lit tube shimmers a little, a bad one more.
    float shimmer = tube.bad ? 0.1f : 0.04f;
    tube.level = (1.0f + tube.overshoot) * (1.0f - shimmer + shimmer * Between(splash.random, 0.0f, 1.0f));
    return faultStarted;
}

// --- The neon's light on the wall

// How much of each tube's light reaches each of the wall's grid points: each letter a soft source at its middle,
// falling off with distance.
void FindLightReach(Splash &splash)
{
    float reach = 0.3f * static_cast<float>(splash.screenHeight);
    for (int row = 0; row <= SPLASH_LIGHT_ROWS; row++) {
        for (int column = 0; column <= SPLASH_LIGHT_COLUMNS; column++) {
            float x = static_cast<float>(splash.screenWidth) * static_cast<float>(column) / SPLASH_LIGHT_COLUMNS;
            float y = splash.kerb * static_cast<float>(row) / SPLASH_LIGHT_ROWS;
            std::array<float, SPLASH_TUBES> &point = splash.lightReach[static_cast<size_t>(row * (SPLASH_LIGHT_COLUMNS + 1) + column)];
            point.fill(0.0f);
            for (const SplashLetter &letter : splash.letters) {
                if (letter.cell < 0)
                    continue;
                const SplashCell &cell = splash.cells[static_cast<size_t>(letter.cell)];
                float dx = (x - letter.x - static_cast<float>(cell.width) * splash.letterScale * 0.5f) / reach;
                float dy = (y - letter.y - static_cast<float>(cell.height) * splash.letterScale * 0.5f) / reach;
                float weight = letter.tube == SUBTITLE_TUBE ? 0.12f : 0.3f;
                point[static_cast<size_t>(letter.tube)] += weight / (1.0f + 6.0f * (dx * dx + dy * dy));
            }
        }
    }
}

void LightWall(Splash &splash)
{
    std::array<Vector3, SPLASH_TUBES> tubeLight{};
    for (int tube = 0; tube < SPLASH_TUBES; tube++)
        tubeLight[static_cast<size_t>(tube)] = TubeColor(tube) * std::min(1.0f, splash.tubes[static_cast<size_t>(tube)].level);
    for (int point = 0; point < SPLASH_LIGHT_POINTS; point++) {
        Vector3 light{0.0f, 0.0f, 0.0f};
        for (int tube = 0; tube < SPLASH_TUBES; tube++)
            light += tubeLight[static_cast<size_t>(tube)] * splash.lightReach[static_cast<size_t>(point)][static_cast<size_t>(tube)];
        splash.wallLight[static_cast<size_t>(point)] = light;
    }
}

// --- Rain, ripples and glitches

void DropRain(Splash &splash, SplashDrop &drop, bool anywhere)
{
    float width = static_cast<float>(splash.screenWidth);
    float height = static_cast<float>(splash.screenHeight);
    drop.depth = Between(splash.random, 0.0f, 1.0f);
    drop.speed = (0.9f + 1.4f * drop.depth) * height;
    float street = height - splash.kerb;
    drop.lands = splash.kerb + street * (0.03f + 0.97f * std::pow(drop.depth, 1.4f)) * Between(splash.random, 0.75f, 1.0f);
    drop.x = Between(splash.random, -0.05f * width, 1.2f * width);
    drop.y = anywhere ? Between(splash.random, -0.3f * height, drop.lands) : Between(splash.random, -0.3f * height, -0.02f * height);
}

void MoveRain(Splash &splash, float seconds)
{
    for (SplashDrop &drop : splash.rain) {
        drop.y += drop.speed * seconds;
        drop.x -= 0.12f * drop.speed * seconds;
        if (drop.y < drop.lands)
            continue;
        SplashRipple &ripple = splash.ripples[static_cast<size_t>(splash.nextRipple)];
        splash.nextRipple = (splash.nextRipple + 1) % SPLASH_RIPPLES;
        float nearness = (drop.lands - splash.eyeLevel) / (static_cast<float>(splash.screenHeight) - splash.eyeLevel);
        ripple = SplashRipple{drop.x, drop.lands, 0.0f, Between(splash.random, 0.35f, 0.6f), 34.0f * nearness * splash.letterScale};
        DropRain(splash, drop, false);
    }
    for (SplashRipple &ripple : splash.ripples)
        ripple.age += seconds;
}

void StartGlitch(Splash &splash, bool big)
{
    float width = static_cast<float>(splash.screenWidth);
    float height = static_cast<float>(splash.screenHeight);
    float roll = Between(splash.random, 0.0f, 1.0f);
    if (big || roll < 0.65f) {
        splash.tearLeft = big ? 0.22f : Between(splash.random, 0.06f, 0.16f);
        splash.tearTop = Between(splash.random, splash.titleTop - 0.02f * height, splash.titleBottom);
        splash.tearHeight = Between(splash.random, 0.015f, big ? 0.12f : 0.07f) * height;
        splash.tearShift = Between(splash.random, 0.01f, big ? 0.06f : 0.035f) * width * (Between(splash.random, 0.0f, 1.0f) < 0.5f ? -1.0f : 1.0f);
    }
    if (big || roll > 0.45f) {
        splash.splitLeft = big ? 0.25f : Between(splash.random, 0.08f, 0.2f);
        splash.splitShift = Between(splash.random, 3.0f, big ? 12.0f : 8.0f) * splash.letterScale;
    }
    if (big || Between(splash.random, 0.0f, 1.0f) < 0.5f) {
        splash.blocksLeft = Between(splash.random, 0.05f, 0.12f);
        for (SplashBlock &block : splash.blocks) {
            block.x = Between(splash.random, 0.1f, 0.9f) * width;
            block.y = Between(splash.random, splash.titleTop, splash.kerb + 0.15f * height);
            block.width = Between(splash.random, 0.01f, 0.08f) * width;
            block.height = Between(splash.random, 0.004f, 0.025f) * height;
            block.tube = static_cast<int>(Between(splash.random, 0.0f, static_cast<float>(SPLASH_TUBES) - 0.01f));
        }
    }
}

void MoveGlitches(Splash &splash, float seconds)
{
    splash.tearLeft -= seconds;
    splash.splitLeft -= seconds;
    splash.blocksLeft -= seconds;
    // A torn band jumps about while it lasts.
    if (splash.tearLeft > 0.0f)
        splash.tearShift *= Between(splash.random, 0.7f, 1.3f);
    splash.nextGlitch -= seconds;
    if (splash.nextGlitch > 0.0f || splash.ignitionSeconds < 0.6f)
        return;
    StartGlitch(splash, false);
    splash.nextGlitch = Between(splash.random, 1.3f, 3.8f);
}

// --- Batches

// The splash's vertices are gathered in an array and drawn with one glDrawArrays a batch, as a GL call for each
// vertex's colour, texture coordinates and position would cost the loading threads a large share of the CPU.
struct BatchVertex {
    float x;
    float y;
    float s;
    float t;
    float color[4];
};

// The batch being gathered: its primitive, its vertices, and the colour and texture coordinates the next vertex takes.
GLenum batchMode = GL_QUADS;
std::vector<BatchVertex> batchVertices;
BatchVertex nextVertex{};

void BeginBatch(GLenum mode)
{
    batchMode = mode;
    batchVertices.clear();
}

void SetColor(Vector3 color, float alpha)
{
    nextVertex.color[0] = std::min(color.x, 1.0f);
    nextVertex.color[1] = std::min(color.y, 1.0f);
    nextVertex.color[2] = std::min(color.z, 1.0f);
    nextVertex.color[3] = alpha;
}

void SetTexCoord(float s, float t)
{
    nextVertex.s = s;
    nextVertex.t = t;
}

void AddVertex(float x, float y)
{
    nextVertex.x = x;
    nextVertex.y = y;
    batchVertices.push_back(nextVertex);
}

void EndBatch()
{
    if (batchVertices.empty())
        return;
    const BatchVertex *first = batchVertices.data();
    glClientActiveTexture(GL_TEXTURE0);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(2, GL_FLOAT, sizeof(BatchVertex), &first->x);
    glTexCoordPointer(2, GL_FLOAT, sizeof(BatchVertex), &first->s);
    glColorPointer(4, GL_FLOAT, sizeof(BatchVertex), first->color);
    glDrawArrays(batchMode, 0, static_cast<GLsizei>(batchVertices.size()));
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
}

// --- Drawing

// The neon's light on a point of the wall, from its grid (the street's points ask for their mirror image's).
Vector3 NeonLight(const Splash &splash, float x, float y)
{
    float column = std::clamp(x / static_cast<float>(splash.screenWidth), 0.0f, 1.0f) * SPLASH_LIGHT_COLUMNS;
    float row = std::clamp(y / splash.kerb, 0.0f, 1.0f) * SPLASH_LIGHT_ROWS;
    int left = std::min(static_cast<int>(column), SPLASH_LIGHT_COLUMNS - 1);
    int top = std::min(static_cast<int>(row), SPLASH_LIGHT_ROWS - 1);
    float across = column - static_cast<float>(left);
    float down = row - static_cast<float>(top);
    auto at = [&splash](int pointColumn, int pointRow) {
        return splash.wallLight[static_cast<size_t>(pointRow * (SPLASH_LIGHT_COLUMNS + 1) + pointColumn)];
    };
    Vector3 upper = Lerp(at(left, top), at(left + 1, top), across);
    Vector3 lower = Lerp(at(left, top + 1), at(left + 1, top + 1), across);
    return Lerp(upper, lower, down);
}

void UseTexture(GLuint texture)
{
    if (texture == 0) {
        glDisable(GL_TEXTURE_2D);
        return;
    }
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
}

void AddLight()
{
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
}

void Cover()
{
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

// The wall above the kerb, its bricks lit by the neon (a 16 x 8 grid of vertex colours), opaque times opacity.
void DrawWall(const Splash &splash, float opacity)
{
    constexpr int COLUMNS = 16;
    constexpr int ROWS = 8;
    constexpr Vector3 WALL_DARK = {0.03f, 0.026f, 0.045f};
    float width = static_cast<float>(splash.screenWidth);
    float tile = 256.0f * splash.letterScale;
    UseTexture(splash.brickTexture);
    Cover();
    BeginBatch(GL_QUADS);
    for (int row = 0; row < ROWS; row++) {
        for (int column = 0; column < COLUMNS; column++) {
            const int corners[4][2] = {{column, row}, {column, row + 1}, {column + 1, row + 1}, {column + 1, row}};
            for (const auto &corner : corners) {
                float x = width * static_cast<float>(corner[0]) / COLUMNS;
                float y = splash.kerb * static_cast<float>(corner[1]) / ROWS;
                // Darker towards the top, where the light falls off into the night.
                float height = 0.45f + 0.55f * y / splash.kerb;
                SetColor((WALL_DARK + NeonLight(splash, x, y) * 0.9f) * height, opacity);
                SetTexCoord(x / tile, y / (tile * 0.5f));
                AddVertex(x, y);
            }
        }
    }
    EndBatch();
}

// The point of the wall whose light a point of the street catches.
float MirroredOnWall(const Splash &splash, float streetY)
{
    return splash.kerb - (streetY - splash.kerb) / SHEEN_STRETCH;
}

// How far into the street a height on the screen is, from 1 at the kerb down to the camera's feet (the street seen
// from a low camera: its horizon at eye level, a little below the letters).
float StreetDistance(const Splash &splash, float y)
{
    return (splash.kerb - splash.eyeLevel) / std::max(y - splash.eyeLevel, 1.0f);
}

// The joints between the street's paving slabs, wet and catching the neon: across the street at even steps of
// distance (closer together towards the kerb) and along it, converging on the horizon's middle; they fade into the
// haze at the kerb.
void DrawPavingJoints(const Splash &splash, float opacity)
{
    constexpr int ALONG = 13;
    constexpr float SLAB_DEPTH = 0.16f;  // of the distance from the camera to the kerb
    float width = static_cast<float>(splash.screenWidth);
    float height = static_cast<float>(splash.screenHeight);
    float nearest = StreetDistance(splash, height);
    float middle = width * 0.5f;
    float spacing = 0.13f * width;
    auto jointColor = [&splash](float x, float y) {
        return Vector3{0.05f, 0.05f, 0.065f} + NeonLight(splash, x, MirroredOnWall(splash, y)) * 0.9f;
    };
    UseTexture(0);
    AddLight();
    BeginBatch(GL_LINES);
    for (float distance = 1.0f - SLAB_DEPTH; distance > nearest; distance -= SLAB_DEPTH) {
        float y = splash.eyeLevel + (splash.kerb - splash.eyeLevel) / distance;
        float alpha = opacity * (1.0f - distance);
        for (int segment = 0; segment < 8; segment++) {
            float left = width * static_cast<float>(segment) / 8.0f;
            float right = width * static_cast<float>(segment + 1) / 8.0f;
            SetColor(jointColor(left, y), alpha);
            AddVertex(left, y);
            SetColor(jointColor(right, y), alpha);
            AddVertex(right, y);
        }
    }
    for (int joint = 0; joint < ALONG; joint++) {
        float offset = (static_cast<float>(joint) - (ALONG - 1) * 0.5f) * spacing;
        float farX = middle + offset;
        float nearX = middle + offset / nearest;
        SetColor(jointColor(farX, splash.kerb), 0.0f);
        AddVertex(farX, splash.kerb);
        SetColor(jointColor(nearX, height), 0.9f * opacity);
        AddVertex(nearX, height);
    }
    EndBatch();
}

// The street from the kerb to the camera's feet, in perspective: the asphalt's grain grows towards the camera and
// fades into haze at the kerb, and the wall's neon lies on it, brightest at grazing angles (far off).
void DrawStreet(const Splash &splash, float opacity)
{
    constexpr int COLUMNS = 12;
    constexpr int ROWS = 10;
    constexpr Vector3 STREET_DARK = {0.01f, 0.01f, 0.018f};
    constexpr Vector3 HAZE = {0.04f, 0.035f, 0.065f};
    float width = static_cast<float>(splash.screenWidth);
    float height = static_cast<float>(splash.screenHeight);
    float street = height - splash.kerb;
    UseTexture(splash.asphaltTexture);
    Cover();
    BeginBatch(GL_QUADS);
    for (int row = 0; row < ROWS; row++) {
        for (int column = 0; column < COLUMNS; column++) {
            const int corners[4][2] = {{column, row}, {column, row + 1}, {column + 1, row + 1}, {column + 1, row}};
            for (const auto &corner : corners) {
                float x = width * static_cast<float>(corner[0]) / COLUMNS;
                float y = splash.kerb + street * static_cast<float>(corner[1]) / ROWS;
                float distance = StreetDistance(splash, y);
                Vector3 light = NeonLight(splash, x, MirroredOnWall(splash, y));
                Vector3 haze = HAZE + NeonLight(splash, x, splash.kerb) * 0.35f;
                Vector3 color = Lerp(STREET_DARK, haze, 0.85f * distance * distance) + light * (0.2f + 0.8f * distance);
                SetColor(color, opacity);
                SetTexCoord((x - width * 0.5f) / height * distance * 4.0f, distance * 9.0f);
                AddVertex(x, y);
            }
        }
    }
    EndBatch();
    DrawPavingJoints(splash, opacity);
}

// Where the wall meets the street: the bricks darkened by the wet over their last stretch, the kerb's stone with its
// wet edge catching the neon, the dark gutter below it with a thin line of water, and a low haze over all of it.
void DrawKerb(const Splash &splash, float opacity)
{
    constexpr int SEGMENTS = 12;
    constexpr Vector3 BLACK = {0.0f, 0.0f, 0.0f};
    constexpr Vector3 STONE = {0.05f, 0.05f, 0.065f};
    float width = static_cast<float>(splash.screenWidth);
    float height = static_cast<float>(splash.screenHeight);
    float kerbTop = splash.kerb - 0.012f * height;
    float wetTop = splash.kerb - 0.07f * height;
    float gutterBottom = splash.kerb + 0.03f * height;
    float hazeTop = splash.kerb - 0.13f * height;
    float hazeBottom = splash.kerb + 0.1f * height;
    UseTexture(0);
    Cover();
    BeginBatch(GL_QUADS);
    for (int segment = 0; segment < SEGMENTS; segment++) {
        float left = width * static_cast<float>(segment) / SEGMENTS;
        float right = width * static_cast<float>(segment + 1) / SEGMENTS;
        // The wet bricks.
        SetColor(BLACK, 0.0f);
        AddVertex(left, wetTop);
        SetColor(BLACK, 0.45f * opacity);
        AddVertex(left, kerbTop);
        AddVertex(right, kerbTop);
        SetColor(BLACK, 0.0f);
        AddVertex(right, wetTop);
        // The kerb's stone.
        SetColor(STONE + NeonLight(splash, left, splash.kerb) * 0.45f, opacity);
        AddVertex(left, kerbTop);
        AddVertex(left, splash.kerb);
        SetColor(STONE + NeonLight(splash, right, splash.kerb) * 0.45f, opacity);
        AddVertex(right, splash.kerb);
        AddVertex(right, kerbTop);
        // The gutter's shadow.
        SetColor(BLACK, 0.75f * opacity);
        AddVertex(left, splash.kerb);
        SetColor(BLACK, 0.0f);
        AddVertex(left, gutterBottom);
        AddVertex(right, gutterBottom);
        SetColor(BLACK, 0.75f * opacity);
        AddVertex(right, splash.kerb);
    }
    EndBatch();

    // The kerb's wet edge and the water in the gutter: lines that catch the neon.
    AddLight();
    BeginBatch(GL_LINES);
    const float edges[2][2] = {{kerbTop, 1.4f}, {splash.kerb + 0.008f * height, 0.8f}};
    for (const auto &edge : edges) {
        for (int segment = 0; segment < SEGMENTS; segment++) {
            for (int end = 0; end < 2; end++) {
                float x = width * static_cast<float>(segment + end) / SEGMENTS;
                SetColor(Vector3{0.04f, 0.04f, 0.055f} + NeonLight(splash, x, splash.kerb) * edge[1], opacity);
                AddVertex(x, edge[0]);
            }
        }
    }
    EndBatch();

    // The haze: thickest at the kerb, lit by the neon above it.
    BeginBatch(GL_QUADS);
    for (int segment = 0; segment < SEGMENTS; segment++) {
        float left = width * static_cast<float>(segment) / SEGMENTS;
        float right = width * static_cast<float>(segment + 1) / SEGMENTS;
        Vector3 leftHaze = Vector3{0.02f, 0.02f, 0.035f} + NeonLight(splash, left, hazeTop) * 0.3f;
        Vector3 rightHaze = Vector3{0.02f, 0.02f, 0.035f} + NeonLight(splash, right, hazeTop) * 0.3f;
        const float bands[2][2] = {{hazeTop, splash.kerb}, {splash.kerb, hazeBottom}};
        for (int band = 0; band < 2; band++) {
            float topAlpha = band == 0 ? 0.0f : opacity;
            float bottomAlpha = band == 0 ? opacity : 0.0f;
            SetColor(leftHaze, topAlpha);
            AddVertex(left, bands[band][0]);
            SetColor(leftHaze, bottomAlpha);
            AddVertex(left, bands[band][1]);
            SetColor(rightHaze, bottomAlpha);
            AddVertex(right, bands[band][1]);
            SetColor(rightHaze, topAlpha);
            AddVertex(right, bands[band][0]);
        }
    }
    EndBatch();
}

// A quad of a letter: the screen box (left, top, right, bottom) slanted about bottom, the texture box (s0, t0, s1, t1),
// and, when the torn band crosses it, cut there with the band shifted.
void EmitLetterQuad(const Splash &splash, float left, float top, float right, float bottom, float s0, float t0, float s1, float t1, float offsetX)
{
    float cuts[4] = {top, top, bottom, bottom};
    int pieces = 1;
    float tearBottom = splash.tearTop + splash.tearHeight;
    if (splash.tearLeft > 0.0f && splash.tearTop < bottom && tearBottom > top) {
        cuts[1] = std::max(top, splash.tearTop);
        cuts[2] = std::min(bottom, tearBottom);
        cuts[3] = bottom;
        pieces = 3;
    } else {
        cuts[1] = bottom;
    }
    for (int piece = 0; piece < pieces; piece++) {
        float pieceTop = cuts[piece];
        float pieceBottom = cuts[piece + 1];
        if (pieceBottom <= pieceTop)
            continue;
        float shift = offsetX + (pieces == 3 && piece == 1 ? splash.tearShift : 0.0f);
        float tTop = t0 + (t1 - t0) * (pieceTop - top) / (bottom - top);
        float tBottom = t0 + (t1 - t0) * (pieceBottom - top) / (bottom - top);
        float slantTop = SLANT * (bottom - pieceTop);
        float slantBottom = SLANT * (bottom - pieceBottom);
        SetTexCoord(s0, tTop);
        AddVertex(left + slantTop + shift, pieceTop);
        SetTexCoord(s0, tBottom);
        AddVertex(left + slantBottom + shift, pieceBottom);
        SetTexCoord(s1, tBottom);
        AddVertex(right + slantBottom + shift, pieceBottom);
        SetTexCoord(s1, tTop);
        AddVertex(right + slantTop + shift, pieceTop);
    }
}

// What a pass of the letters draws: the tubes' region of the atlas, the cores' or the glow texture's.
enum class LetterLayer : uint8_t { TUBE, CORE, GLOW };

// Draws a layer of every letter, coloured by colorOf(tube, level) (skipped when it is black), grown about each letter's
// middle by grow and shifted across by offsetX.
template <typename ColorOf>
void DrawLetters(const Splash &splash, LetterLayer layer, float grow, float offsetX, float opacity, ColorOf colorOf)
{
    UseTexture(layer == LetterLayer::GLOW ? splash.glowTexture : splash.tubeAtlas);
    float width = static_cast<float>(splash.atlasWidth);
    float height = static_cast<float>(splash.atlasHeight);
    float tOffset = layer == LetterLayer::CORE ? 0.5f : 0.0f;
    float tScale = layer == LetterLayer::GLOW ? 2.0f : 1.0f;
    BeginBatch(GL_QUADS);
    for (const SplashLetter &letter : splash.letters) {
        if (letter.cell < 0)
            continue;
        const SplashCell &cell = splash.cells[static_cast<size_t>(letter.cell)];
        Vector3 color = colorOf(letter.tube, splash.tubes[static_cast<size_t>(letter.tube)].level);
        if (color.x + color.y + color.z <= 0.004f)
            continue;
        SetColor(color * opacity, 1.0f);
        float cellWidth = static_cast<float>(cell.width) * splash.letterScale;
        float cellHeight = static_cast<float>(cell.height) * splash.letterScale;
        float growX = cellWidth * (grow - 1.0f) * 0.5f;
        float growY = cellHeight * (grow - 1.0f) * 0.5f;
        float s0 = static_cast<float>(cell.x) / width;
        float s1 = static_cast<float>(cell.x + cell.width) / width;
        float t0 = (static_cast<float>(cell.y) / height + tOffset) * tScale;
        float t1 = (static_cast<float>(cell.y + cell.height) / height + tOffset) * tScale;
        EmitLetterQuad(splash, letter.x - growX, letter.y - growY, letter.x + cellWidth + growX, letter.y + cellHeight + growY, s0, t0, s1, t1, offsetX);
    }
    EndBatch();
}

// The tubes' light pooling on the wet street below the letters: a soft spot of each tube's colour, stretched towards
// the camera, exactly as bright as the tube on this frame (no mirrored letters: they could not follow the flicker).
void DrawGlowPools(const Splash &splash, float opacity)
{
    float street = static_cast<float>(splash.screenHeight) - splash.kerb;
    UseTexture(splash.spotTexture);
    AddLight();
    BeginBatch(GL_QUADS);
    for (const SplashLetter &letter : splash.letters) {
        if (letter.cell < 0)
            continue;
        float level = std::min(1.0f, splash.tubes[static_cast<size_t>(letter.tube)].level);
        if (level <= 0.01f)
            continue;
        const SplashCell &cell = splash.cells[static_cast<size_t>(letter.cell)];
        float cellWidth = static_cast<float>(cell.width) * splash.letterScale;
        float middle = letter.x + cellWidth * 0.5f;
        float halfWidth = cellWidth * (cell.subtitle ? 0.5f : 0.7f);
        float top = splash.kerb - 0.04f * street;
        float bottom = splash.kerb + (cell.subtitle ? 0.25f : 0.45f) * street;
        SetColor(TubeColor(letter.tube) * (level * opacity * (cell.subtitle ? 0.12f : 0.2f)), 1.0f);
        SetTexCoord(0.0f, 0.0f);
        AddVertex(middle - halfWidth, top);
        SetTexCoord(0.0f, 1.0f);
        AddVertex(middle - halfWidth, bottom);
        SetTexCoord(1.0f, 1.0f);
        AddVertex(middle + halfWidth, bottom);
        SetTexCoord(1.0f, 0.0f);
        AddVertex(middle + halfWidth, top);
    }
    EndBatch();
}

void DrawRain(const Splash &splash, float opacity)
{
    constexpr Vector3 RAIN_COLOR = {0.5f, 0.56f, 0.72f};
    float height = static_cast<float>(splash.screenHeight);
    UseTexture(0);
    AddLight();
    BeginBatch(GL_LINES);
    for (const SplashDrop &drop : splash.rain) {
        float length = (0.02f + 0.06f * drop.depth) * height;
        float alpha = (0.12f + 0.3f * drop.depth) * opacity;
        Vector3 color = RAIN_COLOR + NeonLight(splash, drop.x, drop.y) * 1.5f;
        SetColor(color, 0.0f);
        AddVertex(drop.x + 0.12f * length, drop.y - length);
        SetColor(color, alpha);
        AddVertex(drop.x, drop.y);
    }
    EndBatch();
}

void DrawRipples(const Splash &splash, float opacity)
{
    UseTexture(splash.ringTexture);
    AddLight();
    BeginBatch(GL_QUADS);
    for (const SplashRipple &ripple : splash.ripples) {
        if (ripple.life <= 0.0f || ripple.age >= ripple.life)
            continue;
        float grown = ripple.age / ripple.life;
        float radius = ripple.size * std::sqrt(grown);
        // Seen at a grazing angle far off, flatter there.
        float depth = std::clamp((ripple.y - splash.kerb) / (static_cast<float>(splash.screenHeight) - splash.kerb), 0.0f, 1.0f);
        float flat = radius * (0.12f + 0.25f * depth);
        Vector3 color = Vector3{0.25f, 0.27f, 0.33f} + NeonLight(splash, ripple.x, MirroredOnWall(splash, ripple.y)) * 2.0f;
        SetColor(color, (1.0f - grown) * 0.55f * opacity);
        SetTexCoord(0.0f, 0.0f);
        AddVertex(ripple.x - radius, ripple.y - flat);
        SetTexCoord(0.0f, 1.0f);
        AddVertex(ripple.x - radius, ripple.y + flat);
        SetTexCoord(1.0f, 1.0f);
        AddVertex(ripple.x + radius, ripple.y + flat);
        SetTexCoord(1.0f, 0.0f);
        AddVertex(ripple.x + radius, ripple.y - flat);
    }
    EndBatch();
}

// The neon tubes themselves: the glass when dark, then a tight glow and a wide one, both dim and darker than the tube
// so they never wash the letters out, then the tubes at full brightness with their white-hot cores on top (split in
// colour when it glitches).
void DrawTubes(const Splash &splash, float opacity)
{
    AddLight();
    DrawLetters(splash, LetterLayer::TUBE, 1.0f, 0.0f, opacity, [](int, float level) {
        return GLASS * (1.0f - std::min(level, 1.0f));
    });
    DrawLetters(splash, LetterLayer::GLOW, 1.0f, 0.0f, opacity, [](int tube, float level) {
        return DeepTubeColor(tube) * (0.5f * level);
    });
    DrawLetters(splash, LetterLayer::GLOW, 1.35f, 0.0f, opacity, [](int tube, float level) {
        return DeepTubeColor(tube) * (0.14f * level);
    });
    auto tubeColor = [](int tube, float level) {
        return TubeColor(tube) * std::min(level, 1.0f);
    };
    auto coreColor = [](int tube, float level) {
        return Lerp(TubeColor(tube), Vector3{1.0f, 1.0f, 1.0f}, 0.85f) * std::min(level, 1.0f);
    };
    if (splash.splitLeft <= 0.0f) {
        DrawLetters(splash, LetterLayer::TUBE, 1.0f, 0.0f, opacity, tubeColor);
        DrawLetters(splash, LetterLayer::CORE, 1.0f, 0.0f, opacity, coreColor);
        return;
    }
    // Red one way, green and blue the other.
    glColorMask(GL_TRUE, GL_FALSE, GL_FALSE, GL_TRUE);
    DrawLetters(splash, LetterLayer::TUBE, 1.0f, -splash.splitShift, opacity, tubeColor);
    DrawLetters(splash, LetterLayer::CORE, 1.0f, -splash.splitShift, opacity, coreColor);
    glColorMask(GL_FALSE, GL_TRUE, GL_TRUE, GL_TRUE);
    DrawLetters(splash, LetterLayer::TUBE, 1.0f, splash.splitShift, opacity, tubeColor);
    DrawLetters(splash, LetterLayer::CORE, 1.0f, splash.splitShift, opacity, coreColor);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}

// The glitch's broken blocks and the bright edges of the torn band.
void DrawGlitches(const Splash &splash, float opacity)
{
    float width = static_cast<float>(splash.screenWidth);
    UseTexture(0);
    AddLight();
    BeginBatch(GL_QUADS);
    if (splash.blocksLeft > 0.0f) {
        for (const SplashBlock &block : splash.blocks) {
            SetColor(TubeColor(block.tube) * 0.45f, opacity);
            AddVertex(block.x, block.y);
            AddVertex(block.x, block.y + block.height);
            AddVertex(block.x + block.width, block.y + block.height);
            AddVertex(block.x + block.width, block.y);
        }
    }
    if (splash.tearLeft > 0.0f) {
        float edges[2] = {splash.tearTop, splash.tearTop + splash.tearHeight};
        for (float edge : edges) {
            SetColor(Vector3{0.5f, 0.6f, 0.7f}, 0.35f * opacity);
            AddVertex(0.0f, edge);
            AddVertex(0.0f, edge + 1.5f);
            AddVertex(width, edge + 1.5f);
            AddVertex(width, edge);
        }
    }
    EndBatch();
}

// The loading meter: 40 segments from magenta to cyan, each lit with a glow beneath it, the leading one flickering, and
// the status line and the percentage above it.
void DrawMeter(const Splash &splash, const Hud &hud, float opacity)
{
    constexpr int SEGMENTS = 40;
    float width = static_cast<float>(splash.screenWidth);
    float height = static_cast<float>(splash.screenHeight);
    float meterWidth = 0.42f * width;
    float left = (width - meterWidth) * 0.5f;
    float top = 0.905f * height;
    float segmentHeight = std::max(3.0f, 0.008f * height);
    float pitch = meterWidth / SEGMENTS;
    float segmentWidth = pitch * 0.72f;
    float lit = splash.progress * SEGMENTS;
    float flicker = 0.55f + 0.45f * std::sin(splash.seconds * 41.0f) * std::sin(splash.seconds * 17.0f);

    UseTexture(0);
    AddLight();
    BeginBatch(GL_QUADS);
    for (int segment = 0; segment < SEGMENTS; segment++) {
        float x = left + pitch * static_cast<float>(segment);
        float level = std::clamp(lit - static_cast<float>(segment), 0.0f, 1.0f);
        if (level < 1.0f && level > 0.0f)
            level *= flicker;
        Vector3 color = Lerp(MAGENTA, CYAN, static_cast<float>(segment) / (SEGMENTS - 1));
        SetColor(Vector3{0.07f, 0.07f, 0.1f} + color * level, opacity);
        AddVertex(x, top);
        AddVertex(x, top + segmentHeight);
        AddVertex(x + segmentWidth, top + segmentHeight);
        AddVertex(x + segmentWidth, top);
    }
    // The end caps.
    SetColor(Vector3{0.3f, 0.5f, 0.6f}, opacity);
    float capHeight = segmentHeight * 2.2f;
    float capTop = top - (capHeight - segmentHeight) * 0.5f;
    float right = left + pitch * SEGMENTS - pitch * 0.28f;
    const float caps[2] = {left - pitch * 0.6f, right + pitch * 0.4f};
    for (float x : caps) {
        AddVertex(x, capTop);
        AddVertex(x, capTop + capHeight);
        AddVertex(x + 2.0f, capTop + capHeight);
        AddVertex(x + 2.0f, capTop);
    }
    EndBatch();

    UseTexture(splash.spotTexture);
    BeginBatch(GL_QUADS);
    for (int segment = 0; segment < SEGMENTS; segment++) {
        float level = std::clamp(lit - static_cast<float>(segment), 0.0f, 1.0f);
        if (level <= 0.0f)
            continue;
        float x = left + pitch * static_cast<float>(segment) + segmentWidth * 0.5f;
        float y = top + segmentHeight * 0.5f;
        Vector3 color = Lerp(MAGENTA, CYAN, static_cast<float>(segment) / (SEGMENTS - 1));
        SetColor(color * (0.5f * level), opacity);
        SetTexCoord(0.0f, 0.0f);
        AddVertex(x - pitch * 1.4f, y - segmentHeight * 3.0f);
        SetTexCoord(0.0f, 1.0f);
        AddVertex(x - pitch * 1.4f, y + segmentHeight * 3.0f);
        SetTexCoord(1.0f, 1.0f);
        AddVertex(x + pitch * 1.4f, y + segmentHeight * 3.0f);
        SetTexCoord(1.0f, 0.0f);
        AddVertex(x + pitch * 1.4f, y - segmentHeight * 3.0f);
    }
    EndBatch();

    // The status, with a cursor that blinks, and the percentage at the right end.
    constexpr float TEXT_SCALE = 0.78f;
    float textTop = top - static_cast<float>(hud.lineHeight) * TEXT_SCALE - 0.012f * height;
    char line[96];
    bool cursor = std::fmod(splash.seconds, 0.8f) < 0.45f;
    std::snprintf(line, sizeof(line), "%s%s", splash.status != nullptr ? splash.status : "", cursor ? "_" : "");
    DrawText(hud, left, textTop, line, Vector3{0.55f, 0.9f, 1.0f} * (0.85f * opacity), TEXT_SCALE);
    char percent[8];
    std::snprintf(percent, sizeof(percent), "%d%%", static_cast<int>(splash.progress * 100.0f + 0.5f));
    float percentWidth = MeasureText(hud, percent, TEXT_SCALE);
    DrawText(hud, right - percentWidth, textTop, percent, Vector3{1.0f, 0.45f, 0.85f} * (0.85f * opacity), TEXT_SCALE);
}

// Scanlines every fourth row, a slow rolling bar like an old monitor's, and the vignette.
void DrawScreenFinish(const Splash &splash, float opacity)
{
    float width = static_cast<float>(splash.screenWidth);
    float height = static_cast<float>(splash.screenHeight);
    UseTexture(0);

    AddLight();
    float barHeight = 0.14f * height;
    float barTop = std::fmod(splash.seconds * 0.09f * height, height + barHeight * 2.0f) - barHeight;
    BeginBatch(GL_QUADS);
    SetColor(Vector3{0.0f, 0.0f, 0.0f}, 0.0f);
    AddVertex(0.0f, barTop);
    SetColor(Vector3{0.6f, 0.7f, 0.9f}, 0.035f * opacity);
    AddVertex(0.0f, barTop + barHeight * 0.5f);
    AddVertex(width, barTop + barHeight * 0.5f);
    SetColor(Vector3{0.0f, 0.0f, 0.0f}, 0.0f);
    AddVertex(width, barTop);
    AddVertex(0.0f, barTop + barHeight * 0.5f);
    AddVertex(0.0f, barTop + barHeight);
    AddVertex(width, barTop + barHeight);
    SetColor(Vector3{0.6f, 0.7f, 0.9f}, 0.035f * opacity);
    AddVertex(width, barTop + barHeight * 0.5f);
    EndBatch();

    Cover();
    UseTexture(splash.scanlineTexture);
    BeginBatch(GL_QUADS);
    SetColor(Vector3{1.0f, 1.0f, 1.0f}, opacity);
    float rows = height / 4.0f;
    SetTexCoord(0.0f, 0.0f);
    AddVertex(0.0f, 0.0f);
    SetTexCoord(0.0f, rows);
    AddVertex(0.0f, height);
    SetTexCoord(1.0f, rows);
    AddVertex(width, height);
    SetTexCoord(1.0f, 0.0f);
    AddVertex(width, 0.0f);
    EndBatch();
    UseTexture(0);

    // The vignette: bands darkening towards each edge.
    float edge = 0.62f * opacity;
    const float bands[4][4] = {
        {0.0f, 0.0f, width, 0.22f * height},
        {0.0f, 0.82f * height, width, height},
        {0.0f, 0.0f, 0.16f * width, height},
        {0.84f * width, 0.0f, width, height},
    };
    BeginBatch(GL_QUADS);
    for (int band = 0; band < 4; band++) {
        const float *box = bands[band];
        // Which corners are at the screen's edge: dark there, clear on the inner side.
        float alphas[4] = {0.0f, 0.0f, 0.0f, 0.0f};  // top left, bottom left, bottom right, top right
        if (band == 0) {
            alphas[0] = edge;
            alphas[3] = edge;
        } else if (band == 1) {
            alphas[1] = edge;
            alphas[2] = edge;
        } else if (band == 2) {
            alphas[0] = edge;
            alphas[1] = edge;
        } else {
            alphas[2] = edge;
            alphas[3] = edge;
        }
        SetColor(Vector3{0.0f, 0.0f, 0.0f}, alphas[0]);
        AddVertex(box[0], box[1]);
        SetColor(Vector3{0.0f, 0.0f, 0.0f}, alphas[1]);
        AddVertex(box[0], box[3]);
        SetColor(Vector3{0.0f, 0.0f, 0.0f}, alphas[2]);
        AddVertex(box[2], box[3]);
        SetColor(Vector3{0.0f, 0.0f, 0.0f}, alphas[3]);
        AddVertex(box[2], box[1]);
    }
    EndBatch();
}

}  // namespace

bool CreateSplash(Splash &splash, int screenWidth, int screenHeight)
{
    splash = {};
    splash.screenWidth = screenWidth;
    splash.screenHeight = screenHeight;
    splash.random.seed(77);
    splash.ignitionSeconds = -1.0f;
    splash.fadeSeconds = -1.0f;
    splash.status = "starting";

    TTF_Font *titleFont = OpenEmbeddedFont(TITLE_POINTS);
    TTF_Font *subtitleFont = OpenEmbeddedFont(SUBTITLE_POINTS);
    if (titleFont == nullptr || subtitleFont == nullptr) {
        if (titleFont != nullptr)
            TTF_CloseFont(titleFont);
        if (subtitleFont != nullptr)
            TTF_CloseFont(subtitleFont);
        return false;
    }
    // The size: 720 lines' worth scaled with the screen, smaller if the title would not fit across; the glyphs are
    // rendered at that size, or at 720 lines' size and drawn larger on a bigger screen.
    int titleWidth = 0;
    TTF_GetStringSize(titleFont, TITLE_TEXT, 0, &titleWidth, nullptr);
    float trackingAt720 = TITLE_TRACKING * TITLE_POINTS * (SPLASH_TITLE_LETTERS - 1);
    float screenScale = static_cast<float>(screenHeight) / 720.0f;
    float widest = MOST_OF_WIDTH * static_cast<float>(screenWidth);
    screenScale = std::min(screenScale, widest / (static_cast<float>(titleWidth) + trackingAt720));
    float renderScale = std::min(1.0f, screenScale);
    splash.letterScale = screenScale / renderScale;
    TTF_SetFontSize(titleFont, TITLE_POINTS * renderScale);
    TTF_SetFontSize(subtitleFont, SUBTITLE_POINTS * renderScale);

    std::vector<GlyphShapes> shapes;
    std::vector<uint32_t> characters;
    auto outline = [renderScale](float at720) {
        return std::max(1, static_cast<int>(std::lround(at720 * renderScale)));
    };
    RenderShapes(titleFont, TITLE_TEXT, outline(TITLE_OUTLINE), outline(TITLE_CORE_OUTLINE), shapes, characters);
    size_t subtitleFirst = shapes.size();
    RenderShapes(subtitleFont, SUBTITLE_TEXT, outline(SUBTITLE_OUTLINE), outline(SUBTITLE_CORE_OUTLINE), shapes, characters);
    std::vector<int> advances;
    for (size_t index = 0; index < characters.size(); index++) {
        int advance = 0;
        TTF_GetGlyphMetrics(index < subtitleFirst ? titleFont : subtitleFont, characters[index], nullptr, nullptr, nullptr, nullptr, &advance);
        advances.push_back(advance);
    }
    int titleSpace = 0;
    int subtitleSpace = 0;
    TTF_GetGlyphMetrics(titleFont, ' ', nullptr, nullptr, nullptr, nullptr, &titleSpace);
    TTF_GetGlyphMetrics(subtitleFont, ' ', nullptr, nullptr, nullptr, nullptr, &subtitleSpace);
    TTF_CloseFont(titleFont);
    TTF_CloseFont(subtitleFont);
    MakeAtlas(splash, shapes, characters, advances, subtitleFirst, outline(TITLE_MARGIN), outline(SUBTITLE_MARGIN));

    float height = static_cast<float>(screenHeight);
    float pixels = splash.letterScale;
    splash.titleTop = 0.16f * height;
    float titleHeight = PlaceLine(splash, TITLE_TEXT, false, 0, splash.titleTop, TITLE_TRACKING * TITLE_POINTS * screenScale,
                                  static_cast<float>(titleSpace) * pixels * 1.4f);
    splash.titleBottom = splash.titleTop + titleHeight;
    float subtitleTop = splash.titleBottom + 0.025f * height;
    float subtitleHeight = PlaceLine(splash, SUBTITLE_TEXT, true, SPLASH_TITLE_LETTERS, subtitleTop, SUBTITLE_TRACKING * SUBTITLE_POINTS * screenScale,
                                     static_cast<float>(subtitleSpace) * pixels * 1.2f);
    splash.kerb = std::max(subtitleTop + subtitleHeight + 0.1f * height, 0.56f * height);
    splash.eyeLevel = splash.kerb - 0.07f * height;

    splash.brickTexture = MakeBricks();
    splash.asphaltTexture = MakeAsphalt();
    splash.spotTexture = MakeRound(false);
    splash.ringTexture = MakeRound(true);
    splash.scanlineTexture = MakeScanlines();
    FindLightReach(splash);
    StartTubes(splash);
    for (SplashDrop &drop : splash.rain)
        DropRain(splash, drop, true);
    splash.nextGlitch = 1.0f;
    return true;
}

void DestroySplash(Splash &splash)
{
    const GLuint names[] = {splash.tubeAtlas,   splash.glowTexture, splash.brickTexture,
                            splash.asphaltTexture, splash.spotTexture, splash.ringTexture, splash.scanlineTexture};
    glDeleteTextures(static_cast<GLsizei>(std::size(names)), names);
    splash.tubeAtlas = 0;
    splash.glowTexture = 0;
    splash.brickTexture = 0;
    splash.asphaltTexture = 0;
    splash.spotTexture = 0;
    splash.ringTexture = 0;
    splash.scanlineTexture = 0;
}

void IgniteSplash(Splash &splash)
{
    splash.ignitionSeconds = 0.0f;
    PlayIgnitionClunk();
    SetSignPlace(0.8f, 0.0f);
}

void UpdateSplash(Splash &splash, float seconds, float progress, const char *status)
{
    splash.seconds += seconds;
    if (splash.ignitionSeconds >= 0.0f)
        splash.ignitionSeconds += seconds;
    if (splash.fadeSeconds >= 0.0f)
        splash.fadeSeconds += seconds;
    splash.status = status;
    float target = std::clamp(progress, 0.0f, 1.0f);
    splash.progress = std::max(splash.progress, splash.progress + (target - splash.progress) * std::min(1.0f, seconds * 5.0f));
    if (target >= 1.0f && splash.progress > 0.995f)
        splash.progress = 1.0f;

    int crackles = 0;
    float hum = 0.0f;
    for (int tube = 0; tube < SPLASH_TUBES; tube++) {
        SplashTube &state = splash.tubes[static_cast<size_t>(tube)];
        if (UpdateTube(splash, state, seconds, crackles) && Between(splash.random, 0.0f, 1.0f) < 0.4f)
            StartGlitch(splash, false);
        hum += std::min(state.level, 1.0f) / SPLASH_TUBES;
    }
    if (splash.ignitionSeconds >= 0.0f) {
        SetSignHum(hum);
        SetSignPlace(0.8f, 0.0f);
    }
    LightWall(splash);
    MoveRain(splash, seconds);
    MoveGlitches(splash, seconds);
}

void GlitchSplash(Splash &splash)
{
    StartGlitch(splash, true);
}

bool IsSplashLit(const Splash &splash)
{
    for (const SplashTube &tube : splash.tubes) {
        if (!tube.struck)
            return false;
    }
    return true;
}

void StartSplashFade(Splash &splash)
{
    if (splash.fadeSeconds >= 0.0f)
        return;
    splash.fadeSeconds = 0.0f;
    // The title's letters go out one after another in a random order, "Built with XODK" last.
    std::array<int, SPLASH_TITLE_LETTERS> order{};
    for (int index = 0; index < SPLASH_TITLE_LETTERS; index++)
        order[static_cast<size_t>(index)] = index;
    std::shuffle(order.begin(), order.end(), splash.random);
    for (int index = 0; index < SPLASH_TITLE_LETTERS; index++)
        splash.tubes[static_cast<size_t>(order[static_cast<size_t>(index)])].dieAt = 0.08f + 0.055f * static_cast<float>(index);
    splash.tubes[SUBTITLE_TUBE].dieAt = 0.7f;
    for (SplashTube &tube : splash.tubes)
        tube.faultLeft = 0.0f;
    StartGlitch(splash, true);
}

bool IsSplashGone(const Splash &splash)
{
    return splash.fadeSeconds >= FADE_SECONDS;
}

void DrawSplash(const Splash &splash, const Hud &hud)
{
    float opacity = splash.fadeSeconds < 0.0f ? 1.0f : 1.0f - SmoothStep(0.3f, FADE_SECONDS - 0.05f, splash.fadeSeconds);
    float meterOpacity = splash.fadeSeconds < 0.0f ? 1.0f : 1.0f - SmoothStep(0.0f, 0.35f, splash.fadeSeconds);
    if (opacity <= 0.0f)
        return;
    BeginOverlay(hud);
    // The alley's frame may leave its own state on: the splash is plain fixed function on the first texture unit.
    glDisable(GL_FOG);
    glDisable(GL_LIGHTING);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_VERTEX_PROGRAM_ARB);
    glDisable(GL_REGISTER_COMBINERS_NV);
    glShadeModel(GL_SMOOTH);
    glLineWidth(1.0f);

    DrawWall(splash, opacity);
    DrawStreet(splash, opacity);
    DrawGlowPools(splash, opacity);
    DrawKerb(splash, opacity);
    DrawRipples(splash, opacity);
    DrawTubes(splash, std::min(1.0f, opacity * 1.5f));
    DrawGlitches(splash, opacity);
    DrawRain(splash, opacity);
    if (meterOpacity > 0.0f)
        DrawMeter(splash, hud, meterOpacity);
    DrawScreenFinish(splash, opacity);
    EndOverlay();
}

}  // namespace neon_alley
