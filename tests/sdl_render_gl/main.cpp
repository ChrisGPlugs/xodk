// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// SDL's OpenGL renderer ("opengl") on XODK's OpenGL 1.5 against the NV2A renderer ("xodk_nv2a"): the same eight panels
// of the sdl3 sample's kinds (clear and filled rectangles, lines and points, a scaled texture, colour and alpha
// modulation, a rotated and flipped texture, a render target, geometry with vertex colours, the blend modes, a clip
// rectangle) drawn by each renderer, read back with SDL_RenderReadPixels and compared panel by panel. Each check prints
// "sdl_render_gl: PASS ..." or "sdl_render_gl: FAIL ..." to the debug output; the title then keeps showing the OpenGL
// renderer's panels.

#include <SDL3/SDL.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <xodk.hpp>
#include <vector>

namespace {

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;
constexpr int PANEL_WIDTH = 160;
constexpr int PANEL_HEIGHT = 240;
constexpr int PANELS = 8;
// A pixel differs when a channel is this far apart; a panel matches when at most this share of its pixels differ (edges
// of lines and rotated texels may fall either way).
constexpr int CHANNEL_TOLERANCE = 24;
constexpr double PANEL_TOLERANCE = 0.02;

int passed = 0;
int failed = 0;

void Report(bool ok, const char *check, const char *detail = "")
{
    if (ok)
        passed++;
    else
        failed++;
    std::printf("sdl_render_gl: %s %s (%s)\n", ok ? "PASS" : "FAIL", check, detail);
}

const char *const PANEL_NAMES[PANELS] = {"clear and filled rectangles", "lines and points",   "a scaled texture", "colour and alpha modulation",
                                         "rotated and flipped texture", "a render target",    "geometry",         "blend modes and a clip rectangle"};

// A 32 x 32 texture of four coloured quadrants with a white border, half transparent at the top right.
SDL_Texture *CreateQuadrantTexture(SDL_Renderer *renderer)
{
    SDL_Surface *surface = SDL_CreateSurface(32, 32, SDL_PIXELFORMAT_ARGB8888);
    if (surface == nullptr)
        return nullptr;
    const Uint32 colors[4] = {0xFFFF2020, 0xFF20FF20, 0xFF2020FF, 0x80FFFF20};
    for (int y = 0; y < 32; y++) {
        auto *row = reinterpret_cast<Uint32 *>(static_cast<Uint8 *>(surface->pixels) + y * surface->pitch);
        for (int x = 0; x < 32; x++) {
            bool border = x == 0 || y == 0 || x == 31 || y == 31;
            row[x] = border ? 0xFFFFFFFF : colors[(y >= 16 ? 2 : 0) + (x >= 16 ? 1 : 0)];
        }
    }
    SDL_Texture *texture = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_DestroySurface(surface);
    if (texture != nullptr)
        SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
    return texture;
}

// The panels: each draws inside (x, 0) to (x + 160, 240) or (x - 640, 240) to ... for the second row.
void DrawPanels(SDL_Renderer *renderer, SDL_Texture *quadrants, SDL_Texture *target)
{
    SDL_SetRenderTarget(renderer, nullptr);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer, 20, 30, 60, 255);
    SDL_RenderClear(renderer);
    auto origin = [](int panel) {
        return SDL_FPoint{static_cast<float>((panel % 4) * PANEL_WIDTH), static_cast<float>((panel / 4) * PANEL_HEIGHT)};
    };

    // 0: filled rectangles.
    SDL_FPoint o = origin(0);
    for (int index = 0; index < 4; index++) {
        SDL_SetRenderDrawColor(renderer, static_cast<Uint8>(60 * index + 40), static_cast<Uint8>(200 - 40 * index), 120, 255);
        SDL_FRect rectangle{o.x + 10.0f + 30.0f * index, o.y + 20.0f + 40.0f * index, 60.0f, 50.0f};
        SDL_RenderFillRect(renderer, &rectangle);
    }

    // 1: lines and points.
    o = origin(1);
    SDL_SetRenderDrawColor(renderer, 255, 255, 0, 255);
    for (int index = 0; index < 8; index++)
        SDL_RenderLine(renderer, o.x + 10.0f, o.y + 10.0f + 25.0f * index, o.x + 150.0f, o.y + 10.0f + 25.0f * index);
    SDL_SetRenderDrawColor(renderer, 0, 255, 255, 255);
    for (int index = 0; index < 20; index++)
        SDL_RenderPoint(renderer, o.x + 10.0f + 7.0f * index, o.y + 220.0f);
    SDL_FRect outline{o.x + 40.0f, o.y + 40.0f, 80.0f, 120.0f};
    SDL_RenderRect(renderer, &outline);

    // 2: a scaled texture.
    o = origin(2);
    SDL_SetTextureBlendMode(quadrants, SDL_BLENDMODE_NONE);
    SDL_FRect scaled{o.x + 16.0f, o.y + 40.0f, 128.0f, 128.0f};
    SDL_RenderTexture(renderer, quadrants, nullptr, &scaled);

    // 3: colour and alpha modulation, blended.
    o = origin(3);
    SDL_SetTextureBlendMode(quadrants, SDL_BLENDMODE_BLEND);
    SDL_SetTextureColorMod(quadrants, 255, 128, 64);
    SDL_SetTextureAlphaMod(quadrants, 160);
    SDL_FRect modulated{o.x + 16.0f, o.y + 40.0f, 128.0f, 128.0f};
    SDL_RenderTexture(renderer, quadrants, nullptr, &modulated);
    SDL_SetTextureColorMod(quadrants, 255, 255, 255);
    SDL_SetTextureAlphaMod(quadrants, 255);

    // 4: rotated and flipped.
    o = origin(4);
    SDL_SetTextureBlendMode(quadrants, SDL_BLENDMODE_NONE);
    SDL_FRect rotated{o.x + 32.0f, o.y + 56.0f, 96.0f, 96.0f};
    SDL_RenderTextureRotated(renderer, quadrants, nullptr, &rotated, 30.0, nullptr, SDL_FLIP_HORIZONTAL);

    // 5: a render target drawn into, then drawn.
    o = origin(5);
    SDL_SetRenderTarget(renderer, target);
    SDL_SetRenderDrawColor(renderer, 90, 20, 90, 255);
    SDL_RenderClear(renderer);
    SDL_SetRenderDrawColor(renderer, 250, 200, 40, 255);
    SDL_FRect inner{16.0f, 16.0f, 64.0f, 32.0f};
    SDL_RenderFillRect(renderer, &inner);
    SDL_FRect small{70.0f, 70.0f, 40.0f, 40.0f};
    SDL_RenderTexture(renderer, quadrants, nullptr, &small);
    SDL_SetRenderTarget(renderer, nullptr);
    SDL_FRect targetPlace{o.x + 16.0f, o.y + 56.0f, 128.0f, 128.0f};
    SDL_RenderTexture(renderer, target, nullptr, &targetPlace);

    // 6: geometry with vertex colours.
    o = origin(6);
    SDL_Vertex vertices[3] = {
        {{o.x + 80.0f, o.y + 20.0f}, {1.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},
        {{o.x + 150.0f, o.y + 200.0f}, {0.0f, 1.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},
        {{o.x + 10.0f, o.y + 200.0f}, {0.0f, 0.0f, 1.0f, 1.0f}, {0.0f, 0.0f}},
    };
    SDL_RenderGeometry(renderer, nullptr, vertices, 3, nullptr, 0);

    // 7: blend modes and a clip rectangle.
    o = origin(7);
    SDL_Rect clip{static_cast<int>(o.x) + 10, static_cast<int>(o.y) + 10, 140, 200};
    SDL_SetRenderClipRect(renderer, &clip);
    const SDL_BlendMode modes[4] = {SDL_BLENDMODE_BLEND, SDL_BLENDMODE_ADD, SDL_BLENDMODE_MOD, SDL_BLENDMODE_MUL};
    for (int index = 0; index < 4; index++) {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(renderer, 200, 100, 50, 255);
        SDL_FRect under{o.x, o.y + 10.0f + 55.0f * index, 160.0f, 45.0f};
        SDL_RenderFillRect(renderer, &under);
        SDL_SetRenderDrawBlendMode(renderer, modes[index]);
        SDL_SetRenderDrawColor(renderer, 40, 160, 220, 128);
        SDL_FRect over{o.x + 60.0f, o.y + 20.0f + 55.0f * index, 120.0f, 25.0f};
        SDL_RenderFillRect(renderer, &over);
    }
    SDL_SetRenderClipRect(renderer, nullptr);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}

// Draws the panels with renderer driver and reads the window back as XRGB8888 pixels; empty when the renderer fails.
std::vector<Uint32> DrawWith(SDL_Window *window, const char *driver)
{
    std::vector<Uint32> pixels;
    SDL_Renderer *renderer = SDL_CreateRenderer(window, driver);
    char check[96];
    std::snprintf(check, sizeof(check), "SDL_CreateRenderer(\"%s\")", driver);
    const char *name = renderer != nullptr ? SDL_GetRendererName(renderer) : nullptr;
    Report(renderer != nullptr && name != nullptr && std::strcmp(name, driver) == 0, check, renderer != nullptr ? name : SDL_GetError());
    if (renderer == nullptr)
        return pixels;
    std::printf("sdl_render_gl: running the panels with %s\n", driver);
    SDL_Texture *quadrants = CreateQuadrantTexture(renderer);
    SDL_Texture *target = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 128, 128);
    std::snprintf(check, sizeof(check), "%s: textures and a render target", driver);
    Report(quadrants != nullptr && target != nullptr, check, SDL_GetError());
    if (quadrants != nullptr && target != nullptr) {
        // A clear of a colour of its own read back first: the panels' pixels are the renderer's, not the last one's.
        SDL_SetRenderDrawColor(renderer, 255, 0, 255, 255);
        SDL_RenderClear(renderer);
        SDL_Rect corner{0, 0, 1, 1};
        SDL_Surface *cleared = SDL_RenderReadPixels(renderer, &corner);
        Uint8 r = 0;
        Uint8 g = 0;
        Uint8 b = 0;
        bool magenta = cleared != nullptr && SDL_ReadSurfacePixel(cleared, 0, 0, &r, &g, &b, nullptr) && r == 255 && g == 0 && b == 255;
        SDL_DestroySurface(cleared);
        std::snprintf(check, sizeof(check), "%s: a clear reads back", driver);
        char detail[32];
        std::snprintf(detail, sizeof(detail), "%d %d %d", r, g, b);
        Report(magenta, check, detail);
        DrawPanels(renderer, quadrants, target);
        SDL_Surface *read = SDL_RenderReadPixels(renderer, nullptr);
        SDL_Surface *converted = read != nullptr ? SDL_ConvertSurface(read, SDL_PIXELFORMAT_XRGB8888) : nullptr;
        if (converted != nullptr && converted->w == WIDTH && converted->h == HEIGHT) {
            pixels.resize(static_cast<size_t>(WIDTH) * HEIGHT);
            for (int y = 0; y < HEIGHT; y++)
                std::memcpy(&pixels[static_cast<size_t>(y) * WIDTH], static_cast<Uint8 *>(converted->pixels) + y * converted->pitch, WIDTH * 4);
        }
        std::snprintf(check, sizeof(check), "%s: SDL_RenderReadPixels", driver);
        Report(!pixels.empty(), check, SDL_GetError());
        SDL_DestroySurface(converted);
        SDL_DestroySurface(read);
        SDL_RenderPresent(renderer);
    }
    SDL_DestroyTexture(target);
    SDL_DestroyTexture(quadrants);
    SDL_DestroyRenderer(renderer);
    return pixels;
}

void ComparePanels(const std::vector<Uint32> &reference, const std::vector<Uint32> &tested)
{
    for (int panel = 0; panel < PANELS; panel++) {
        int left = (panel % 4) * PANEL_WIDTH;
        int top = (panel / 4) * PANEL_HEIGHT;
        int differing = 0;
        int largest = 0;
        for (int y = top; y < top + PANEL_HEIGHT; y++) {
            for (int x = left; x < left + PANEL_WIDTH; x++) {
                Uint32 a = reference[static_cast<size_t>(y) * WIDTH + x];
                Uint32 b = tested[static_cast<size_t>(y) * WIDTH + x];
                int difference = 0;
                for (int shift = 0; shift < 24; shift += 8)
                    difference = std::max(difference, std::abs(static_cast<int>((a >> shift) & 0xFF) - static_cast<int>((b >> shift) & 0xFF)));
                largest = std::max(largest, difference);
                if (difference > CHANNEL_TOLERANCE)
                    differing++;
            }
        }
        double share = static_cast<double>(differing) / (PANEL_WIDTH * PANEL_HEIGHT);
        char check[96];
        char detail[96];
        std::snprintf(check, sizeof(check), "panel %d, %s, matches xodk_nv2a", panel, PANEL_NAMES[panel]);
        std::snprintf(detail, sizeof(detail), "%d pixels differ (%.2f%%), largest difference %d", differing, share * 100.0, largest);
        Report(share <= PANEL_TOLERANCE, check, detail);
    }
}

}  // namespace

int main()
{
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::printf("sdl_render_gl: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Window *window = SDL_CreateWindow("SDL OpenGL renderer test", WIDTH, HEIGHT, 0);
    if (window == nullptr) {
        std::printf("sdl_render_gl: SDL_CreateWindow: %s\n", SDL_GetError());
        return 1;
    }
    std::printf("sdl_render_gl: start\n");
    SDL_Renderer *probe = SDL_CreateRenderer(window, nullptr);
    const char *defaultName = probe != nullptr ? SDL_GetRendererName(probe) : "none";
    Report(probe != nullptr && std::strcmp(defaultName, "xodk_nv2a") == 0, "the default renderer is still xodk_nv2a", defaultName);
    SDL_DestroyRenderer(probe);
    std::vector<Uint32> reference = DrawWith(window, "xodk_nv2a");
    std::vector<Uint32> tested = DrawWith(window, "opengl");
    if (!reference.empty() && !tested.empty())
        ComparePanels(reference, tested);
    std::printf("sdl_render_gl: done, %d passed, %d failed\n", passed, failed);

    SDL_Renderer *renderer = SDL_CreateRenderer(window, "opengl");
    if (renderer == nullptr)
        return 1;
    SDL_Texture *quadrants = CreateQuadrantTexture(renderer);
    SDL_Texture *target = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 128, 128);
    for (;;) {
        DrawPanels(renderer, quadrants, target);
        SDL_RenderPresent(renderer);
    }
}
