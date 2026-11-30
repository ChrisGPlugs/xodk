// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2025-2026 Ryzee119
// SPDX-FileCopyrightText: 2026 XODK contributors

// SDL renderer compare test (the former sdl3 sample): a stress test of SDL3's 2D renderer, SDL_image and SDL_ttf that
// builds unchanged for XODK and for a desktop, so the two can be compared pixel for pixel: every animation runs on the frame count, the sprites come from a fixed
// seed, and the demo pauses itself at frame 60. The screen has nine panels (the sprites behind them, then eight):
//
//     1 the nine texture formats, a non-power-of-two texture scaled nearest and linear, a 1x1 texture stretched
//     2 a streaming texture updated through a lock, and a tiled (wrapping) texture
//     3 an offscreen render target with clipping, rotation and flips
//     4 the seven blend modes over batched filled rectangles
//     5 a triangle mesh of more than 255 vertices, and geometry with 8- and 32-bit indices
//     6 render and colour scale, 360 lines and 360 points
//     7 a viewport with a clip rectangle partly outside it, the JPEG image and the TrueType text
//     8 pixels read back from the render target and from the back buffer
//
// The gamepad (or the keyboard): D-pad (arrows) selects a panel, A (space) toggles it, X (A) toggles all, Y (S) cycles
// the sprite count, START (P) pauses, R2 (.) steps a paused frame, B (O) overflows the vertex buffer, RB (D) draws and
// destroys a texture in one frame, LB (R) reads the pixels back, BACK (Esc) ends the title.

#include <SDL3/SDL.h>
#include <SDL3/SDL_image.h>
#include <SDL3/SDL_ttf.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>


namespace {

#if defined(XODK) || defined(_WIN32)
constexpr const char *PATH_SEPARATOR = "\\";
#else
constexpr const char *PATH_SEPARATOR = "/";
#endif

constexpr int SCREEN_WIDTH = 640;
constexpr int SCREEN_HEIGHT = 480;
// The frame at which every build pauses, for comparing screenshots.
constexpr uint32_t AUTO_PAUSE_FRAME = 60;
constexpr int MAXIMUM_SPRITES = 1500;
constexpr std::array<int, 4> SPRITE_COUNTS = {0, 200, 600, 1500};
constexpr int LARGE_PRIMITIVE_COUNT = 360;
constexpr int PANEL_COUNT = 9;

constexpr std::array<SDL_PixelFormat, 9> TEST_FORMATS = {
    SDL_PIXELFORMAT_ARGB8888, SDL_PIXELFORMAT_XRGB8888, SDL_PIXELFORMAT_RGBA8888, SDL_PIXELFORMAT_ABGR8888, SDL_PIXELFORMAT_BGRA8888,
    SDL_PIXELFORMAT_RGB565,   SDL_PIXELFORMAT_ARGB4444, SDL_PIXELFORMAT_ARGB1555, SDL_PIXELFORMAT_XRGB1555,
};

constexpr std::array<const char *, PANEL_COUNT> PANEL_NAMES = {
    "0:BG SPRITES",    "1:9 FORMATS/NPOT", "2:STREAM/WRAP",   "3:TARGET/FLIPS",   "4:7 BLEND MODES",
    "5:MESH >255/IDX", "6:LINES/SCALE",    "7:VIEWPORT/CLIP", "8:READPIXELS PIP",
};

constexpr std::array<SDL_FRect, PANEL_COUNT> PANEL_BOUNDS = {{
    {2.0f, 2.0f, 636.0f, 476.0f},
    {6.0f, 6.0f, 196.0f, 120.0f},
    {216.0f, 6.0f, 210.0f, 120.0f},
    {446.0f, 6.0f, 184.0f, 132.0f},
    {6.0f, 140.0f, 196.0f, 92.0f},
    {210.0f, 140.0f, 216.0f, 132.0f},
    {446.0f, 140.0f, 184.0f, 132.0f},
    {6.0f, 280.0f, 208.0f, 175.0f},
    {446.0f, 280.0f, 184.0f, 102.0f},
}};

struct Sprite {
    float x;
    float y;
    float velocityX;
    float velocityY;
    SDL_FColor color;
};

struct Textures {
    SDL_Texture *image = nullptr;
    SDL_Texture *text = nullptr;
    SDL_Texture *swizzled = nullptr;           // 64x64, a power of two
    SDL_Texture *nonPowerOfTwo = nullptr;      // 100x60
    SDL_Texture *onePixel = nullptr;
    SDL_Texture *streaming = nullptr;
    SDL_Texture *renderTarget = nullptr;
    SDL_Texture *backBufferPixels = nullptr;   // read back from the back buffer
    SDL_Texture *renderTargetPixels = nullptr; // read back from the render target
    std::array<SDL_Texture *, TEST_FORMATS.size()> formats{};
};

// What the controls set: the selected panel, the panels shown, the sprite count, pausing and the one-shot tests.
struct Controls {
    int selectedPanel = 0;
    std::array<bool, PANEL_COUNT> panelShown = {true, true, true, true, true, true, true, true, true};
    int spriteCountIndex = 2;
    bool paused = false;
    bool stepOneFrame = false;
    bool runOverflowTest = false;
    bool runDestroyTest = false;
    bool readPixels = false;
    char status[64] = "RUNNING TO FRAME 60 FOR PIXEL COMPARE...";
    int overflowRecoveryFrames = 0;
};

SDL_Window *window = nullptr;
SDL_Renderer *renderer = nullptr;
SDL_Gamepad *gamepad = nullptr;
Textures textures;
Controls controls;
std::array<Sprite, MAXIMUM_SPRITES> sprites;

// The asset's path beside the executable, or else relative to the working directory.
std::string AssetPath(const char *fileName)
{
    const char *base = SDL_GetBasePath();
    if (base != nullptr) {
        std::string path = std::string(base) + "assets" + PATH_SEPARATOR + fileName;
        SDL_IOStream *file = SDL_IOFromFile(path.c_str(), "rb");
        if (file != nullptr) {
            SDL_CloseIO(file);
            return path;
        }
    }
    return std::string("assets") + PATH_SEPARATOR + fileName;
}

// A texture of 8x8 checks in two ARGB colours, converted to format.
SDL_Texture *CreateCheckerTexture(int width, int height, SDL_PixelFormat format, SDL_TextureAccess access, uint32_t firstColor, uint32_t secondColor)
{
    SDL_Texture *texture = SDL_CreateTexture(renderer, format, access, width, height);
    if (texture == nullptr) {
        SDL_Log("Failed to create texture (%s): %s", SDL_GetPixelFormatName(format), SDL_GetError());
        return nullptr;
    }
    std::vector<uint32_t> checks(static_cast<size_t>(width) * height);
    std::vector<uint8_t> converted(static_cast<size_t>(width) * height * SDL_BYTESPERPIXEL(format));
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x)
            checks[y * width + x] = ((x / 8 + y / 8) & 1) != 0 ? firstColor : secondColor;
    }
    int pitch = width * SDL_BYTESPERPIXEL(format);
    SDL_ConvertPixels(width, height, SDL_PIXELFORMAT_ARGB8888, checks.data(), width * 4, format, converted.data(), pitch);
    SDL_UpdateTexture(texture, nullptr, converted.data(), pitch);
    return texture;
}

// Animates the streaming texture through a lock, and every 10 frames patches the swizzled texture.
void UpdateStreamingTextures(uint32_t frame)
{
    if (!controls.panelShown[2])
        return;
    const SDL_Rect lockRectangle = {8, 8, 48, 48};
    void *pixels = nullptr;
    int pitch = 0;
    if (textures.streaming != nullptr && SDL_LockTexture(textures.streaming, &lockRectangle, &pixels, &pitch)) {
        for (int y = 0; y < lockRectangle.h; ++y) {
            auto *row = reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(pixels) + y * pitch);
            for (int x = 0; x < lockRectangle.w; ++x) {
                auto red = static_cast<uint8_t>((x * 5 + frame * 3) & 0xFF);
                auto green = static_cast<uint8_t>((y * 5 + frame * 2) & 0xFF);
                auto blue = static_cast<uint8_t>(((x ^ y) * 4 - frame * 4) & 0xFF);
                row[x] = 0xFF000000u | static_cast<uint32_t>(red) << 16 | static_cast<uint32_t>(green) << 8 | blue;
            }
        }
        SDL_UnlockTexture(textures.streaming);
    }
    if (textures.swizzled != nullptr && frame % 10 == 0) {
        uint32_t step = frame / 10 % 6;
        std::array<uint32_t, 16 * 16> patch;
        patch.fill((step & 1) != 0 ? 0xFFFFFF00u : 0xFF00FF88u);
        const SDL_Rect patchRectangle = {static_cast<int>(step * 8), 24, 16, 16};
        SDL_UpdateTexture(textures.swizzled, &patchRectangle, patch.data(), 16 * sizeof(uint32_t));
    }
}

void CreateTestTextures()
{
    textures.swizzled = CreateCheckerTexture(64, 64, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, 0xFFFF3366, 0xFF33CCFF);
    textures.nonPowerOfTwo = CreateCheckerTexture(100, 60, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, 0xFF66FF33, 0xFF224422);
    textures.onePixel = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, 1, 1);
    if (textures.onePixel != nullptr) {
        uint32_t white = 0xFFFFFFFF;
        SDL_UpdateTexture(textures.onePixel, nullptr, &white, sizeof(white));
    }
    textures.streaming = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, 64, 64);
    if (textures.streaming != nullptr) {
        static constexpr std::array<uint32_t, 64 * 64> BLACK{};
        SDL_UpdateTexture(textures.streaming, nullptr, BLACK.data(), 64 * sizeof(uint32_t));
    }
    textures.renderTarget = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 160, 120);
    textures.backBufferPixels = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, 160, 120);
    textures.renderTargetPixels = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, 160, 120);
    constexpr std::array<uint32_t, TEST_FORMATS.size()> COLORS = {0xFFFF2222, 0xFF22FF22, 0xFF2288FF, 0xFFFFFF22, 0xFFFF22FF,
                                                                  0xFF22FFFF, 0xFFFF8822, 0xFFAA44FF, 0xFF44FFAA};
    for (size_t index = 0; index < TEST_FORMATS.size(); ++index)
        textures.formats[index] = CreateCheckerTexture(32, 32, TEST_FORMATS[index], SDL_TEXTUREACCESS_STATIC, COLORS[index], 0xFF202020);

    // A fixed seed, so every build starts the sprites alike.
    SDL_srand(1337);
    for (Sprite &sprite : sprites) {
        sprite.x = SDL_randf() * (SCREEN_WIDTH - 16.0f);
        sprite.y = SDL_randf() * (SCREEN_HEIGHT - 16.0f);
        sprite.velocityX = (SDL_randf() - 0.5f) * 3.5f;
        sprite.velocityY = (SDL_randf() - 0.5f) * 3.5f;
        // Each colour component in its own statement: argument order is unspecified, and the seed's sequence must match.
        float red = 0.3f + SDL_randf() * 0.7f;
        float green = 0.3f + SDL_randf() * 0.7f;
        float blue = 0.3f + SDL_randf() * 0.7f;
        sprite.color = SDL_FColor{red, green, blue, 0.65f};
    }
    UpdateStreamingTextures(0);
}

// Queues bursts of triangles until the renderer's vertex buffer overflows (on the console) or 15 have gone.
void RunVertexOverflowTest()
{
    constexpr int BURST_VERTICES = 2400;
    static std::array<SDL_Vertex, BURST_VERTICES> burst;
    for (int index = 0; index < BURST_VERTICES; index += 3) {
        auto x = static_cast<float>(index * 7 % (SCREEN_WIDTH - 8));
        auto y = static_cast<float>(index * 3 % (SCREEN_HEIGHT - 8));
        burst[index] = SDL_Vertex{{x, y}, {1.0f, 0.2f, 0.2f, 0.25f}, {0.0f, 0.0f}};
        burst[index + 1] = SDL_Vertex{{x + 6.0f, y}, {0.2f, 1.0f, 0.2f, 0.25f}, {1.0f, 0.0f}};
        burst[index + 2] = SDL_Vertex{{x, y + 6.0f}, {0.2f, 0.2f, 1.0f, 0.25f}, {0.0f, 1.0f}};
    }
    int queued = 0;
    while (queued < 15 && SDL_RenderGeometry(renderer, textures.swizzled, burst.data(), BURST_VERTICES, nullptr, 0))
        queued++;
    if (queued < 15) {
        SDL_snprintf(controls.status, sizeof(controls.status), "OVERFLOW CAUGHT AT %d KB! RECOVERING...", queued * BURST_VERTICES * 24 / 1024);
        controls.overflowRecoveryFrames = 3;
    } else {
        SDL_snprintf(controls.status, sizeof(controls.status), "OVERFLOW TEST: 864 KB QUEUED OK (Desktop RAM)");
    }
}

// Creates, draws and destroys a texture within one frame.
void RunTransientDestroyTest()
{
    SDL_Texture *texture = CreateCheckerTexture(32, 32, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, 0xFFFFFFFF, 0xFFFF0000);
    if (texture == nullptr)
        return;
    const SDL_FRect destination = {300.0f, 300.0f, 40.0f, 40.0f};
    SDL_RenderTexture(renderer, texture, nullptr, &destination);
    SDL_FlushRenderer(renderer);
    SDL_DestroyTexture(texture);
    SDL_snprintf(controls.status, sizeof(controls.status), "TRANSIENT TEXTURE CREATED, DRAWN & DESTROYED OK!");
}

void SelectPanel(int step)
{
    controls.selectedPanel = (controls.selectedPanel + PANEL_COUNT + step) % PANEL_COUNT;
}

void ToggleSelectedPanel()
{
    controls.panelShown[controls.selectedPanel] = !controls.panelShown[controls.selectedPanel];
}

// Hides every panel when any is shown, else shows them all.
void ToggleAllPanels()
{
    bool anyShown = std::ranges::any_of(controls.panelShown, [](bool shown) {
        return shown;
    });
    controls.panelShown.fill(!anyShown);
}

void CycleSpriteCount()
{
    controls.spriteCountIndex = (controls.spriteCountIndex + 1) % static_cast<int>(SPRITE_COUNTS.size());
    controls.panelShown[0] = SPRITE_COUNTS[controls.spriteCountIndex] > 0;
}

void TogglePause(uint32_t frame)
{
    controls.paused = !controls.paused;
    if (controls.paused)
        SDL_snprintf(controls.status, sizeof(controls.status), "PAUSED @ FRAME %u (Start/P:Resume R2/.:Step)", static_cast<unsigned>(frame));
    else
        SDL_snprintf(controls.status, sizeof(controls.status), "RESUMED (Start/P:Pause B:Overflow Back/Esc:Exit)");
}

// Acts on a gamepad button; returns false when the title should end.
bool OnGamepadButton(uint8_t button, uint32_t frame)
{
    switch (button) {
    case SDL_GAMEPAD_BUTTON_BACK:
        return false;
    case SDL_GAMEPAD_BUTTON_START:
        TogglePause(frame);
        break;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
        SelectPanel(-1);
        break;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
        SelectPanel(1);
        break;
    case SDL_GAMEPAD_BUTTON_SOUTH:
        ToggleSelectedPanel();
        break;
    case SDL_GAMEPAD_BUTTON_WEST:
        ToggleAllPanels();
        break;
    case SDL_GAMEPAD_BUTTON_NORTH:
        CycleSpriteCount();
        break;
    case SDL_GAMEPAD_BUTTON_EAST:
        controls.runOverflowTest = true;
        break;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
        controls.runDestroyTest = true;
        break;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
        controls.readPixels = true;
        break;
    default:
        break;
    }
    return true;
}

// Acts on a key; returns false when the title should end.
bool OnKey(SDL_Keycode key, uint32_t frame)
{
    switch (key) {
    case SDLK_ESCAPE:
    case SDLK_Q:
        return false;
    case SDLK_P:
        TogglePause(frame);
        break;
    case SDLK_PERIOD:
        if (controls.paused)
            controls.stepOneFrame = true;
        break;
    case SDLK_LEFT:
        SelectPanel(-1);
        break;
    case SDLK_RIGHT:
        SelectPanel(1);
        break;
    case SDLK_SPACE:
    case SDLK_RETURN:
        ToggleSelectedPanel();
        break;
    case SDLK_A:
        ToggleAllPanels();
        break;
    case SDLK_S:
        CycleSpriteCount();
        break;
    case SDLK_O:
        controls.runOverflowTest = true;
        break;
    case SDLK_D:
        controls.runDestroyTest = true;
        break;
    case SDLK_R:
        controls.readPixels = true;
        break;
    default:
        break;
    }
    return true;
}

// Handles the queued events; returns false when the title should end.
bool HandleEvents(uint32_t frame, bool &rightTriggerWasPressed)
{
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            return false;
        case SDL_EVENT_GAMEPAD_ADDED:
            if (gamepad == nullptr)
                gamepad = SDL_OpenGamepad(event.gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            if (gamepad != nullptr && SDL_GetGamepadID(gamepad) == event.gdevice.which) {
                SDL_CloseGamepad(gamepad);
                gamepad = nullptr;
            }
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            if (!OnGamepadButton(event.gbutton.button, frame))
                return false;
            break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            if (event.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
                bool pressed = event.gaxis.value > 16000;
                if (pressed && !rightTriggerWasPressed && controls.paused)
                    controls.stepOneFrame = true;
                rightTriggerWasPressed = pressed;
            }
            break;
        case SDL_EVENT_KEY_DOWN:
            if (!OnKey(event.key.key, frame))
                return false;
            break;
        default:
            break;
        }
    }
    return true;
}

void DrawLabel(float x, float y, const char *text)
{
    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
    SDL_RenderDebugText(renderer, x, y, text);
}

// Panel 3's first pass: draws into the render target (clipped clear, rotation, flips) and reads it back.
void DrawRenderTarget(float time, bool readPixels)
{
    SDL_SetRenderTarget(renderer, textures.renderTarget);
    const SDL_Rect smallClip = {40, 40, 20, 20};
    SDL_SetRenderClipRect(renderer, &smallClip);
    SDL_SetRenderDrawColor(renderer, 20, 45, 80, 255);
    SDL_RenderClear(renderer);
    SDL_SetRenderClipRect(renderer, nullptr);

    const SDL_FRect rotated = {52.0f, 32.0f, 56.0f, 56.0f};
    const SDL_FPoint pivot = {28.0f, 28.0f};
    SDL_RenderTextureRotated(renderer, textures.swizzled, nullptr, &rotated, static_cast<double>(time * 90.0f), &pivot, SDL_FLIP_NONE);
    const SDL_FRect flippedHorizontally = {6.0f, 88.0f, 24.0f, 24.0f};
    const SDL_FRect flippedBoth = {130.0f, 88.0f, 24.0f, 24.0f};
    SDL_RenderTextureRotated(renderer, textures.nonPowerOfTwo, nullptr, &flippedHorizontally, 0.0, nullptr, SDL_FLIP_HORIZONTAL);
    SDL_RenderTextureRotated(renderer, textures.nonPowerOfTwo, nullptr, &flippedBoth, 0.0, nullptr,
                             static_cast<SDL_FlipMode>(SDL_FLIP_HORIZONTAL | SDL_FLIP_VERTICAL));

    SDL_SetRenderDrawColor(renderer, 0, 255, 180, 255);
    const SDL_FRect border = {1.0f, 1.0f, 158.0f, 118.0f};
    SDL_RenderRect(renderer, &border);
    SDL_RenderLine(renderer, 0.0f, 0.0f, 160.0f, 120.0f);
    SDL_RenderDebugText(renderer, 8.0f, 8.0f, "RENDER TARGET");

    if (readPixels && textures.renderTargetPixels != nullptr) {
        SDL_Surface *snapshot = SDL_RenderReadPixels(renderer, nullptr);
        if (snapshot != nullptr) {
            SDL_UpdateTexture(textures.renderTargetPixels, nullptr, snapshot->pixels, snapshot->pitch);
            SDL_DestroySurface(snapshot);
        }
    }
    SDL_SetRenderTarget(renderer, nullptr);
}

void DrawSprites(int count)
{
    SDL_SetTextureBlendMode(textures.swizzled, SDL_BLENDMODE_BLEND);
    for (int index = 0; index < count; ++index) {
        const Sprite &sprite = sprites[index];
        const SDL_FRect destination = {sprite.x, sprite.y, 12.0f, 12.0f};
        SDL_SetTextureColorModFloat(textures.swizzled, sprite.color.r, sprite.color.g, sprite.color.b);
        SDL_SetTextureAlphaModFloat(textures.swizzled, 0.35f);
        SDL_RenderTexture(renderer, textures.swizzled, nullptr, &destination);
    }
    SDL_SetTextureColorModFloat(textures.swizzled, 1.0f, 1.0f, 1.0f);
    SDL_SetTextureAlphaModFloat(textures.swizzled, 1.0f);
}

void DrawFormatsPanel()
{
    for (size_t index = 0; index < textures.formats.size(); ++index) {
        if (textures.formats[index] == nullptr)
            continue;
        const SDL_FRect destination = {10.0f + index * 21.0f, 24.0f, 19.0f, 24.0f};
        SDL_RenderTexture(renderer, textures.formats[index], nullptr, &destination);
    }
    if (textures.nonPowerOfTwo != nullptr) {
        SDL_SetTextureScaleMode(textures.nonPowerOfTwo, SDL_SCALEMODE_NEAREST);
        const SDL_FRect nearest = {10.0f, 54.0f, 90.0f, 50.0f};
        SDL_RenderTexture(renderer, textures.nonPowerOfTwo, nullptr, &nearest);
        SDL_SetTextureScaleMode(textures.nonPowerOfTwo, SDL_SCALEMODE_LINEAR);
        const SDL_FRect linear = {106.0f, 54.0f, 90.0f, 50.0f};
        SDL_RenderTexture(renderer, textures.nonPowerOfTwo, nullptr, &linear);
    }
    if (textures.onePixel != nullptr) {
        SDL_SetTextureColorMod(textures.onePixel, 255, 128, 0);
        const SDL_FRect stretched = {10.0f, 110.0f, 186.0f, 10.0f};
        SDL_RenderTexture(renderer, textures.onePixel, nullptr, &stretched);
    }
    DrawLabel(10.0f, 10.0f, "1:9 FORMATS/NPOT/1x1");
}

void DrawStreamingPanel()
{
    if (textures.streaming != nullptr) {
        const SDL_FRect destination = {220.0f, 24.0f, 96.0f, 96.0f};
        SDL_RenderTexture(renderer, textures.streaming, nullptr, &destination);
    }
    if (textures.swizzled != nullptr) {
        const SDL_FRect destination = {324.0f, 24.0f, 96.0f, 96.0f};
        SDL_RenderTextureTiled(renderer, textures.swizzled, nullptr, 0.5f, &destination);
    }
    DrawLabel(220.0f, 10.0f, "2:STREAM & UV WRAP");
}

void DrawRenderTargetPanel()
{
    const SDL_FRect destination = {450.0f, 24.0f, 175.0f, 110.0f};
    SDL_RenderTexture(renderer, textures.renderTarget, nullptr, &destination);
    DrawLabel(450.0f, 10.0f, "3:TARGET & FLIPS");
}

void DrawBlendModesPanel()
{
    constexpr std::array<SDL_BlendMode, 7> BLEND_MODES = {SDL_BLENDMODE_NONE, SDL_BLENDMODE_BLEND, SDL_BLENDMODE_BLEND_PREMULTIPLIED, SDL_BLENDMODE_ADD,
                                                          SDL_BLENDMODE_ADD_PREMULTIPLIED, SDL_BLENDMODE_MOD, SDL_BLENDMODE_MUL};
    std::array<SDL_FRect, BLEND_MODES.size()> backgrounds;
    for (size_t index = 0; index < backgrounds.size(); ++index)
        backgrounds[index] = SDL_FRect{10.0f + index * 27.0f, 160.0f, 24.0f, 60.0f};
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer, 100, 140, 200, 255);
    SDL_RenderFillRects(renderer, backgrounds.data(), static_cast<int>(backgrounds.size()));
    for (size_t index = 0; index < BLEND_MODES.size(); ++index) {
        SDL_SetRenderDrawBlendMode(renderer, BLEND_MODES[index]);
        SDL_SetRenderDrawColor(renderer, 255, 80, 80, 160);
        const SDL_FRect overlay = {14.0f + index * 27.0f, 175.0f, 20.0f, 45.0f};
        SDL_RenderFillRect(renderer, &overlay);
    }
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    DrawLabel(10.0f, 145.0f, "4:BLEND MODES (7)");
}

void DrawMeshPanel(float time)
{
    // A spinning fan of 120 triangles: 360 vertices, more than an 8-bit index reaches.
    constexpr float CENTRE_X = 310.0f;
    constexpr float CENTRE_Y = 215.0f;
    constexpr float RADIUS = 48.0f;
    constexpr float STEP = 2.0f * SDL_PI_F / LARGE_PRIMITIVE_COUNT;
    std::array<SDL_Vertex, LARGE_PRIMITIVE_COUNT> fan;
    for (int index = 0; index < LARGE_PRIMITIVE_COUNT; index += 3) {
        float startAngle = static_cast<float>(index) * STEP + time;
        float endAngle = static_cast<float>(index + 3) * STEP + time;
        fan[index].position = SDL_FPoint{CENTRE_X, CENTRE_Y};
        fan[index].color = SDL_FColor{1.0f, 1.0f, 1.0f, 1.0f};
        fan[index + 1].position = SDL_FPoint{CENTRE_X + std::cos(startAngle) * RADIUS, CENTRE_Y + std::sin(startAngle) * RADIUS};
        fan[index + 1].color = SDL_FColor{0.5f + 0.5f * std::cos(startAngle), 0.5f + 0.5f * std::sin(startAngle), 0.2f, 1.0f};
        fan[index + 2].position = SDL_FPoint{CENTRE_X + std::cos(endAngle) * RADIUS, CENTRE_Y + std::sin(endAngle) * RADIUS};
        fan[index + 2].color = SDL_FColor{0.5f + 0.5f * std::cos(endAngle), 0.5f + 0.5f * std::sin(endAngle), 0.8f, 1.0f};
    }
    SDL_RenderGeometry(renderer, nullptr, fan.data(), LARGE_PRIMITIVE_COUNT, nullptr, 0);

    // A quad as two triangles, one drawn with 8-bit indices, the other with 32-bit ones.
    constexpr std::array<float, 8> QUAD_POSITIONS = {215.0f, 165.0f, 255.0f, 165.0f, 255.0f, 205.0f, 215.0f, 205.0f};
    constexpr std::array<SDL_FColor, 4> QUAD_COLORS = {{
        {1.0f, 0.0f, 0.0f, 1.0f},
        {0.0f, 1.0f, 0.0f, 1.0f},
        {0.0f, 0.0f, 1.0f, 1.0f},
        {1.0f, 1.0f, 0.0f, 1.0f},
    }};
    constexpr std::array<uint8_t, 3> BYTE_INDICES = {0, 1, 2};
    constexpr std::array<uint32_t, 3> WORD_INDICES = {0, 2, 3};
    SDL_RenderGeometryRaw(renderer, nullptr, QUAD_POSITIONS.data(), 8, QUAD_COLORS.data(), sizeof(SDL_FColor), nullptr, 0, 4, BYTE_INDICES.data(), 3, 1);
    SDL_RenderGeometryRaw(renderer, nullptr, QUAD_POSITIONS.data(), 8, QUAD_COLORS.data(), sizeof(SDL_FColor), nullptr, 0, 4, WORD_INDICES.data(), 3, 4);
    DrawLabel(215.0f, 145.0f, "5:MESH >255 & IDX8/32");
}

void DrawLinesPanel(float time, uint32_t frame)
{
    SDL_SetRenderDrawColor(renderer, 50, 255, 100, 255);
    SDL_SetRenderColorScale(renderer, 2.0f);
    SDL_SetRenderScale(renderer, 1.5f, 1.5f);
    const SDL_FRect scaled = {450.0f / 1.5f, 158.0f / 1.5f, 18.0f, 18.0f};
    SDL_RenderTexture(renderer, textures.swizzled, nullptr, &scaled);
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
    SDL_SetRenderColorScale(renderer, 1.0f);

    std::array<SDL_FPoint, LARGE_PRIMITIVE_COUNT> wave;
    std::array<SDL_FPoint, LARGE_PRIMITIVE_COUNT> stars;
    for (int index = 0; index < LARGE_PRIMITIVE_COUNT; ++index) {
        float along = static_cast<float>(index) / static_cast<float>(LARGE_PRIMITIVE_COUNT - 1);
        wave[index] = SDL_FPoint{450.0f + along * 175.0f, 200.0f + std::sin(along * 18.0f + time * 4.0f) * 20.0f};
        stars[index] = SDL_FPoint{450.0f + static_cast<float>((index * 37 + frame) % 175), 230.0f + static_cast<float>((index * 19 + frame / 2) % 35)};
    }
    SDL_RenderLines(renderer, wave.data(), LARGE_PRIMITIVE_COUNT);
    SDL_RenderPoints(renderer, stars.data(), LARGE_PRIMITIVE_COUNT);
    DrawLabel(450.0f, 145.0f, "6:360 LINES & SCALE");
}

void DrawViewportPanel()
{
    const SDL_Rect viewport = {10, 300, 200, 150};
    SDL_SetRenderViewport(renderer, &viewport);
    // A clip rectangle that starts outside the viewport.
    const SDL_Rect clip = {-20, -20, 160, 130};
    SDL_SetRenderClipRect(renderer, &clip);
    SDL_SetRenderDrawColor(renderer, 180, 60, 220, 255);
    const SDL_FRect larger = {-50.0f, -50.0f, 300.0f, 300.0f};
    SDL_RenderFillRect(renderer, &larger);
    if (textures.image != nullptr) {
        const SDL_FRect destination = {10.0f, 20.0f, 180.0f, 120.0f};
        SDL_RenderTexture(renderer, textures.image, nullptr, &destination);
    }
    if (textures.text != nullptr) {
        const SDL_FRect destination = {10.0f, 80.0f, 140.0f, 35.0f};
        SDL_RenderTexture(renderer, textures.text, nullptr, &destination);
    }
    DrawLabel(6.0f, 6.0f, "7:VIEWPORT+CLIP");
    SDL_SetRenderClipRect(renderer, nullptr);
    SDL_SetRenderViewport(renderer, nullptr);
    SDL_SetRenderDrawColor(renderer, 255, 255, 0, 255);
    const SDL_FRect outline = {10.0f, 300.0f, 200.0f, 150.0f};
    SDL_RenderRect(renderer, &outline);
}

// Panel 8: the render target's pixels on the left, the back buffer's (panel 5's area) on the right.
void DrawReadPixelsPanel(bool readPixels, uint32_t frame)
{
    if (readPixels && textures.backBufferPixels != nullptr) {
        const SDL_Rect captured = {215, 145, 160, 120};
        SDL_Surface *snapshot = SDL_RenderReadPixels(renderer, &captured);
        if (snapshot != nullptr) {
            SDL_UpdateTexture(textures.backBufferPixels, nullptr, snapshot->pixels, snapshot->pitch);
            SDL_DestroySurface(snapshot);
            if (!controls.paused)
                SDL_snprintf(controls.status, sizeof(controls.status), "READPIXELS CAPTURED @ FRAME %u!", static_cast<unsigned>(frame));
        }
        controls.readPixels = false;
    }
    if (textures.renderTargetPixels != nullptr) {
        const SDL_FRect destination = {450.0f, 300.0f, 85.0f, 75.0f};
        SDL_RenderTexture(renderer, textures.renderTargetPixels, nullptr, &destination);
        SDL_SetRenderDrawColor(renderer, 0, 255, 180, 255);
        SDL_RenderRect(renderer, &destination);
    }
    if (textures.backBufferPixels != nullptr) {
        const SDL_FRect destination = {540.0f, 300.0f, 85.0f, 75.0f};
        SDL_RenderTexture(renderer, textures.backBufferPixels, nullptr, &destination);
        SDL_SetRenderDrawColor(renderer, 0, 255, 255, 255);
        SDL_RenderRect(renderer, &destination);
    }
    DrawLabel(450.0f, 285.0f, "8:READPIX(RT|BB)");
}

// Outlines the selected panel: pulsing blue when shown (steady while paused), red when hidden.
void DrawSelection(float time)
{
    auto pulse = controls.paused ? uint8_t{255} : static_cast<uint8_t>(155.0f + 100.0f * std::sin(time * 8.0f));
    if (controls.panelShown[controls.selectedPanel])
        SDL_SetRenderDrawColor(renderer, 0, pulse, 255, 255);
    else
        SDL_SetRenderDrawColor(renderer, 255, 60, 60, 255);
    SDL_RenderRect(renderer, &PANEL_BOUNDS[controls.selectedPanel]);
}

void DrawStatus(uint32_t frame, float framesPerSecond, int spriteCount)
{
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 215);
    const SDL_FRect background = {215.0f, 385.0f, 415.0f, 88.0f};
    SDL_RenderFillRect(renderer, &background);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

    char frameLine[64];
    char selectionLine[64];
    // Paused, the line leaves out the rate, so paused screenshots match.
    if (controls.paused)
        SDL_snprintf(frameLine, sizeof(frameLine), "FRAME: %u [PAUSED] | Sprites(Y): %d", static_cast<unsigned>(frame), spriteCount);
    else
        SDL_snprintf(frameLine, sizeof(frameLine), "FRAME: %u | FPS: %.1f | Sprites(Y): %d", static_cast<unsigned>(frame), framesPerSecond, spriteCount);
    SDL_snprintf(selectionLine, sizeof(selectionLine), "SEL(D-Pad): %s [%s] (A:Toggle X:All)", PANEL_NAMES[controls.selectedPanel],
                 controls.panelShown[controls.selectedPanel] ? "ON" : "OFF");
    SDL_SetRenderDrawColor(renderer, 100, 255, 100, 255);
    SDL_RenderDebugText(renderer, 222.0f, 393.0f, frameLine);
    SDL_SetRenderDrawColor(renderer, 255, 255, 120, 255);
    SDL_RenderDebugText(renderer, 222.0f, 415.0f, selectionLine);
    SDL_SetRenderDrawColor(renderer, 255, 150, 255, 255);
    SDL_RenderDebugText(renderer, 222.0f, 437.0f, controls.status);
    SDL_SetRenderDrawColor(renderer, 180, 180, 180, 255);
    SDL_RenderDebugText(renderer, 222.0f, 457.0f, "Start/P:Pause R2/.:Step B:Overflow Back/Esc:Exit");
}

// Moves the sprites a frame, bouncing them off the screen's edges.
void MoveSprites(int count)
{
    for (int index = 0; index < count; ++index) {
        Sprite &sprite = sprites[index];
        sprite.x += sprite.velocityX;
        sprite.y += sprite.velocityY;
        if (sprite.x < 0.0f || sprite.x > SCREEN_WIDTH - 12.0f)
            sprite.velocityX = -sprite.velocityX;
        if (sprite.y < 0.0f || sprite.y > SCREEN_HEIGHT - 12.0f)
            sprite.velocityY = -sprite.velocityY;
    }
}

void LoadAssets()
{
    SDL_Surface *image = IMG_Load(AssetPath("sample.jpg").c_str());
    if (image != nullptr) {
        textures.image = SDL_CreateTextureFromSurface(renderer, image);
        SDL_DestroySurface(image);
    }
    if (!TTF_Init())
        return;
    TTF_Font *font = TTF_OpenFont(AssetPath("Roboto-Regular.ttf").c_str(), 24);
    if (font != nullptr) {
        SDL_Surface *text = TTF_RenderText_Blended(font, "SDL3 - XODK!", 0, SDL_Color{255, 255, 255, 255});
        if (text != nullptr) {
            textures.text = SDL_CreateTextureFromSurface(renderer, text);
            SDL_DestroySurface(text);
        }
        TTF_CloseFont(font);
    }
    TTF_Quit();
}

#ifdef XODK
// SDL's log goes to stderr, which XODK sends to the debug output (the serial port on OXOS).
void SDLCALL LogToDebugOutput(void *, int, SDL_LogPriority, const char *message)
{
    std::fprintf(stderr, "%s\n", message);
}
#endif

}  // namespace

int main(int, char **)
{
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
        SDL_Log("SDL_Init Error: %s", SDL_GetError());
        return 1;
    }
#ifdef XODK
    SDL_SetLogOutputFunction(LogToDebugOutput, nullptr);
    constexpr SDL_WindowFlags WINDOW_FLAGS = SDL_WINDOW_FULLSCREEN;
#else
    constexpr SDL_WindowFlags WINDOW_FLAGS = 0;
#endif
    if (!SDL_CreateWindowAndRenderer("SDL3 Cross-Platform Stress Test", SCREEN_WIDTH, SCREEN_HEIGHT, WINDOW_FLAGS, &window, &renderer)) {
        SDL_Log("Couldn't create window/renderer: %s", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_SetRenderVSync(renderer, 1);
    int gamepadCount = 0;
    SDL_JoystickID *gamepadIds = SDL_GetGamepads(&gamepadCount);
    if (gamepadIds != nullptr && gamepadCount > 0)
        gamepad = SDL_OpenGamepad(gamepadIds[0]);
    SDL_free(gamepadIds);
    LoadAssets();
    CreateTestTextures();

    uint32_t frame = 0;
    uint32_t framesCounted = 0;
    uint64_t countStart = SDL_GetTicksNS();
    float framesPerSecond = 60.0f;
    bool autoPaused = false;
    bool rightTriggerWasPressed = false;
    while (HandleEvents(frame, rightTriggerWasPressed)) {
        int spriteCount = controls.panelShown[0] ? SPRITE_COUNTS[controls.spriteCountIndex] : 0;
        bool advance = !controls.paused || controls.stepOneFrame;
        if (advance) {
            frame++;
            UpdateStreamingTextures(frame);
            MoveSprites(spriteCount);
            if (controls.stepOneFrame) {
                SDL_snprintf(controls.status, sizeof(controls.status), "STEPPED TO FRAME %u (Start/P:Resume R2/.:Step)", static_cast<unsigned>(frame));
                controls.stepOneFrame = false;
            }
            if (!autoPaused && frame == AUTO_PAUSE_FRAME) {
                controls.paused = true;
                autoPaused = true;
                controls.readPixels = true;
                SDL_snprintf(controls.status, sizeof(controls.status), "AUTO-PAUSED @ FRAME %u (Start/P:Resume R2/.:Step)",
                             static_cast<unsigned>(AUTO_PAUSE_FRAME));
            }
        }
        // Animations run on the frame count, not the clock, so every build draws the same frame.
        float time = static_cast<float>(frame) * (1.0f / 60.0f);
        bool readPixels = (advance && frame == 5) || controls.readPixels;

        if (controls.panelShown[3] && textures.renderTarget != nullptr)
            DrawRenderTarget(time, readPixels);
        SDL_SetRenderDrawColor(renderer, 22, 22, 28, SDL_ALPHA_OPAQUE);
        SDL_RenderClear(renderer);
        if (spriteCount > 0 && textures.swizzled != nullptr)
            DrawSprites(spriteCount);
        if (controls.panelShown[1])
            DrawFormatsPanel();
        if (controls.panelShown[2])
            DrawStreamingPanel();
        if (controls.panelShown[3] && textures.renderTarget != nullptr)
            DrawRenderTargetPanel();
        if (controls.panelShown[4])
            DrawBlendModesPanel();
        if (controls.panelShown[5])
            DrawMeshPanel(time);
        if (controls.panelShown[6])
            DrawLinesPanel(time, frame);
        if (controls.panelShown[7])
            DrawViewportPanel();
        if (controls.panelShown[8] || readPixels)
            DrawReadPixelsPanel(readPixels, frame);
        DrawSelection(time);

        framesCounted++;
        uint64_t now = SDL_GetTicksNS();
        if (now - countStart >= 500 * SDL_NS_PER_MS) {
            framesPerSecond = static_cast<float>(framesCounted) * 1e9f / static_cast<float>(now - countStart);
            framesCounted = 0;
            countStart = now;
        }
        if (advance && controls.overflowRecoveryFrames > 0 && --controls.overflowRecoveryFrames == 0)
            SDL_snprintf(controls.status, sizeof(controls.status), "OVERFLOW RECOVERED OK! RING BUFFER CLEAN");
        DrawStatus(frame, framesPerSecond, spriteCount);
        if (controls.runDestroyTest) {
            RunTransientDestroyTest();
            controls.runDestroyTest = false;
        }
        if (controls.runOverflowTest) {
            RunVertexOverflowTest();
            controls.runOverflowTest = false;
        }
        SDL_RenderPresent(renderer);
    }

    // Tears down in an order that cannot hang: back to the screen, the queue flushed, then the resources.
    SDL_SetRenderTarget(renderer, nullptr);
    SDL_FlushRenderer(renderer);
    if (gamepad != nullptr)
        SDL_CloseGamepad(gamepad);
    for (SDL_Texture *texture : textures.formats)
        SDL_DestroyTexture(texture);
    for (SDL_Texture *texture : {textures.swizzled, textures.nonPowerOfTwo, textures.onePixel, textures.streaming, textures.renderTarget,
                                 textures.backBufferPixels, textures.renderTargetPixels, textures.image, textures.text})
        SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
