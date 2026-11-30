// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The NV2A SDL renderer's tests: vsync settings, a scene larger than any fixed vertex buffer, every texture format
// (paletted and YUV included), custom blend modes, colour scale, streaming textures, the software renderer, the GPU
// handles a title mixes with xodk::graphics, and destroying and creating the renderer 100 times. Each check reads
// pixels back with SDL_RenderReadPixels and prints PASS or FAIL to the debug output ("sdl_render: PASS ..."), then the
// title waits so the screen can be captured. SDL's renderer owns the display while the checks run; the frames presented
// afterwards carry the status's name, counts and verdict at the top (tests/common/test_status.hpp).

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cstdarg>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <xodk.hpp>
#include <string>
#include <thread>
#include <vector>

#include "test_status.hpp"

namespace status = tests::status;
using namespace xodk::graphics;

namespace {

constexpr int SCREEN_WIDTH = 640;
constexpr int SCREEN_HEIGHT = 480;

int failures = 0;
SDL_Window *window = nullptr;
SDL_Renderer *renderer = nullptr;

void Report(bool passed, const char *check, const std::string &detail)
{
    if (!passed)
        failures++;
    status::Report(passed ? status::Verdict::PASS : status::Verdict::FAIL, "sdl_render: %s %s %s\n", passed ? "PASS" : "FAIL", check, detail.c_str());
}

std::string Describe(const char *format, ...) __attribute__((format(printf, 1, 2)));

std::string Describe(const char *format, ...)
{
    char text[256];
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);
    return text;
}

struct Rgba {
    int r;
    int g;
    int b;
    int a;
};

// The colour of pixel (x, y) of the current target.
Rgba ReadPixel(int x, int y)
{
    SDL_Rect rectangle{x, y, 1, 1};
    SDL_Surface *surface = SDL_RenderReadPixels(renderer, &rectangle);
    Rgba color{-1, -1, -1, -1};
    if (surface == nullptr)
        return color;
    Uint8 r;
    Uint8 g;
    Uint8 b;
    Uint8 a;
    if (SDL_ReadSurfacePixel(surface, 0, 0, &r, &g, &b, &a))
        color = Rgba{r, g, b, a};
    SDL_DestroySurface(surface);
    return color;
}

bool Near(const Rgba &color, int r, int g, int b, int tolerance)
{
    return std::abs(color.r - r) <= tolerance && std::abs(color.g - g) <= tolerance && std::abs(color.b - b) <= tolerance;
}

std::string Text(const Rgba &color)
{
    return Describe("(%d,%d,%d)", color.r, color.g, color.b);
}

void ClearScreen(Uint8 r, Uint8 g, Uint8 b)
{
    SDL_SetRenderTarget(renderer, nullptr);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer, r, g, b, 255);
    SDL_RenderClear(renderer);
}

// --- Renderer selection and the software renderer

void TestDrivers()
{
    const char *name = SDL_GetRendererName(renderer);
    Report(name != nullptr && std::strcmp(name, "xodk_nv2a") == 0, "default renderer", name != nullptr ? name : "none");
    bool software = false;
    for (int index = 0; index < SDL_GetNumRenderDrivers(); index++) {
        if (std::strcmp(SDL_GetRenderDriver(index), "software") == 0)
            software = true;
    }
    Report(software, "software driver listed", Describe("%d drivers", SDL_GetNumRenderDrivers()));

    SDL_Surface *surface = SDL_CreateSurface(64, 64, SDL_PIXELFORMAT_XRGB8888);
    SDL_Renderer *softwareRenderer = surface != nullptr ? SDL_CreateSoftwareRenderer(surface) : nullptr;
    Rgba color{-1, -1, -1, -1};
    if (softwareRenderer != nullptr) {
        SDL_SetRenderDrawColor(softwareRenderer, 10, 200, 30, 255);
        SDL_RenderClear(softwareRenderer);
        SDL_SetRenderDrawColor(softwareRenderer, 250, 20, 40, 255);
        SDL_FRect square{8.0f, 8.0f, 16.0f, 16.0f};
        SDL_RenderFillRect(softwareRenderer, &square);
        SDL_RenderPresent(softwareRenderer);
        Uint8 r;
        Uint8 g;
        Uint8 b;
        if (SDL_ReadSurfacePixel(surface, 12, 12, &r, &g, &b, nullptr))
            color = Rgba{r, g, b, 255};
        SDL_DestroyRenderer(softwareRenderer);
    }
    SDL_DestroySurface(surface);
    Report(Near(color, 250, 20, 40, 0), "SDL_CreateSoftwareRenderer", Text(color));

    int width = 0;
    int height = 0;
    bool sized = SDL_GetCurrentRenderOutputSize(renderer, &width, &height);
    Report(sized && width == SCREEN_WIDTH && height == SCREEN_HEIGHT, "output size", Describe("%dx%d", width, height));
}

// --- Vsync

// Presents frames frames of a small scene and returns the vertical blanks they took per frame, and whether a present
// ever returned within the blank it started in.
double BlanksPerFrame(int frames, bool *returnedWithoutWaiting)
{
    *returnedWithoutWaiting = false;
    uint32_t start = gpu::GetVerticalBlankCount();
    for (int frame = 0; frame < frames; frame++) {
        ClearScreen(static_cast<Uint8>(frame * 8), 40, 80);
        uint32_t before = gpu::GetVerticalBlankCount();
        SDL_RenderPresent(renderer);
        if (gpu::GetVerticalBlankCount() == before)
            *returnedWithoutWaiting = true;
    }
    return static_cast<double>(gpu::GetVerticalBlankCount() - start) / frames;
}

void TestVSync()
{
    constexpr int FRAMES = 30;
    struct Case {
        int requested;
        int reported;
        double minimum;
        double maximum;
    };
    constexpr std::array<Case, 4> CASES = {{{1, 1, 0.9, 1.25}, {2, 2, 1.85, 2.3}, {0, 0, 0.0, 1.25}, {-1, 1, 0.9, 1.25}}};
    for (const Case &entry : CASES) {
        bool set = SDL_SetRenderVSync(renderer, entry.requested);
        bool withoutWaiting = false;
        double blanks = BlanksPerFrame(FRAMES, &withoutWaiting);
        int reported = -100;
        SDL_GetRenderVSync(renderer, &reported);
        bool passed = set && reported == entry.reported && blanks >= entry.minimum && blanks <= entry.maximum;
        if (entry.requested == 0)
            passed = passed && withoutWaiting;
        if (entry.requested == 1)
            passed = passed && !withoutWaiting;
        std::string detail = Describe("set %d reported %d, %.2f blanks per frame, %s", entry.requested, reported, blanks,
                                      withoutWaiting ? "a present did not wait" : "every present waited");
        Report(passed, "vsync", detail);
    }
    Report(!SDL_SetRenderVSync(renderer, -2), "vsync -2 refused", "");
    SDL_SetRenderVSync(renderer, 1);
    status::Start("sdl_render", 10, status::Display::SDL_RENDERER);
}

// --- B9: a scene larger than a fixed vertex buffer

// 128000 one-pixel rectangles (6 MB of vertices) in one frame, in two colours by position; every pixel is read back.
void TestLargeScene()
{
    constexpr int WIDTH = 400;
    constexpr int HEIGHT = 320;
    ClearScreen(0, 0, 0);
    std::vector<SDL_FRect> even;
    std::vector<SDL_FRect> odd;
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            SDL_FRect pixel{static_cast<float>(x), static_cast<float>(y), 1.0f, 1.0f};
            ((x + y) % 2 == 0 ? even : odd).push_back(pixel);
        }
    }
    gpu::MemoryStatistics before = gpu::GetMemoryStatistics();
    for (int pass = 0; pass < 2; pass++) {
        const std::vector<SDL_FRect> &rectangles = pass == 0 ? even : odd;
        SDL_SetRenderDrawColor(renderer, pass == 0 ? 255 : 0, pass == 0 ? 0 : 255, 0, 255);
        for (size_t first = 0; first < rectangles.size(); first += 1000)
            SDL_RenderFillRects(renderer, &rectangles[first], static_cast<int>(std::min<size_t>(1000, rectangles.size() - first)));
    }
    SDL_Rect area{0, 0, WIDTH, HEIGHT};
    SDL_Surface *surface = SDL_RenderReadPixels(renderer, &area);
    gpu::MemoryStatistics during = gpu::GetMemoryStatistics();
    int wrong = 0;
    for (int y = 0; surface != nullptr && y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            Uint8 r;
            Uint8 g;
            Uint8 b;
            SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, nullptr);
            bool expectRed = (x + y) % 2 == 0;
            if ((expectRed && (r != 255 || g != 0)) || (!expectRed && (r != 0 || g != 255)))
                wrong++;
        }
    }
    SDL_DestroySurface(surface);
    SDL_RenderPresent(renderer);
    for (int frame = 0; frame < 4; frame++) {
        ClearScreen(0, 0, 0);
        SDL_RenderPresent(renderer);
    }
    gpu::MemoryStatistics after = gpu::GetMemoryStatistics();
    std::string detail = Describe("%d of %d pixels wrong; GPU heap used %u -> %u -> %u KB", wrong, WIDTH * HEIGHT,
                                  static_cast<unsigned>(before.usedBytes / 1024), static_cast<unsigned>(during.usedBytes / 1024),
                                  static_cast<unsigned>(after.usedBytes / 1024));
    Report(surface != nullptr && wrong == 0, "B9 large scene", detail);
    Report(after.usedBytes <= before.usedBytes + 2 * 1024 * 1024, "B9 arena shrinks back", detail);
}

// --- Texture formats

// A texture of format filled with one colour (r, g, b) through SDL's own conversion, drawn on the screen at (x, y).
// For a paletted format, *expected becomes the palette colour SDL's conversion chose.
bool DrawFormatSquare(SDL_PixelFormat format, SDL_TextureAccess access, int width, int height, Uint8 r, Uint8 g, Uint8 b, float x, float y,
                      SDL_Color *expected)
{
    SDL_Surface *source = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_XRGB8888);
    SDL_FillSurfaceRect(source, nullptr, SDL_MapSurfaceRGB(source, r, g, b));
    SDL_Surface *converted = SDL_ConvertSurface(source, format);
    SDL_DestroySurface(source);
    if (converted == nullptr)
        return false;
    // A paletted surface holds the palette colour nearest to (r, g, b).
    if (format == SDL_PIXELFORMAT_INDEX8)
        *expected = SDL_GetSurfacePalette(converted)->colors[static_cast<const Uint8 *>(converted->pixels)[0]];
    SDL_Texture *texture = SDL_CreateTexture(renderer, format, access, width, height);
    bool created = texture != nullptr;
    if (created) {
        if (format == SDL_PIXELFORMAT_INDEX8)
            SDL_SetTexturePalette(texture, SDL_GetSurfacePalette(converted));
        SDL_UpdateTexture(texture, nullptr, converted->pixels, converted->pitch);
        SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
        SDL_FRect destination{x, y, 16.0f, 16.0f};
        SDL_RenderTexture(renderer, texture, nullptr, &destination);
        SDL_DestroyTexture(texture);
    }
    SDL_DestroySurface(converted);
    return created;
}

void TestFormats()
{
    struct Case {
        SDL_PixelFormat format;
        int tolerance;
    };
    constexpr std::array<Case, 12> CASES = {{{SDL_PIXELFORMAT_ARGB8888, 0},
                                             {SDL_PIXELFORMAT_XRGB8888, 0},
                                             {SDL_PIXELFORMAT_RGBA8888, 0},
                                             {SDL_PIXELFORMAT_ABGR8888, 0},
                                             {SDL_PIXELFORMAT_BGRA8888, 0},
                                             {SDL_PIXELFORMAT_RGB565, 8},
                                             {SDL_PIXELFORMAT_ARGB4444, 17},
                                             {SDL_PIXELFORMAT_ARGB1555, 8},
                                             {SDL_PIXELFORMAT_XRGB1555, 8},
                                             {SDL_PIXELFORMAT_INDEX8, 0},
                                             {SDL_PIXELFORMAT_YUY2, 6},
                                             {SDL_PIXELFORMAT_UYVY, 6}}};
    constexpr std::array<SDL_TextureAccess, 2> ACCESSES = {SDL_TEXTUREACCESS_STATIC, SDL_TEXTUREACCESS_STREAMING};
    constexpr std::array<std::array<int, 2>, 2> SIZES = {{{8, 8}, {6, 5}}};
    for (const Case &entry : CASES) {
        for (SDL_TextureAccess access : ACCESSES) {
            for (const auto &size : SIZES) {
                ClearScreen(0, 0, 0);
                SDL_Color expected{200, 60, 120, 255};
                bool drawn = DrawFormatSquare(entry.format, access, size[0], size[1], 200, 60, 120, 100.0f, 100.0f, &expected);
                Rgba color = ReadPixel(108, 108);
                std::string detail = Describe("%s %s %dx%d: %s", SDL_GetPixelFormatName(entry.format),
                                              access == SDL_TEXTUREACCESS_STATIC ? "static" : "streaming", size[0], size[1], Text(color).c_str());
                Report(drawn && Near(color, expected.r, expected.g, expected.b, entry.tolerance), "format", detail);
                SDL_RenderPresent(renderer);
            }
        }
    }

    // A paletted texture whose palette changes between two draws of one frame: each draw shows its own colours.
    ClearScreen(0, 0, 0);
    SDL_Texture *texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_INDEX8, SDL_TEXTUREACCESS_STATIC, 4, 4);
    SDL_Palette *palette = SDL_CreatePalette(256);
    std::array<Uint8, 16> indices{};
    indices.fill(7);
    SDL_Color first{10, 220, 30, 255};
    SDL_Color second{230, 40, 200, 255};
    SDL_SetPaletteColors(palette, &first, 7, 1);
    SDL_SetTexturePalette(texture, palette);
    SDL_UpdateTexture(texture, nullptr, indices.data(), 4);
    SDL_FRect left{100.0f, 200.0f, 16.0f, 16.0f};
    SDL_FRect right{140.0f, 200.0f, 16.0f, 16.0f};
    SDL_RenderTexture(renderer, texture, nullptr, &left);
    SDL_SetPaletteColors(palette, &second, 7, 1);
    SDL_RenderTexture(renderer, texture, nullptr, &right);
    Rgba leftColor = ReadPixel(108, 208);
    Rgba rightColor = ReadPixel(148, 208);
    Report(Near(leftColor, 10, 220, 30, 0) && Near(rightColor, 230, 40, 200, 0), "palette change within a frame",
           Text(leftColor) + " " + Text(rightColor));
    SDL_RenderPresent(renderer);
    SDL_DestroyTexture(texture);
    SDL_DestroyPalette(palette);

    // YUY2 in BT.709 (which the CPU converts) against SDL's own conversion of the same data.
    ClearScreen(0, 0, 0);
    SDL_PropertiesID properties = SDL_CreateProperties();
    SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, SDL_PIXELFORMAT_YUY2);
    SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_COLORSPACE_NUMBER, SDL_COLORSPACE_BT709_LIMITED);
    SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, 8);
    SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, 8);
    SDL_Texture *yuv = SDL_CreateTextureWithProperties(renderer, properties);
    SDL_DestroyProperties(properties);
    std::array<Uint8, 8 * 8 * 2> yuy2{};
    for (size_t pair = 0; pair < yuy2.size(); pair += 4) {
        yuy2[pair] = 120;
        yuy2[pair + 1] = 60;
        yuy2[pair + 2] = 120;
        yuy2[pair + 3] = 200;
    }
    std::array<Uint8, 4> expected{};
    SDL_ConvertPixelsAndColorspace(2, 1, SDL_PIXELFORMAT_YUY2, SDL_COLORSPACE_BT709_LIMITED, 0, yuy2.data(), 4, SDL_PIXELFORMAT_XRGB8888,
                                   SDL_COLORSPACE_SRGB, 0, expected.data(), 8);
    Rgba color{-1, -1, -1, -1};
    if (yuv != nullptr) {
        SDL_UpdateTexture(yuv, nullptr, yuy2.data(), 16);
        SDL_FRect square{100.0f, 100.0f, 16.0f, 16.0f};
        SDL_RenderTexture(renderer, yuv, nullptr, &square);
        color = ReadPixel(108, 108);
        SDL_DestroyTexture(yuv);
    }
    Report(Near(color, expected[2], expected[1], expected[0], 2), "YUY2 BT.709 (CPU converted)",
           Text(color) + Describe(" expected (%d,%d,%d)", expected[2], expected[1], expected[0]));
    SDL_RenderPresent(renderer);
}

// A streaming texture written whole twice in one frame (the second time while the GPU may still read the first).
void TestStreaming()
{
    ClearScreen(0, 0, 0);
    SDL_Texture *texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, 16, 16);
    const std::array<Uint32, 2> COLORS = {0xFFE01020, 0xFF20D040};
    for (int pass = 0; pass < 2; pass++) {
        void *pixels;
        int pitch;
        SDL_LockTexture(texture, nullptr, &pixels, &pitch);
        for (int y = 0; y < 16; y++) {
            auto *row = reinterpret_cast<Uint32 *>(static_cast<Uint8 *>(pixels) + y * pitch);
            std::fill(row, row + 16, COLORS[pass]);
        }
        SDL_UnlockTexture(texture);
        SDL_FRect square{100.0f + 40.0f * static_cast<float>(pass), 100.0f, 16.0f, 16.0f};
        SDL_RenderTexture(renderer, texture, nullptr, &square);
        SDL_FlushRenderer(renderer);
    }
    Rgba first = ReadPixel(108, 108);
    Rgba second = ReadPixel(148, 108);
    Report(Near(first, 0xE0, 0x10, 0x20, 0) && Near(second, 0x20, 0xD0, 0x40, 0), "streaming lock twice a frame", Text(first) + " " + Text(second));
    SDL_RenderPresent(renderer);
    SDL_DestroyTexture(texture);
}

// --- Blend modes and colour scale

void TestBlendModes()
{
    struct Case {
        const char *name;
        SDL_BlendOperation operation;
        Rgba expected;
    };
    // Source (60, 150, 30), destination (100, 100, 100), factors one and one.
    constexpr std::array<Case, 5> CASES = {{{"ADD", SDL_BLENDOPERATION_ADD, {160, 250, 130, 0}},
                                            {"SUBTRACT", SDL_BLENDOPERATION_SUBTRACT, {0, 50, 0, 0}},
                                            {"REV_SUBTRACT", SDL_BLENDOPERATION_REV_SUBTRACT, {40, 0, 70, 0}},
                                            {"MINIMUM", SDL_BLENDOPERATION_MINIMUM, {60, 100, 30, 0}},
                                            {"MAXIMUM", SDL_BLENDOPERATION_MAXIMUM, {100, 150, 100, 0}}}};
    for (const Case &entry : CASES) {
        SDL_BlendMode mode = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE, entry.operation, SDL_BLENDFACTOR_ONE,
                                                        SDL_BLENDFACTOR_ONE, entry.operation);
        ClearScreen(100, 100, 100);
        bool accepted = SDL_SetRenderDrawBlendMode(renderer, mode);
        SDL_SetRenderDrawColor(renderer, 60, 150, 30, 255);
        SDL_FRect square{100.0f, 100.0f, 16.0f, 16.0f};
        SDL_RenderFillRect(renderer, &square);
        Rgba color = ReadPixel(108, 108);
        Report(accepted && Near(color, entry.expected.r, entry.expected.g, entry.expected.b, 1), "custom blend", Describe("%s ", entry.name) + Text(color));
        SDL_RenderPresent(renderer);
    }

    // Factors: destination colour times source alpha plus source times one minus destination colour.
    SDL_BlendMode factors = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ONE_MINUS_DST_COLOR, SDL_BLENDFACTOR_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
                                                       SDL_BLENDFACTOR_ONE_MINUS_DST_COLOR, SDL_BLENDFACTOR_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
    ClearScreen(100, 100, 100);
    bool accepted = SDL_SetRenderDrawBlendMode(renderer, factors);
    SDL_SetRenderDrawColor(renderer, 200, 50, 0, 128);
    SDL_FRect square{100.0f, 100.0f, 16.0f, 16.0f};
    SDL_RenderFillRect(renderer, &square);
    Rgba color = ReadPixel(108, 108);
    // 200 * 155/255 + 100 * 128/255 = 171.8; 50 * 155/255 + 50.2 = 80.6; 0 + 50.2.
    Report(accepted && Near(color, 172, 81, 50, 2), "custom blend factors", Text(color));
    SDL_RenderPresent(renderer);

    SDL_BlendMode separate = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_SRC_ALPHA, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
                                                        SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ZERO, SDL_BLENDOPERATION_ADD);
    // Separate alpha factors, into a target that keeps alpha (drawn in two passes): colour blended by source alpha,
    // alpha replaced by the source's.
    SDL_Texture *target = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 16, 16);
    SDL_SetRenderTarget(renderer, target);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer, 100, 100, 100, 200);
    SDL_RenderClear(renderer);
    accepted = SDL_SetRenderDrawBlendMode(renderer, separate);
    SDL_SetRenderDrawColor(renderer, 200, 50, 0, 128);
    SDL_RenderFillRect(renderer, nullptr);
    color = ReadPixel(8, 8);
    SDL_SetRenderTarget(renderer, nullptr);
    SDL_DestroyTexture(target);
    // 200 * 128/255 + 100 * 127/255 = 150.2; 50 * 128/255 + 49.8 = 74.9; 0 + 49.8; alpha 128.
    Report(accepted && Near(color, 150, 75, 50, 2) && std::abs(color.a - 128) <= 1, "separate alpha factors",
           Text(color) + Describe(" alpha %d", color.a));
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}

// --- Pixel art

// SDL's pixel-art sampling (its shaders' GetPixelArtUV) of a row of texels alternating 255 and 0, texelCount wide, drawn
// pixelCount pixels wide: the grey of pixel column.
int PixelArtReference(int column, int texelCount, int pixelCount)
{
    float box = static_cast<float>(texelCount) / static_cast<float>(pixelCount);
    float coordinate = (static_cast<float>(column) + 0.5f) * box;
    float shifted = coordinate - 0.5f * box;
    float phase = shifted - std::floor(shifted);
    float ramp = std::clamp((phase - (1.0f - box)) / box, 0.0f, 1.0f);
    float sample = std::floor(shifted) + 0.5f + ramp * ramp * (3.0f - 2.0f * ramp);
    // Linear filtering between the texels either side of the sample, clamped at the edges.
    float left = std::floor(sample - 0.5f);
    float weight = sample - 0.5f - left;
    auto texel = [texelCount](float index) {
        int clamped = std::clamp(static_cast<int>(index), 0, texelCount - 1);
        return clamped % 2 == 0 ? 255.0f : 0.0f;
    };
    return static_cast<int>(std::lround(texel(left) * (1.0f - weight) + texel(left + 1.0f) * weight));
}

// A 4 x 4 texture of alternating white and black columns, magnified 6.5 times with SDL_SCALEMODE_PIXELART (swizzled when
// static, linear when streaming), against SDL's sampling; the nearest filter is checked to differ, so the edges blend.
void TestPixelArt()
{
    constexpr int TEXELS = 4;
    constexpr int PIXELS = 26;
    std::array<Uint32, TEXELS * TEXELS> texels{};
    for (int index = 0; index < TEXELS * TEXELS; index++)
        texels[static_cast<size_t>(index)] = (index % TEXELS) % 2 == 0 ? 0xFFFFFFFF : 0xFF000000;
    for (SDL_TextureAccess access : {SDL_TEXTUREACCESS_STATIC, SDL_TEXTUREACCESS_STREAMING}) {
        SDL_Texture *texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, access, TEXELS, TEXELS);
        SDL_UpdateTexture(texture, nullptr, texels.data(), TEXELS * 4);
        SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_PIXELART);
        ClearScreen(40, 40, 40);
        SDL_FRect square{100.0f, 100.0f, static_cast<float>(PIXELS), static_cast<float>(PIXELS)};
        SDL_RenderTexture(renderer, texture, nullptr, &square);
        SDL_Rect row{100, 110, PIXELS, 1};
        SDL_Surface *surface = SDL_RenderReadPixels(renderer, &row);
        int worst = 0;
        int blended = 0;
        std::string greys;
        for (int column = 0; surface != nullptr && column < PIXELS; column++) {
            Uint8 grey;
            SDL_ReadSurfacePixel(surface, column, 0, &grey, nullptr, nullptr, nullptr);
            int expected = PixelArtReference(column, TEXELS, PIXELS);
            worst = std::max(worst, std::abs(grey - expected));
            if (expected != 0 && expected != 255)
                blended++;
            greys += Describe(" %d/%d", grey, expected);
        }
        SDL_DestroySurface(surface);
        bool passed = surface != nullptr && worst <= 8 && blended > 0;
        const char *layout = access == SDL_TEXTUREACCESS_STATIC ? "swizzled" : "linear";
        Report(passed, "pixel art", Describe("%s: worst difference %d over %d columns (%d blended edges):", layout, worst, PIXELS, blended) + greys);
        SDL_RenderPresent(renderer);
        SDL_DestroyTexture(texture);
    }
}

void TestColorScale()
{
    constexpr std::array<float, 3> SCALES = {1.0f, 2.0f, 4.0f};
    SDL_Texture *white = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STATIC, 4, 4);
    std::array<Uint32, 16> texels{};
    texels.fill(0xFFFFFFFF);
    SDL_UpdateTexture(white, nullptr, texels.data(), 16);
    SDL_SetTextureColorMod(white, 30, 40, 50);
    for (float scale : SCALES) {
        ClearScreen(0, 0, 0);
        SDL_SetRenderColorScale(renderer, scale);
        SDL_SetRenderDrawColor(renderer, 30, 40, 50, 255);
        SDL_FRect square{100.0f, 100.0f, 16.0f, 16.0f};
        SDL_RenderFillRect(renderer, &square);
        SDL_FRect textured{140.0f, 100.0f, 16.0f, 16.0f};
        SDL_RenderTexture(renderer, white, nullptr, &textured);
        SDL_SetRenderColorScale(renderer, 1.0f);
        Rgba filled = ReadPixel(108, 108);
        Rgba modulated = ReadPixel(148, 108);
        int r = static_cast<int>(30 * scale);
        int g = static_cast<int>(40 * scale);
        int b = static_cast<int>(50 * scale);
        int tolerance = static_cast<int>(scale) + 1;
        Report(Near(filled, r, g, b, tolerance) && Near(modulated, r, g, b, tolerance), "colour scale",
               Describe("%.0f: ", static_cast<double>(scale)) + Text(filled) + " " + Text(modulated));
        SDL_RenderPresent(renderer);
    }
    SDL_DestroyTexture(white);
}

// --- Interop with xodk::graphics

// The title's own state owner, for its drawing between SDL's batches.
constexpr gpu::StateOwner TITLE_STATE_OWNER{"sdl_render test"};

void TestInterop()
{
    SDL_PropertiesID rendererProperties = SDL_GetRendererProperties(renderer);
    void *owner = SDL_GetPointerProperty(rendererProperties, "XODK.renderer.gpu_state_owner", nullptr);
    Report(owner != nullptr, "interop: renderer state owner", Describe("%p", owner));

    SDL_Texture *target = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 64, 64);
    SDL_PropertiesID properties = SDL_GetTextureProperties(target);
    void *memory = SDL_GetPointerProperty(properties, "XODK.texture.gpu_memory", nullptr);
    auto address = static_cast<uint32_t>(SDL_GetNumberProperty(properties, "XODK.texture.gpu_address", 0));
    auto pitch = static_cast<uint32_t>(SDL_GetNumberProperty(properties, "XODK.texture.gpu_pitch", 0));
    auto surfaceFormat = static_cast<uint32_t>(SDL_GetNumberProperty(properties, "XODK.texture.gpu_surface_format", 0));
    bool handles = memory != nullptr && address == gpu::PhysicalAddressOf(memory) && pitch >= 64 * 4
                   && surfaceFormat == NV097_SET_SURFACE_FORMAT_COLOR_LE_A8R8G8B8;
    Report(handles, "interop: texture handles", Describe("memory %p address %08x pitch %u format %u", memory, address, pitch, surfaceFormat));

    // SDL clears the target, the title fills a square of it with its own GPU calls (and leaves the 3D engine in a state
    // SDL does not use), then SDL draws the target on the screen and a rectangle beside it.
    ClearScreen(0, 0, 0);
    SDL_SetRenderTarget(renderer, target);
    SDL_SetRenderDrawColor(renderer, 0, 0, 255, 255);
    SDL_RenderClear(renderer);
    SDL_SetRenderTarget(renderer, nullptr);
    SDL_FlushRenderer(renderer);

    static_cast<void>(gpu::ClaimState(TITLE_STATE_OWNER));
    gpu::RenderTarget surface;
    surface.color = memory;
    surface.width = 64;
    surface.height = 64;
    surface.colorPitch = pitch;
    bool targeted = gpu::SetRenderTarget(surface);
    gpu::Fill(16, 16, 32, 32, 0xFFFFC020);
    gpu::PushBuffer push = gpu::BeginPush();
    push.SetBlendEnabled(true)
        .SetBlendSourceFactor(gpu::BlendFactor::ZERO)
        .SetBlendDestinationFactor(gpu::BlendFactor::ZERO)
        .SetAlphaTestEnabled(true)
        .SetAlphaFunction(gpu::CompareFunction::NEVER)
        .SetCullFaceEnabled(true)
        .SetCullFace(gpu::CullFace::FRONT_AND_BACK)
        .SetTextureControl0(1, true, 0, 0)
        .SetColorMask(0)
        .SetViewportOffset(300.0f, 300.0f, 0.0f, 0.0f)
        .SetTransformMode(gpu::TransformMode::PROGRAM, gpu::TransformRange::USER)
        .SetVertexArrayFormat(gpu::VertexAttribute::POSITION, gpu::VertexFormat::SHORT, 4, 64);
    gpu::EndPush(push);

    SDL_FRect square{100.0f, 100.0f, 64.0f, 64.0f};
    SDL_RenderTexture(renderer, target, nullptr, &square);
    SDL_SetRenderDrawColor(renderer, 40, 200, 90, 255);
    SDL_FRect beside{200.0f, 100.0f, 16.0f, 16.0f};
    SDL_RenderFillRect(renderer, &beside);
    Rgba titleFill = ReadPixel(132, 132);
    Rgba sdlClear = ReadPixel(104, 104);
    Rgba sdlFill = ReadPixel(208, 108);
    Report(targeted && Near(titleFill, 255, 192, 32, 0) && Near(sdlClear, 0, 0, 255, 0) && Near(sdlFill, 40, 200, 90, 0),
           "interop: SDL, title, SDL", Text(titleFill) + " " + Text(sdlClear) + " " + Text(sdlFill));
    SDL_RenderPresent(renderer);
    SDL_DestroyTexture(target);
}

// --- Destroying and creating the renderer

void TestRecreate()
{
    constexpr int TIMES = 100;
    SDL_DestroyRenderer(renderer);
    renderer = nullptr;
    size_t heapFirst = 0;
    size_t heapLast = 0;
    int created = 0;
    int drawn = 0;
    gpu::MemoryStatistics first{};
    gpu::MemoryStatistics last{};
    for (int time = 0; time < TIMES; time++) {
        renderer = SDL_CreateRenderer(window, nullptr);
        if (renderer == nullptr)
            break;
        created++;
        SDL_Texture *texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, 32, 32);
        ClearScreen(0, static_cast<Uint8>(time), 0);
        SDL_FRect square{10.0f, 10.0f, 32.0f, 32.0f};
        SDL_RenderTexture(renderer, texture, nullptr, &square);
        if (ReadPixel(300, 300).g == time)
            drawn++;
        SDL_RenderPresent(renderer);
        SDL_DestroyTexture(texture);
        if (time == 0)
            first = gpu::GetMemoryStatistics();
        if (time == TIMES - 1)
            last = gpu::GetMemoryStatistics();
        SDL_DestroyRenderer(renderer);
        renderer = nullptr;
        if (time == 0)
            heapFirst = mallinfo().uordblks;
        if (time == TIMES - 1)
            heapLast = mallinfo().uordblks;
    }
    renderer = SDL_CreateRenderer(window, nullptr);
    // After the first destruction and after the last: what SDL sets up once (hints, properties) is in both.
    std::string detail = Describe("%d created, %d drew; heap used %u -> %u bytes; GPU heap used %u -> %u, blocks %u -> %u", created, drawn,
                                  static_cast<unsigned>(heapFirst), static_cast<unsigned>(heapLast), static_cast<unsigned>(first.usedBytes),
                                  static_cast<unsigned>(last.usedBytes), first.allocationCount, last.allocationCount);
    // A leak grows the heap every round; SDL makes a few one-off allocations later on (its event queue, error strings;
    // 8 bytes on a 1.6), so the heap may grow by less than a byte per round.
    bool heapKept = heapLast < heapFirst + static_cast<size_t>(TIMES);
    bool passed = created == TIMES && drawn == TIMES && heapKept && last.usedBytes <= first.usedBytes
                  && last.allocationCount <= first.allocationCount;
    Report(passed, "destroy and create 100x", detail);
}

}  // namespace

int main(int, char **)
{
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::printf("sdl_render: FAIL SDL_Init %s\n", SDL_GetError());
        return 1;
    }
    if (!SDL_CreateWindowAndRenderer("sdl_render", SCREEN_WIDTH, SCREEN_HEIGHT, 0, &window, &renderer)) {
        std::printf("sdl_render: FAIL window %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetRenderVSync(renderer, 1);
    status::Begin("drivers");
    TestDrivers();
    status::Begin("vsync");
    TestVSync();
    status::Begin("large scene");
    TestLargeScene();
    status::Begin("texture formats");
    TestFormats();
    status::Begin("streaming");
    TestStreaming();
    status::Begin("blend modes");
    TestBlendModes();
    status::Begin("pixel art");
    TestPixelArt();
    status::Begin("colour scale");
    TestColorScale();
    status::Begin("interop");
    TestInterop();
    status::Begin("destroy and create");
    TestRecreate();
    std::printf("sdl_render: done, %d failures\n", failures);
    status::Finish();

    for (;;) {
        ClearScreen(failures == 0 ? 0 : 160, failures == 0 ? 120 : 0, 0);
        status::RenderOverFrame(renderer);
        SDL_RenderPresent(renderer);
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            // Events are not used; the title waits to be captured.
        }
    }
}
