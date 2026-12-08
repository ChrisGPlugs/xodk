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
// against GL_LINEAR_MIPMAP_LINEAR). The HUD lists each texture's memory against A8R8G8B8 with its mipmaps, and the time
// the loads and the compression took. BACK (or Escape) ends the title.

#include <GL/gl.h>
#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_ttf.h>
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

// The font, built into the XBE (Roboto, OFL-1.1, THIRD_PARTY.md).
constexpr unsigned char FONT[] = {
#embed "assets/Roboto-Regular.ttf"
};

using Clock = std::chrono::steady_clock;

double MillisecondsSince(Clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

// --- Textures

// A texture made from a compressed image, with what the HUD says about it.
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

// --- HUD

constexpr int HUD_WIDTH = 1024;
constexpr int HUD_HEIGHT = 256;
constexpr float HUD_SCALE = 0.625f;  // HUD texels to window pixels

GLuint MakeHudTexture()
{
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, HUD_WIDTH, HUD_HEIGHT, 0, GL_BGRA, GL_UNSIGNED_BYTE, nullptr);
    return texture;
}

// Draws the lines into a surface with SDL_ttf, on a dark band as tall as they are, and uploads it into the HUD texture.
void UpdateHud(TTF_Font *font, GLuint hudTexture, const std::vector<std::string> &lines)
{
    SDL_Surface *hud = SDL_CreateSurface(HUD_WIDTH, HUD_HEIGHT, SDL_PIXELFORMAT_ARGB8888);
    if (hud == nullptr)
        return;
    SDL_FillSurfaceRect(hud, nullptr, SDL_MapSurfaceRGBA(hud, 0, 0, 0, 0));
    int lineHeight = TTF_GetFontLineSkip(font);
    SDL_Rect band{0, 0, HUD_WIDTH, 16 + lineHeight * static_cast<int>(lines.size())};
    SDL_FillSurfaceRect(hud, &band, SDL_MapSurfaceRGBA(hud, 0, 0, 0, 140));
    int y = 8;
    for (const std::string &line : lines) {
        SDL_Surface *text = line.empty() ? nullptr : TTF_RenderText_Blended(font, line.c_str(), 0, SDL_Color{255, 255, 255, 255});
        if (text != nullptr) {
            SDL_Rect where{16, y, text->w, text->h};
            SDL_BlitSurface(text, nullptr, hud, &where);
            SDL_DestroySurface(text);
        }
        y += lineHeight;
    }
    // ARGB8888 is B, G, R, A in memory: GL_BGRA, the GPU's own order.
    glBindTexture(GL_TEXTURE_2D, hudTexture);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, HUD_WIDTH, HUD_HEIGHT, GL_BGRA, GL_UNSIGNED_BYTE, hud->pixels);
    SDL_DestroySurface(hud);
}

// The HUD texture at the top left of the window.
void DrawHud(GLuint hudTexture)
{
    constexpr float RIGHT = HUD_WIDTH * HUD_SCALE;
    constexpr float BOTTOM = HEIGHT - HUD_HEIGHT * HUD_SCALE;
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, WIDTH, 0.0, HEIGHT, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBindTexture(GL_TEXTURE_2D, hudTexture);
    glBegin(GL_QUADS);
    glTexCoord2f(0.0f, 0.0f);
    glVertex2f(0.0f, HEIGHT);
    glTexCoord2f(0.0f, 1.0f);
    glVertex2f(0.0f, BOTTOM);
    glTexCoord2f(1.0f, 1.0f);
    glVertex2f(RIGHT, BOTTOM);
    glTexCoord2f(1.0f, 0.0f);
    glVertex2f(RIGHT, HEIGHT);
    glEnd();
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
}

std::string TextureLine(const CompressedTexture &texture)
{
    char line[160];
    std::snprintf(line, sizeof(line), "%s: %s%u x %u %s, %u levels: %zu KB (32-bit: %zu KB)", texture.label.c_str(), texture.faceCount == 6 ? "6 x " : "",
                  texture.width, texture.height, image::DescribeCompressedFormat(texture.format), texture.levelCount, (texture.compressedBytes + 1023) / 1024,
                  (texture.uncompressedBytes + 1023) / 1024);
    return line;
}

std::vector<std::string> HudLines(const std::array<const CompressedTexture *, 4> &textures, double loadMilliseconds, double skyMilliseconds,
                                  bool mipmaps, double frameMilliseconds)
{
    std::vector<std::string> lines;
    for (const CompressedTexture *texture : textures)
        lines.push_back(TextureLine(*texture));
    char line[160];
    std::snprintf(line, sizeof(line), "3 DDS files read and uploaded in %.1f ms; the sky compressed here in %.1f ms", loadMilliseconds, skyMilliseconds);
    lines.emplace_back(line);
    const char *filter = mipmaps ? "on (trilinear)" : "off (GL_LINEAR: watch the floor shimmer)";
    std::snprintf(line, sizeof(line), "A: mipmaps %s   frame %.1f ms", filter, frameMilliseconds);
    lines.emplace_back(line);
    return lines;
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
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD) || !TTF_Init()) {
        std::printf("gl_compressed_textures: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window *window = SDL_CreateWindow("GL Compressed Textures", WIDTH, HEIGHT, SDL_WINDOW_OPENGL);
    SDL_GLContext context = window != nullptr ? SDL_GL_CreateContext(window) : nullptr;
    TTF_Font *font = TTF_OpenFontIO(SDL_IOFromConstMem(FONT, sizeof(FONT)), true, 22.0f);
    if (context == nullptr || font == nullptr) {
        std::printf("gl_compressed_textures: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetSwapInterval(1);

    Clock::time_point loadStart = Clock::now();
    CompressedTexture stone = LoadTexture("D:\\textures\\stone_floor.dds", "stone_floor.dds", GL_REPEAT);
    CompressedTexture leaves = LoadTexture("D:\\textures\\leaves.dds", "leaves.dds", GL_CLAMP_TO_EDGE);
    CompressedTexture glass = LoadTexture("D:\\textures\\stained_glass.dds", "stained_glass.dds", GL_CLAMP_TO_EDGE);
    double loadMilliseconds = MillisecondsSince(loadStart);
    double skyMilliseconds = 0.0;
    CompressedTexture sky = MakeSky(&skyMilliseconds);
    std::array<const CompressedTexture *, 4> textures = {&stone, &leaves, &glass, &sky};
    for (const CompressedTexture *texture : textures)
        std::printf("gl_compressed_textures: %s\n", TextureLine(*texture).c_str());
    std::printf("gl_compressed_textures: DDS files %.1f ms, sky compression %.1f ms\n", loadMilliseconds, skyMilliseconds);

    GLuint hudTexture = MakeHudTexture();
    GLuint floorList = MakeFloor();
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);

    bool mipmaps = true;
    Uint64 start = SDL_GetTicksNS();
    Uint64 lastFrame = start;
    Uint64 nextHudUpdate = 0;
    double frameSum = 0.0;
    int framesSummed = 0;
    double frameMilliseconds = 0.0;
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
        DrawHud(hudTexture);
        SDL_GL_SwapWindow(window);

        Uint64 now = SDL_GetTicksNS();
        frameSum += static_cast<double>(now - lastFrame) / SDL_NS_PER_MS;
        framesSummed++;
        lastFrame = now;
        if (now >= nextHudUpdate) {
            frameMilliseconds = frameSum / framesSummed;
            frameSum = 0.0;
            framesSummed = 0;
            UpdateHud(font, hudTexture, HudLines(textures, loadMilliseconds, skyMilliseconds, mipmaps, frameMilliseconds));
            nextHudUpdate = now + SDL_NS_PER_SECOND / 2;
        }
    }
    TTF_CloseFont(font);
    TTF_Quit();
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
