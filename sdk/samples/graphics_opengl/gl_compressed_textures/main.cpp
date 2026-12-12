// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// GL Compressed Textures: textures kept as DXT (S3TC) blocks, which the GPU decodes as it samples them, so each takes a
// quarter or an eighth of the memory and bandwidth of A8R8G8B8.
//
// - Made at build time: the pictures in textures/ are listed in the Makefile's XODK_TEXTURES, so the build compresses
//   each into a DDS file with every mipmap level (bin/texture_compressor, in its best mode): the stone floor is opaque
//   (DXT1), the leaves are cut out (DXT1 with one-bit alpha), the stained glass has smooth alpha (DXT5). The title reads
//   them with image::LoadDDS and hands the blocks to OpenGL with gl::UploadCompressedImage: nothing is decoded or
//   compressed on the console.
// - Made at run time: the sky's six cube map faces are drawn into image::Images at start-up and compressed on the
//   console with image::CompressCubeMap in its fast mode, then uploaded the same way.
//
// The floor stretches far away, where only mipmaps keep its stones from shimmering: A switches them off and on (GL_LINEAR
// against GL_LINEAR_MIPMAP_LINEAR). A panel lists each texture's memory against A8R8G8B8 with its mipmaps, and the time
// the loads and the compression took; it and the buttons are XODK UI's widgets drawn over the OpenGL frame
// (ui::OpenOverlay). BACK (or Escape) ends the title.

#include <GL/gl.h>
#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <numbers>
#include <string>
#include <vector>
#include <xodk.hpp>

namespace {

namespace image = xodk::graphics::image;
namespace math = xodk::math;
namespace ui = xodk::ui;
using xodk::input::gamepad::Button;
using math::Matrix4;
using math::Vector3;

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;
// The frustum's half height at distance 1, and the far plane (the floor reaches out to it).
constexpr float FRUSTUM_HALF_HEIGHT = 0.45f;
constexpr float FAR_DISTANCE = 400.0f;
// The floor: a grid of cells, each with the stone texture repeated a whole number of times from 0, so the texture
// coordinates stay small and each triangle is small (one huge quad with coordinates in the hundreds wobbles on the
// NV2A as the near plane clips it).
constexpr int FLOOR_CELLS = 40;
constexpr float FLOOR_CELL_SIZE = 16.0f;
constexpr float FLOOR_CELL_REPEATS = 4.0f;
constexpr int SKY_SIZE = 128;

using Clock = std::chrono::steady_clock;

double MillisecondsSince(Clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

// --- Textures

// A texture made from a compressed image, with what the panel says about it.
struct CompressedTexture {
    GLuint name = 0;
    std::string label;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t faceCount = 1;
    uint32_t levelCount = 0;
    image::CompressedFormat format = image::CompressedFormat::DXT1;
    size_t compressedBytes = 0;
    size_t uncompressedBytes = 0;  // the same texture as A8R8G8B8, every level
};


// The compressed image as a new texture of target (GL_TEXTURE_2D or GL_TEXTURE_CUBE_MAP), filtered trilinearly.
CompressedTexture MakeTexture(const image::CompressedImage &compressed, GLenum target, GLenum wrap, std::string label)
{
    CompressedTexture texture{0, std::move(label), compressed.width, compressed.height, compressed.faceCount, compressed.levelCount, compressed.format,
                              compressed.blocks.size(), 0};
    for (uint32_t level = 0; level < compressed.levelCount; level++) {
        image::CompressedLevel found = image::FindLevel(compressed, 0, level);
        texture.uncompressedBytes += static_cast<size_t>(found.width) * found.height * 4 * compressed.faceCount;
    }
    glGenTextures(1, &texture.name);
    glBindTexture(target, texture.name);
    glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(target, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(target, GL_TEXTURE_WRAP_T, wrap);
    if (!xodk::graphics::gl::UploadCompressedImage(compressed))
        std::printf("gl_compressed_textures: %s was not uploaded: GL error 0x%04X\n", texture.label.c_str(), glGetError());
    return texture;
}

// A DDS file the build made, as a 2D texture; an empty texture (and the reason on the debug output) when it cannot be read.
CompressedTexture LoadTexture(const char *path, const char *label, GLenum wrap)
{
    image::CompressedImage compressed;
    image::LoadResult result = image::LoadDDS(path, &compressed);
    if (result != image::LoadResult::SUCCESS) {
        std::printf("gl_compressed_textures: %s: %s\n", path, image::DescribeLoadResult(result));
        return CompressedTexture{0, label};
    }
    return MakeTexture(compressed, GL_TEXTURE_2D, wrap, label);
}

// --- The sky

const Vector3 SUN_DIRECTION = math::Normalize(Vector3{-0.5f, 0.35f, -0.8f});

// The sky's colour along direction, as A8R8G8B8: a deep blue zenith, a pale horizon, a sun with its glow, a dark
// ground below.
uint32_t SkyColor(Vector3 direction)
{
    Vector3 view = math::Normalize(direction);
    Vector3 color;
    if (view.y < 0.0f) {
        color = Vector3{0.30f, 0.33f, 0.36f} * (1.0f + view.y * 0.6f);
    } else {
        const Vector3 horizon{0.85f, 0.88f, 0.92f};
        const Vector3 zenith{0.18f, 0.36f, 0.72f};
        color = horizon + std::pow(view.y, 0.5f) * (zenith - horizon);
    }
    float sun = std::max(math::Dot(view, SUN_DIRECTION), 0.0f);
    float glow = sun > 0.998f ? 1.0f : std::pow(sun, 200.0f) * 0.8f + std::pow(sun, 8.0f) * 0.25f;
    color = color + glow * (Vector3{1.0f, 0.95f, 0.8f} - color);
    auto channel = [](float value) {
        return static_cast<uint32_t>(std::lround(255.0f * std::clamp(value, 0.0f, 1.0f)));
    };
    return 0xFF000000u | channel(color.x) << 16 | channel(color.y) << 8 | channel(color.z);
}

// The direction through texel (s, t) (from -1 to 1) of a cube map face, in OpenGL's face order and orientation
// (ARB_texture_cube_map).
Vector3 FaceDirection(int face, float s, float t)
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

// The six faces drawn and compressed on the console; *milliseconds is how long the compression took.
CompressedTexture MakeSky(double *milliseconds)
{
    std::array<image::Image, 6> faces;
    for (int face = 0; face < 6; face++) {
        image::Image &picture = faces[static_cast<size_t>(face)];
        picture.width = SKY_SIZE;
        picture.height = SKY_SIZE;
        picture.pixels.reserve(static_cast<size_t>(SKY_SIZE) * SKY_SIZE);
        for (int y = 0; y < SKY_SIZE; y++) {
            for (int x = 0; x < SKY_SIZE; x++) {
                float s = (static_cast<float>(x) + 0.5f) / SKY_SIZE * 2.0f - 1.0f;
                float t = (static_cast<float>(y) + 0.5f) / SKY_SIZE * 2.0f - 1.0f;
                picture.pixels.push_back(SkyColor(FaceDirection(face, s, t)));
            }
        }
    }
    image::CompressedImage compressed;
    Clock::time_point start = Clock::now();
    bool done = image::CompressCubeMap(faces, image::CompressedFormat::DXT1, image::Mipmaps::ALL, image::CompressionQuality::FAST, &compressed);
    *milliseconds = MillisecondsSince(start);
    if (!done)
        std::printf("gl_compressed_textures: the sky did not compress\n");
    return MakeTexture(compressed, GL_TEXTURE_CUBE_MAP, GL_CLAMP_TO_EDGE, "sky (compressed here)");
}

// A cube around the eye, its texture coordinates the directions from the eye, drawn behind everything.
void DrawSky(const CompressedTexture &sky)
{
    static constexpr float CORNERS[6][4][3] = {
        {{1, -1, -1}, {1, -1, 1}, {1, 1, 1}, {1, 1, -1}},     {{-1, -1, 1}, {-1, -1, -1}, {-1, 1, -1}, {-1, 1, 1}},
        {{-1, 1, -1}, {1, 1, -1}, {1, 1, 1}, {-1, 1, 1}},     {{-1, -1, 1}, {1, -1, 1}, {1, -1, -1}, {-1, -1, -1}},
        {{-1, -1, 1}, {-1, 1, 1}, {1, 1, 1}, {1, -1, 1}},     {{1, -1, -1}, {1, 1, -1}, {-1, 1, -1}, {-1, -1, -1}},
    };
    glDepthMask(GL_FALSE);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_TEXTURE_CUBE_MAP);
    glBindTexture(GL_TEXTURE_CUBE_MAP, sky.name);
    glBegin(GL_QUADS);
    for (const auto &face : CORNERS) {
        for (const auto &corner : face) {
            glTexCoord3fv(corner);
            glVertex3f(corner[0] * 10.0f, corner[1] * 10.0f, corner[2] * 10.0f);
        }
    }
    glEnd();
    glDisable(GL_TEXTURE_CUBE_MAP);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
}

// --- The scene

// A textured quad from its four corners, the texture repeated repeats times across it.
void DrawQuad(const std::array<Vector3, 4> &corners, float repeats)
{
    const float coordinates[4][2] = {{0.0f, repeats}, {repeats, repeats}, {repeats, 0.0f}, {0.0f, 0.0f}};
    glBegin(GL_QUADS);
    for (int corner = 0; corner < 4; corner++) {
        glTexCoord2fv(coordinates[corner]);
        glVertex3f(corners[corner].x, corners[corner].y, corners[corner].z);
    }
    glEnd();
}

// The floor's grid of cells, compiled once into a display list.
GLuint MakeFloor()
{
    GLuint list = glGenLists(1);
    glNewList(list, GL_COMPILE);
    constexpr float HALF_SIZE = FLOOR_CELLS * FLOOR_CELL_SIZE / 2.0f;
    for (int row = 0; row < FLOOR_CELLS; row++) {
        for (int column = 0; column < FLOOR_CELLS; column++) {
            float left = static_cast<float>(column) * FLOOR_CELL_SIZE - HALF_SIZE;
            float far = static_cast<float>(row) * FLOOR_CELL_SIZE - HALF_SIZE;
            DrawQuad({Vector3{left, 0.0f, far + FLOOR_CELL_SIZE}, Vector3{left + FLOOR_CELL_SIZE, 0.0f, far + FLOOR_CELL_SIZE},
                      Vector3{left + FLOOR_CELL_SIZE, 0.0f, far}, Vector3{left, 0.0f, far}},
                     FLOOR_CELL_REPEATS);
        }
    }
    glEndList();
    return list;
}

void DrawFloor(const CompressedTexture &stone, GLuint floorList)
{
    glBindTexture(GL_TEXTURE_2D, stone.name);
    glCallList(floorList);
}

// A stone block turning on the spot, its sides in the floor's texture.
void DrawBlock(const CompressedTexture &stone, float time)
{
    glPushMatrix();
    glTranslatef(0.0f, 1.0f, 0.0f);
    glRotatef(time * 20.0f, 0.0f, 1.0f, 0.0f);
    glBindTexture(GL_TEXTURE_2D, stone.name);
    for (int side = 0; side < 4; side++) {
        glPushMatrix();
        glRotatef(static_cast<float>(side) * 90.0f, 0.0f, 1.0f, 0.0f);
        DrawQuad({Vector3{-1.0f, -1.0f, 1.0f}, Vector3{1.0f, -1.0f, 1.0f}, Vector3{1.0f, 1.0f, 1.0f}, Vector3{-1.0f, 1.0f, 1.0f}}, 1.0f);
        glPopMatrix();
    }
    DrawQuad({Vector3{-1.0f, 1.0f, 1.0f}, Vector3{1.0f, 1.0f, 1.0f}, Vector3{1.0f, 1.0f, -1.0f}, Vector3{-1.0f, 1.0f, -1.0f}}, 1.0f);
    glPopMatrix();
}

// Sprigs of leaves around the block, each two crossed quads: the alpha test keeps the opaque texels and drops the
// transparent ones, so they need no sorting.
void DrawLeaves(const CompressedTexture &leaves)
{
    constexpr int SPRIG_COUNT = 10;
    glBindTexture(GL_TEXTURE_2D, leaves.name);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.5f);
    glDisable(GL_CULL_FACE);
    for (int sprig = 0; sprig < SPRIG_COUNT; sprig++) {
        float angle = static_cast<float>(sprig) / SPRIG_COUNT * 2.0f * std::numbers::pi_v<float>;
        float distance = 3.2f + static_cast<float>(sprig % 3) * 0.6f;
        glPushMatrix();
        glTranslatef(std::cos(angle) * distance, 0.0f, std::sin(angle) * distance);
        glRotatef(static_cast<float>(sprig) * 37.0f, 0.0f, 1.0f, 0.0f);
        for (int half = 0; half < 2; half++) {
            glRotatef(90.0f, 0.0f, 1.0f, 0.0f);
            DrawQuad({Vector3{-0.8f, 0.0f, 0.0f}, Vector3{0.8f, 0.0f, 0.0f}, Vector3{0.8f, 1.8f, 0.0f}, Vector3{-0.8f, 1.8f, 0.0f}}, 1.0f);
        }
        glPopMatrix();
    }
    glDisable(GL_ALPHA_TEST);
}

// The stained-glass pane, blended over what is behind it; drawn last, without writing depth.
void DrawGlass(const CompressedTexture &glass)
{
    glBindTexture(GL_TEXTURE_2D, glass.name);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    DrawQuad({Vector3{-2.0f, 0.0f, 2.5f}, Vector3{0.5f, 0.0f, 3.2f}, Vector3{0.5f, 2.6f, 3.2f}, Vector3{-2.0f, 2.6f, 2.5f}}, 1.0f);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

// The camera circling the block slowly, low over the floor so it recedes to the horizon; with skyOnly the same turn
// without the move, for the sky drawn around the eye.
void SetUpCamera(float time, bool skyOnly)
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    constexpr double ASPECT = static_cast<double>(WIDTH) / HEIGHT;
    glFrustum(-FRUSTUM_HALF_HEIGHT * ASPECT, FRUSTUM_HALF_HEIGHT * ASPECT, -FRUSTUM_HALF_HEIGHT, FRUSTUM_HALF_HEIGHT, 0.5, FAR_DISTANCE);
    float angle = time * 0.15f + 1.2f;
    Vector3 eye{std::cos(angle) * 8.5f, 2.0f, std::sin(angle) * 8.5f};
    Vector3 target{0.0f, 1.3f, 0.0f};
    Vector3 up{0.0f, 1.0f, 0.0f};
    Matrix4 view = skyOnly ? math::MakeLookAt(Vector3{0.0f, 0.0f, 0.0f}, target - eye, up) : math::MakeLookAt(eye, target, up);
    glMatrixMode(GL_MODELVIEW);
    glLoadMatrixf(view.Data());
}

// --- The panel

// The panel across the window's top and the buttons along the bottom, in logical units (ui::GetScreenArea).
constexpr float PANEL_MARGIN = 16;
constexpr float TEXTURE_ROW_HEIGHT = 22;
constexpr float LINE_HEIGHT = 12;
constexpr float HINTS_FROM_BOTTOM = 32;

std::string TextureLine(const CompressedTexture &texture)
{
    char line[160];
    std::snprintf(line, sizeof(line), "%s: %s%u x %u %s, %u levels: %zu KB (32-bit: %zu KB)", texture.label.c_str(), texture.faceCount == 6 ? "6 x " : "",
                  texture.width, texture.height, image::DescribeCompressedFormat(texture.format), texture.levelCount, (texture.compressedBytes + 1023) / 1024,
                  (texture.uncompressedBytes + 1023) / 1024);
    return line;
}

// What the panel shows: the times the loads took, and the frame time averaged over half a second.
struct Timings {
    double loadMilliseconds = 0.0;
    double skyMilliseconds = 0.0;
    double frameMilliseconds = 0.0;
};

// One texture in two lines: its name and its memory against A8R8G8B8 at the right, its size, format and levels under them.
void DrawTextureRow(const ui::Panel &panel, float y, const CompressedTexture &texture)
{
    const ui::Theme &theme = ui::GetTheme();
    char text[96];
    std::snprintf(text, sizeof(text), "%zu KB (32-bit: %zu KB)", (texture.compressedBytes + 1023) / 1024, (texture.uncompressedBytes + 1023) / 1024);
    ui::DrawText(panel.x, y, texture.label, theme.text);
    ui::DrawText(panel.x + panel.width - ui::MeasureText(text), y, text, theme.accentLight);
    std::snprintf(text, sizeof(text), "%s%u x %u %s, %u levels", texture.faceCount == 6 ? "6 x " : "", texture.width, texture.height,
                  image::DescribeCompressedFormat(texture.format), texture.levelCount);
    ui::DrawText(panel.x, y + 10, text, theme.dimText);
}

// The textures, the load and compression times, the mipmaps' switch and the frame time in a panel, drawn over the
// frame with XODK UI, and the buttons along the bottom.
void DrawPanel(const std::array<const CompressedTexture *, 4> &textures, const Timings &timings, bool mipmaps)
{
    const ui::Theme &theme = ui::GetTheme();
    ui::Rect screen = ui::GetScreenArea();
    float height = 4 * TEXTURE_ROW_HEIGHT + 3 * LINE_HEIGHT + 30;
    ui::Panel panel = ui::DrawPanel(ui::Rect{PANEL_MARGIN, PANEL_MARGIN, screen.w - 2 * PANEL_MARGIN, height});
    panel.y += 6;
    for (const CompressedTexture *texture : textures) {
        DrawTextureRow(panel, panel.y, *texture);
        panel.y += TEXTURE_ROW_HEIGHT;
    }
    ui::DrawPanelDivider(panel);
    char line[96];
    std::snprintf(line, sizeof(line), "3 DDS files read and uploaded in %.1f ms;", timings.loadMilliseconds);
    ui::DrawText(panel.x, panel.y, line, theme.text);
    panel.y += LINE_HEIGHT;
    std::snprintf(line, sizeof(line), "the sky compressed here in %.1f ms", timings.skyMilliseconds);
    ui::DrawText(panel.x, panel.y, line, theme.text);
    panel.y += LINE_HEIGHT + 4;
    ui::DrawText(panel.x, panel.y + 2, "mipmaps", theme.text);
    float x = panel.x + ui::MeasureText("mipmaps") + 10;
    x += ui::DrawSwitch(x, panel.y, mipmaps) + 10;
    ui::DrawText(x, panel.y + 2, mipmaps ? "on (trilinear)" : "off (GL_LINEAR: watch the floor shimmer)", theme.dimText);
    std::snprintf(line, sizeof(line), "frame %.1f ms", timings.frameMilliseconds);
    ui::DrawText(panel.x + panel.width - ui::MeasureText(line), panel.y + 2, line, theme.accentLight);
    ui::DrawHints(PANEL_MARGIN, screen.h - HINTS_FROM_BOTTOM, {{ui::GamepadGlyph(Button::A), "MIPMAPS"}, {ui::GamepadGlyph(Button::BACK), "END"}});
}

// Each texture's minification filter: trilinear with mipmaps, GL_LINEAR on the largest level without.
void SetMipmaps(const std::array<const CompressedTexture *, 4> &textures, bool mipmaps)
{
    for (const CompressedTexture *texture : textures) {
        GLenum target = texture->faceCount == 6 ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
        glBindTexture(target, texture->name);
        glTexParameteri(target, GL_TEXTURE_MIN_FILTER, mipmaps ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    }
}

bool IsQuit(const SDL_Event &event)
{
    if (event.type == SDL_EVENT_QUIT)
        return true;
    if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_BACK)
        return true;
    return event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE;
}

}  // namespace

int main()
{
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        std::printf("gl_compressed_textures: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window *window = SDL_CreateWindow("GL Compressed Textures", WIDTH, HEIGHT, SDL_WINDOW_OPENGL);
    SDL_GLContext context = window != nullptr ? SDL_GL_CreateContext(window) : nullptr;
    if (context == nullptr) {
        std::printf("gl_compressed_textures: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetSwapInterval(1);

    Clock::time_point loadStart = Clock::now();
    CompressedTexture stone = LoadTexture("D:\\textures\\stone_floor.dds", "stone_floor.dds", GL_REPEAT);
    CompressedTexture leaves = LoadTexture("D:\\textures\\leaves.dds", "leaves.dds", GL_CLAMP_TO_EDGE);
    CompressedTexture glass = LoadTexture("D:\\textures\\stained_glass.dds", "stained_glass.dds", GL_CLAMP_TO_EDGE);
    Timings timings;
    timings.loadMilliseconds = MillisecondsSince(loadStart);
    CompressedTexture sky = MakeSky(&timings.skyMilliseconds);
    std::array<const CompressedTexture *, 4> textures = {&stone, &leaves, &glass, &sky};
    for (const CompressedTexture *texture : textures)
        std::printf("gl_compressed_textures: %s\n", TextureLine(*texture).c_str());
    std::printf("gl_compressed_textures: DDS files %.1f ms, sky compression %.1f ms\n", timings.loadMilliseconds, timings.skyMilliseconds);

    // The panel and the buttons are XODK UI's widgets over the OpenGL frame: the window's swap shows them.
    if (!ui::OpenOverlay())
        std::printf("gl_compressed_textures: the widgets did not open\n");
    GLuint floorList = MakeFloor();
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);

    bool mipmaps = true;
    Uint64 start = SDL_GetTicksNS();
    Uint64 lastFrame = start;
    Uint64 nextFrameTime = 0;
    double frameSum = 0.0;
    int framesSummed = 0;
    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_GAMEPAD_ADDED)
                SDL_OpenGamepad(event.gdevice.which);
            if (IsQuit(event))
                running = false;
            if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH) {
                mipmaps = !mipmaps;
                SetMipmaps(textures, mipmaps);
            }
        }
        float time = static_cast<float>(SDL_GetTicksNS() - start) / SDL_NS_PER_SECOND;
        glClear(GL_DEPTH_BUFFER_BIT);
        glDisable(GL_TEXTURE_2D);
        SetUpCamera(time, true);
        DrawSky(sky);
        glEnable(GL_TEXTURE_2D);
        SetUpCamera(time, false);
        DrawFloor(stone, floorList);
        DrawBlock(stone, time);
        DrawLeaves(leaves);
        DrawGlass(glass);
        ui::BeginFrame();
        DrawPanel(textures, timings, mipmaps);
        ui::EndFrame();
        SDL_GL_SwapWindow(window);

        Uint64 now = SDL_GetTicksNS();
        frameSum += static_cast<double>(now - lastFrame) / SDL_NS_PER_MS;
        framesSummed++;
        lastFrame = now;
        if (now >= nextFrameTime) {
            timings.frameMilliseconds = frameSum / framesSummed;
            frameSum = 0.0;
            framesSummed = 0;
            nextFrameTime = now + SDL_NS_PER_SECOND / 2;
        }
    }
    ui::Close();
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
