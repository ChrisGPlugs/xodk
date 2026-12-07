// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Colour buffers in the GPU's tiles: that every pixel lands where GL says, and what the tiled layout saves. XODK tiles
// the window's colour buffers and gives colour renderbuffers a spare tile (gpu::AllocateColorBuffer); gpu::
// SetColorTilesEnabled(false) lays new ones out plainly, for comparison.
//
// Correctness: four rectangles meeting at an odd corner (333, 211) and one-pixel lines on rows and columns either side of
// 32-pixel boundaries, drawn into the window and into 1280 x 720 framebuffer objects of 32-bit and 16-bit colour, tiled
// and not, then read back with glReadPixels (the processor reading the memory through the same tile).
//     gl_color_tiles: PASS|FAIL <target>: <check> (<what the pixels show>)
//
// Timing, in 1280 x 720 framebuffer objects (A8R8G8B8 with Z24S8, R5G6B5 with Z16), colour tiled and not (the depth
// buffer tiled in both): eight blended full-screen passes of one texture, and eight textured full-screen layers drawn back
// to front with the depth test (nothing culled), each timed from the clear to the GPU going idle (the fastest of a few
// frames). xemu has no tiles: its timings say nothing.
//     gl_color_tiles: RESULT <format> <tiled|plain> blended <us> layered <us>
// then "gl_color_tiles: done, P passed, F failed".

#include <GL/gl.h>
#include <GL/glext.h>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>
#include <xodk.hpp>

#include "test_status.hpp"

namespace status = tests::status;
using namespace xodk::graphics;

namespace {

constexpr int WINDOW_WIDTH = 640;
constexpr int WINDOW_HEIGHT = 480;
constexpr int TARGET_WIDTH = 1280;
constexpr int TARGET_HEIGHT = 720;
// The passes of each timing scene, the frames timed (the first is left out), and the side of its texture.
constexpr int PASSES = 8;
constexpr int FRAMES = 4;
constexpr int TEXTURE_SIDE = 256;
// Where the four rectangles meet, and the rows and columns of the one-pixel lines.
constexpr int CORNER_X = 333;
constexpr int CORNER_Y = 211;
constexpr int LINES[] = {31, 32, 63, 64, 95, 127, 128, 255};

int passed = 0;
int failed = 0;
double cyclesPerMicrosecond = 733.0;
GLuint texture = 0;

void Report(bool ok, const char *target, const char *check, const char *detail)
{
    if (ok)
        passed++;
    else
        failed++;
    status::Report(ok ? status::Verdict::PASS : status::Verdict::FAIL, "gl_color_tiles: %s %s: %s (%s)\n", ok ? "PASS" : "FAIL", target, check, detail);
}

// --- Targets

// A framebuffer object of TARGET_WIDTH x TARGET_HEIGHT with a colour and a depth renderbuffer.
struct Framebuffer {
    GLuint name = 0;
    GLuint color = 0;
    GLuint depth = 0;
};

Framebuffer MakeFramebuffer(GLenum colorFormat, GLenum depthFormat, bool tiled)
{
    gpu::SetColorTilesEnabled(tiled);
    Framebuffer framebuffer;
    glGenFramebuffersEXT(1, &framebuffer.name);
    glGenRenderbuffersEXT(1, &framebuffer.color);
    glGenRenderbuffersEXT(1, &framebuffer.depth);
    glBindRenderbufferEXT(GL_RENDERBUFFER_EXT, framebuffer.color);
    glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, colorFormat, TARGET_WIDTH, TARGET_HEIGHT);
    glBindRenderbufferEXT(GL_RENDERBUFFER_EXT, framebuffer.depth);
    glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, depthFormat, TARGET_WIDTH, TARGET_HEIGHT);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, framebuffer.name);
    glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_RENDERBUFFER_EXT, framebuffer.color);
    glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_RENDERBUFFER_EXT, framebuffer.depth);
    if (glCheckFramebufferStatusEXT(GL_FRAMEBUFFER_EXT) != GL_FRAMEBUFFER_COMPLETE_EXT)
        std::printf("gl_color_tiles: a framebuffer object is not complete\n");
    gpu::SetColorTilesEnabled(true);
    return framebuffer;
}

void DeleteFramebuffer(Framebuffer &framebuffer)
{
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
    glDeleteFramebuffersEXT(1, &framebuffer.name);
    glDeleteRenderbuffersEXT(1, &framebuffer.color);
    glDeleteRenderbuffersEXT(1, &framebuffer.depth);
    framebuffer = Framebuffer{};
}

// Draws into framebuffer (0: the window) of width x height: the projection maps GL window coordinates.
void Target(GLuint framebuffer, int width, int height)
{
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, framebuffer);
    glViewport(0, 0, width, height);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, width, 0.0, height, 0.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

// --- Drawing

using Color = std::array<GLubyte, 3>;

void DrawRectangle(int left, int bottom, int right, int top, float depth, const Color &color)
{
    glColor4ub(color[0], color[1], color[2], 255);
    glBegin(GL_QUADS);
    glTexCoord2f(0.0f, 0.0f);
    glVertex3f(static_cast<float>(left), static_cast<float>(bottom), -depth);
    glTexCoord2f(4.0f, 0.0f);
    glVertex3f(static_cast<float>(right), static_cast<float>(bottom), -depth);
    glTexCoord2f(4.0f, 3.0f);
    glVertex3f(static_cast<float>(right), static_cast<float>(top), -depth);
    glTexCoord2f(0.0f, 3.0f);
    glVertex3f(static_cast<float>(left), static_cast<float>(top), -depth);
    glEnd();
}

void MakeTexture()
{
    std::vector<uint32_t> texels(TEXTURE_SIDE * TEXTURE_SIDE);
    uint32_t seed = 4242;
    for (uint32_t &texel : texels) {
        seed = seed * 1664525u + 1013904223u;
        texel = (seed >> 8) | 0x80808080u;
    }
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, TEXTURE_SIDE, TEXTURE_SIDE, 0, GL_BGRA, GL_UNSIGNED_BYTE, texels.data());
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
}

// --- Correctness

constexpr Color RED = {255, 0, 0};
constexpr Color GREEN = {0, 255, 0};
constexpr Color BLUE = {0, 0, 255};
constexpr Color YELLOW = {255, 255, 0};
constexpr Color WHITE = {255, 255, 255};

// The colour name of a pixel of the bound target: red, green, blue, yellow, white, black or other.
const char *ColorAt(int x, int y)
{
    GLubyte pixel[4] = {};
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    bool red = pixel[0] > 160;
    bool green = pixel[1] > 160;
    bool blue = pixel[2] > 160;
    bool redOff = pixel[0] < 64;
    bool greenOff = pixel[1] < 64;
    bool blueOff = pixel[2] < 64;
    if (red && green && blue)
        return "white";
    if (red && green && blueOff)
        return "yellow";
    if (red && greenOff && blueOff)
        return "red";
    if (green && redOff && blueOff)
        return "green";
    if (blue && redOff && greenOff)
        return "blue";
    if (redOff && greenOff && blueOff)
        return "black";
    return "other";
}

// The pattern: four rectangles meeting at the corner, then white one-pixel lines along LINES (rows and columns).
void DrawPattern(int width, int height)
{
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_DEPTH_TEST);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    DrawRectangle(0, 0, CORNER_X, CORNER_Y, 0.5f, RED);
    DrawRectangle(CORNER_X, 0, width, CORNER_Y, 0.5f, GREEN);
    DrawRectangle(0, CORNER_Y, CORNER_X, height, 0.5f, BLUE);
    DrawRectangle(CORNER_X, CORNER_Y, width, height, 0.5f, YELLOW);
    for (int line : LINES) {
        DrawRectangle(line, 0, line + 1, 8, 0.5f, WHITE);
        DrawRectangle(0, line, 8, line + 1, 0.5f, WHITE);
    }
    glFinish();
}

// The pattern's colour at (x, y), as drawn by DrawPattern.
const char *PatternAt(int x, int y)
{
    for (int line : LINES) {
        if ((x == line && y < 8) || (y == line && x < 8))
            return "white";
    }
    if (y < CORNER_Y)
        return x < CORNER_X ? "red" : "green";
    return x < CORNER_X ? "blue" : "yellow";
}

void CheckPattern(const char *target, int width, int height)
{
    DrawPattern(width, height);
    // Either side of the corner, of the lines, and the four outermost corners of the target.
    std::vector<std::array<int, 2>> points = {{CORNER_X - 1, CORNER_Y - 1}, {CORNER_X, CORNER_Y - 1}, {CORNER_X - 1, CORNER_Y}, {CORNER_X, CORNER_Y},
                                              {0, 0}, {width - 1, 0}, {0, height - 1}, {width - 1, height - 1}};
    for (int line : LINES) {
        points.push_back({line, 3});
        points.push_back({line + 1, 3});
        points.push_back({3, line});
        points.push_back({3, line + 1});
    }
    int wrong = 0;
    char detail[128] = "every pixel as drawn";
    for (const auto &point : points) {
        const char *shown = ColorAt(point[0], point[1]);
        const char *wanted = PatternAt(point[0], point[1]);
        if (std::strcmp(shown, wanted) != 0) {
            if (wrong == 0)
                std::snprintf(detail, sizeof(detail), "(%d, %d) shows %s, not %s", point[0], point[1], shown, wanted);
            wrong++;
        }
    }
    char check[64];
    std::snprintf(check, sizeof(check), "%u pixels of the pattern", static_cast<unsigned>(points.size()));
    Report(wrong == 0, target, check, detail);
}

// --- Timing

// The fastest frame of draw after a clear of colour and depth, in microseconds.
double TimeFrames(void (*draw)())
{
    double fastest = 1e30;
    for (int frame = 0; frame < FRAMES; frame++) {
        glFinish();
        uint64_t start = __builtin_ia32_rdtsc();
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        draw();
        glFinish();
        double microseconds = static_cast<double>(__builtin_ia32_rdtsc() - start) / cyclesPerMicrosecond;
        if (frame > 0 && microseconds < fastest)
            fastest = microseconds;
    }
    return fastest;
}

// Eight blended full-screen passes of the texture.
void DrawBlendedPasses()
{
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    for (int pass = 0; pass < PASSES; pass++)
        DrawRectangle(0, 0, TARGET_WIDTH, TARGET_HEIGHT, 0.5f, {static_cast<GLubyte>(100 + pass * 15), 200, 160});
    glDisable(GL_BLEND);
}

// Eight textured full-screen layers back to front, depth tested.
void DrawLayers()
{
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    for (int layer = 0; layer < PASSES; layer++)
        DrawRectangle(0, 0, TARGET_WIDTH, TARGET_HEIGHT, 0.9f - 0.1f * static_cast<float>(layer), {200, static_cast<GLubyte>(100 + layer * 15), 160});
}

struct Format {
    const char *name;
    GLenum color;
    GLenum depth;
};

constexpr Format FORMATS[] = {{"A8R8G8B8 + Z24S8", GL_RGBA8, GL_DEPTH24_STENCIL8_EXT}, {"R5G6B5 + Z16", GL_RGB5, GL_DEPTH_COMPONENT16}};

void CheckAndTime(const Format &format, bool tiled)
{
    char target[64];
    std::snprintf(target, sizeof(target), "%s %s", format.name, tiled ? "tiled" : "plain");
    status::SetDetail("%s", target);
    Framebuffer framebuffer = MakeFramebuffer(format.color, format.depth, tiled);
    Target(framebuffer.name, TARGET_WIDTH, TARGET_HEIGHT);
    CheckPattern(target, TARGET_WIDTH, TARGET_HEIGHT);
    glEnable(GL_TEXTURE_2D);
    double blended = TimeFrames(DrawBlendedPasses);
    double layered = TimeFrames(DrawLayers);
    glDisable(GL_TEXTURE_2D);
    std::printf("gl_color_tiles: RESULT %s blended %.0f us layered %.0f us\n", target, blended, layered);
    DeleteFramebuffer(framebuffer);
}

}  // namespace

int main()
{
    if (!video::SetMode(WINDOW_WIDTH, WINDOW_HEIGHT, 32, video::DEFAULT_REFRESH_HZ))
        return 1;
    gl::ContextResult result = gl::ContextResult::SUCCESS;
    gl::Context *context = gl::CreateContext(gl::ContextAttributes{}, &result);
    if (context == nullptr || !gl::MakeCurrent(context)) {
        std::printf("gl_color_tiles: no context: %s\n", gl::DescribeContextResult(result));
        return 1;
    }
    if (!gl::SetSwapInterval(0))
        std::printf("gl_color_tiles: the swap interval stays as it was\n");
    std::printf("gl_color_tiles: start\n");
    status::Start("gl_color_tiles", 2, status::Display::OVER_GPU);
    uint64_t stamp = __builtin_ia32_rdtsc();
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
    cyclesPerMicrosecond = static_cast<double>(__builtin_ia32_rdtsc() - stamp) / 250000.0;
    MakeTexture();

    status::Begin("the window");
    Target(0, WINDOW_WIDTH, WINDOW_HEIGHT);
    CheckPattern("window", WINDOW_WIDTH, WINDOW_HEIGHT);
    status::Begin("framebuffer objects");
    for (int round = 0; round < 2; round++) {
        for (const Format &format : FORMATS) {
            CheckAndTime(format, true);
            CheckAndTime(format, false);
        }
    }
    std::printf("gl_color_tiles: done, %d passed, %d failed\n", passed, failed);
    status::Finish();

    Target(0, WINDOW_WIDTH, WINDOW_HEIGHT);
    for (;;) {
        DrawPattern(WINDOW_WIDTH, WINDOW_HEIGHT);
        status::DrawOverFrame();
        gl::SwapBuffers();
    }
}
