// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The OpenGL viewport tests on the native context API: draws stay inside the viewport (OpenGL 1.5 §2.11, §2.12: primitives
// are clipped to the view volume before the viewport transform), while glClear is limited by the scissor box only.
// Geometry reaching far past clip space's ±w is drawn into viewports of the window (rows counted up from its bottom) and of
// framebuffer objects kept swizzled and linearly (rows counted up from their first line): the example of GitHub issue #5
// (one triangle reaching below the top half's viewport), split screen with four viewports and with two, viewports partly
// off the surface and larger than it, a viewport cut by the scissor box, lines and points, a vertex program, an empty
// viewport, clears between draws and glDrawPixels outside the viewport. Every check reads the pixels back with
// glReadPixels. Each check prints "gl_viewport: PASS ..." or "gl_viewport: FAIL ..." to the debug output, after
// "gl_viewport: running <group>"; "gl_viewport: done, P passed, F failed" ends the run. The title then keeps drawing a
// four-player split screen.

#include <GL/gl.h>
#include <GL/glext.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <xodk.hpp>

#include "test_status.hpp"

namespace status = tests::status;
using namespace xodk::graphics;

namespace {

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;
constexpr int GROUPS = 11;

int passed = 0;
int failed = 0;

// The group the checks report under.
const char *currentGroup = "";

void BeginGroup(const char *group)
{
    currentGroup = group;
    std::printf("gl_viewport: running %s\n", group);
    status::Begin("%s", group);
}

void Report(bool ok, const char *check, const char *detail)
{
    if (ok)
        passed++;
    else
        failed++;
    status::Report(ok ? status::Verdict::PASS : status::Verdict::FAIL, "gl_viewport: %s %s: %s (%s)\n", ok ? "PASS" : "FAIL", currentGroup, check, detail);
}

// --- Drawing and reading back

struct Color {
    int red;
    int green;
    int blue;
};

constexpr Color BLACK = {0, 0, 0};
constexpr Color RED = {255, 0, 0};
constexpr Color GREEN = {0, 255, 0};
constexpr Color BLUE = {0, 0, 255};
constexpr Color YELLOW = {255, 255, 0};
constexpr Color WHITE = {255, 255, 255};

// The colour at GL window coordinates (x, y) of the read surface, once the GPU has drawn everything.
Color PixelAt(int x, int y)
{
    uint8_t pixel[4] = {0, 0, 0, 0};
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    return Color{pixel[0], pixel[1], pixel[2]};
}

void CheckPixel(const char *check, int x, int y, const Color &expected)
{
    constexpr int TOLERANCE = 4;
    Color color = PixelAt(x, y);
    bool ok = std::abs(color.red - expected.red) <= TOLERANCE && std::abs(color.green - expected.green) <= TOLERANCE
              && std::abs(color.blue - expected.blue) <= TOLERANCE;
    char detail[96];
    std::snprintf(detail, sizeof(detail), "(%d, %d) is %d %d %d, expected %d %d %d", x, y, color.red, color.green, color.blue, expected.red, expected.green,
                  expected.blue);
    Report(ok, check, detail);
}

void CheckNoError(const char *check)
{
    GLenum error = glGetError();
    char detail[48];
    std::snprintf(detail, sizeof(detail), "glGetError 0x%04X", error);
    Report(error == GL_NO_ERROR, check, detail);
}

// Identity matrices (vertices in clip space), white, no texturing, blending, depth, stencil or scissor test.
void ResetState()
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_VERTEX_PROGRAM_ARB);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glPointSize(1.0f);
    glLineWidth(1.0f);
    glColor3f(1.0f, 1.0f, 1.0f);
}

// Clears the colour buffer to color with the scissor test as it is.
void ClearTo(const Color &color)
{
    glClearColor(static_cast<float>(color.red) / 255.0f, static_cast<float>(color.green) / 255.0f, static_cast<float>(color.blue) / 255.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
}

// Clears the whole surface to color: full viewport, no scissor test.
void ClearSurface(const Color &color, int width, int height)
{
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, width, height);
    ClearTo(color);
}

void SetColor(const Color &color)
{
    glColor3ub(static_cast<GLubyte>(color.red), static_cast<GLubyte>(color.green), static_cast<GLubyte>(color.blue));
}

// A quad over clip space from -extent to extent: the whole viewport, and far past it.
void FillPastViewport(const Color &color, float extent = 3.0f)
{
    SetColor(color);
    glBegin(GL_QUADS);
    glVertex2f(-extent, -extent);
    glVertex2f(extent, -extent);
    glVertex2f(extent, extent);
    glVertex2f(-extent, extent);
    glEnd();
}

// The triangle of issue #5: its tip at y = -3 in clip space, well below the viewport's bottom edge.
void IssueTriangle(const Color &color)
{
    SetColor(color);
    glBegin(GL_TRIANGLES);
    glVertex3f(-0.5f, 0.5f, 0.0f);
    glVertex3f(0.5f, 0.5f, 0.0f);
    glVertex3f(0.0f, -3.0f, 0.0f);
    glEnd();
}

// --- The window

void TestIssueExample()
{
    BeginGroup("issue example");
    ResetState();
    ClearSurface(BLACK, WIDTH, HEIGHT);
    glViewport(0, 240, 640, 240);
    // The viewport does not limit a clear: the whole window turns blue.
    ClearTo(BLUE);
    IssueTriangle(RED);
    CheckPixel("the triangle inside the viewport", 320, 400, RED);
    CheckPixel("the viewport's bottom row", 320, 240, RED);
    CheckPixel("the row below the viewport keeps the clear colour", 320, 239, BLUE);
    CheckPixel("below the viewport keeps the clear colour", 320, 100, BLUE);
    CheckPixel("the clear reached the bottom of the window", 10, 10, BLUE);
    CheckNoError("no error");
}

void TestSplitScreen()
{
    BeginGroup("split screen");
    ResetState();
    ClearSurface(BLACK, WIDTH, HEIGHT);
    constexpr Color PLAYERS[4] = {RED, GREEN, BLUE, YELLOW};
    constexpr int ORIGINS[4][2] = {{0, 240}, {320, 240}, {0, 0}, {320, 0}};
    for (int player = 0; player < 4; player++) {
        glViewport(ORIGINS[player][0], ORIGINS[player][1], 320, 240);
        FillPastViewport(PLAYERS[player]);
    }
    CheckPixel("player 1 (top left)", 160, 360, RED);
    CheckPixel("player 2 (top right)", 480, 360, GREEN);
    CheckPixel("player 3 (bottom left)", 160, 120, BLUE);
    CheckPixel("player 4 (bottom right)", 480, 120, YELLOW);
    CheckPixel("player 1's last column", 319, 300, RED);
    CheckPixel("player 2's first column", 320, 300, GREEN);
    CheckPixel("player 1's bottom row", 100, 240, RED);
    CheckPixel("player 3's top row", 100, 239, BLUE);
    CheckPixel("player 4's corner", 320, 239, YELLOW);

    // Two players side by side, each with the issue's triangle and a quad reaching across the other's half.
    ClearSurface(BLACK, WIDTH, HEIGHT);
    glViewport(0, 0, 320, 480);
    IssueTriangle(RED);
    glViewport(320, 0, 320, 480);
    SetColor(GREEN);
    glBegin(GL_QUADS);
    glVertex2f(-5.0f, -0.25f);
    glVertex2f(0.0f, -0.25f);
    glVertex2f(0.0f, 0.25f);
    glVertex2f(-5.0f, 0.25f);
    glEnd();
    CheckPixel("left player's triangle", 160, 300, RED);
    CheckPixel("right player's quad", 400, 240, GREEN);
    CheckPixel("right player's quad stops at its viewport", 319, 240, BLACK);
    CheckPixel("left of the left player's triangle", 40, 240, BLACK);
    CheckNoError("no error");
}

void TestViewportOffSurface()
{
    BeginGroup("viewport off the surface");
    ResetState();
    ClearSurface(BLACK, WIDTH, HEIGHT);
    glViewport(-320, -240, 640, 480);
    FillPastViewport(RED);
    CheckPixel("bottom left quarter drawn", 160, 120, RED);
    CheckPixel("right of it untouched", 320, 120, BLACK);
    CheckPixel("above it untouched", 160, 240, BLACK);

    ClearSurface(BLACK, WIDTH, HEIGHT);
    glViewport(400, 300, 640, 480);
    FillPastViewport(GREEN);
    CheckPixel("top right corner drawn", 639, 479, GREEN);
    CheckPixel("the viewport's first pixel", 400, 300, GREEN);
    CheckPixel("left of the viewport", 399, 350, BLACK);
    CheckPixel("below the viewport", 450, 299, BLACK);

    // A viewport larger than the surface: clip space's lower left quarter covers the whole window.
    ClearSurface(BLACK, WIDTH, HEIGHT);
    glViewport(0, 0, 1280, 960);
    SetColor(BLUE);
    glBegin(GL_QUADS);
    glVertex2f(-1.0f, -1.0f);
    glVertex2f(0.0f, -1.0f);
    glVertex2f(0.0f, 0.0f);
    glVertex2f(-1.0f, 0.0f);
    glEnd();
    CheckPixel("a viewport larger than the window: bottom left", 0, 0, BLUE);
    CheckPixel("a viewport larger than the window: top right", 639, 479, BLUE);
    CheckNoError("no error");
}

void TestScissorAndViewport()
{
    BeginGroup("scissor and viewport");
    ResetState();
    ClearSurface(BLACK, WIDTH, HEIGHT);
    glViewport(100, 100, 200, 200);
    glScissor(200, 50, 200, 100);
    glEnable(GL_SCISSOR_TEST);
    FillPastViewport(RED);
    CheckPixel("inside both", 250, 125, RED);
    CheckPixel("in the viewport, not the scissor box", 150, 125, BLACK);
    CheckPixel("in the scissor box, not the viewport", 250, 75, BLACK);
    CheckPixel("right of the viewport, in the scissor box", 350, 125, BLACK);
    CheckPixel("above the scissor box, in the viewport", 250, 200, BLACK);

    // A scissor box inside the viewport: the scissor box alone limits.
    glScissor(150, 150, 20, 20);
    FillPastViewport(GREEN);
    CheckPixel("a scissor box inside the viewport", 160, 160, GREEN);
    CheckPixel("outside that scissor box", 180, 180, BLACK);

    // Viewport and scissor box apart: nothing is drawn.
    ClearSurface(BLACK, WIDTH, HEIGHT);
    glViewport(0, 0, 100, 100);
    glScissor(300, 300, 100, 100);
    glEnable(GL_SCISSOR_TEST);
    FillPastViewport(BLUE);
    glDisable(GL_SCISSOR_TEST);
    CheckPixel("apart: the viewport untouched", 50, 50, BLACK);
    CheckPixel("apart: the scissor box untouched", 350, 350, BLACK);
    CheckNoError("no error");
}

void TestClears()
{
    BeginGroup("clears");
    ResetState();
    ClearSurface(BLACK, WIDTH, HEIGHT);
    glViewport(0, 0, 100, 100);
    ClearTo(RED);
    CheckPixel("a clear outside a small viewport", 500, 400, RED);
    glScissor(10, 10, 50, 50);
    glEnable(GL_SCISSOR_TEST);
    ClearTo(GREEN);
    CheckPixel("a scissored clear inside its box", 20, 20, GREEN);
    CheckPixel("a scissored clear outside its box", 80, 80, RED);
    glScissor(400, 300, 50, 50);
    ClearTo(BLUE);
    CheckPixel("a scissored clear outside the viewport", 420, 320, BLUE);
    glDisable(GL_SCISSOR_TEST);

    // Draw, clear, draw: the draws after a clear are clipped to the viewport again.
    ClearSurface(BLACK, WIDTH, HEIGHT);
    glViewport(0, 0, 320, 480);
    FillPastViewport(GREEN);
    ClearTo(BLACK);
    FillPastViewport(RED);
    CheckPixel("draw after clear: inside the viewport", 160, 240, RED);
    CheckPixel("draw after clear: outside the viewport", 480, 240, BLACK);
    CheckNoError("no error");
}

void TestLinesAndPoints()
{
    BeginGroup("lines and points");
    ResetState();
    ClearSurface(BLACK, WIDTH, HEIGHT);
    glViewport(200, 200, 100, 100);
    SetColor(WHITE);
    glBegin(GL_LINES);
    glVertex2f(-4.0f, 0.01f);
    glVertex2f(4.0f, 0.01f);
    glVertex2f(0.01f, -4.0f);
    glVertex2f(0.01f, 4.0f);
    glEnd();
    CheckPixel("a horizontal line inside the viewport", 250, 250, WHITE);
    CheckPixel("a horizontal line left of the viewport", 150, 250, BLACK);
    CheckPixel("a horizontal line right of the viewport", 350, 250, BLACK);
    CheckPixel("a vertical line below the viewport", 250, 150, BLACK);
    CheckPixel("a vertical line above the viewport", 250, 350, BLACK);
    glPointSize(5.0f);
    glBegin(GL_POINTS);
    glVertex2f(0.5f, 0.5f);
    glVertex2f(3.0f, 0.5f);
    glEnd();
    CheckPixel("a point inside the viewport", 275, 275, WHITE);
    CheckPixel("a point outside the viewport", 350, 275, BLACK);
    CheckNoError("no error");
}

void TestVertexProgram()
{
    BeginGroup("vertex program");
    ResetState();
    constexpr const char *PROGRAM = "!!ARBvp1.0\nMOV result.position, vertex.position;\nMOV result.color, vertex.color;\nEND\n";
    GLuint program = 0;
    glGenProgramsARB(1, &program);
    glBindProgramARB(GL_VERTEX_PROGRAM_ARB, program);
    glProgramStringARB(GL_VERTEX_PROGRAM_ARB, GL_PROGRAM_FORMAT_ASCII_ARB, static_cast<GLsizei>(std::strlen(PROGRAM)), PROGRAM);
    CheckNoError("the program loads");
    ClearSurface(BLACK, WIDTH, HEIGHT);
    glEnable(GL_VERTEX_PROGRAM_ARB);
    glViewport(0, 240, 640, 240);
    IssueTriangle(RED);
    glViewport(320, 0, 320, 240);
    FillPastViewport(GREEN);
    glDisable(GL_VERTEX_PROGRAM_ARB);
    glDeleteProgramsARB(1, &program);
    CheckPixel("the triangle inside the viewport", 320, 400, RED);
    CheckPixel("the triangle below the viewport", 160, 100, BLACK);
    CheckPixel("below the triangle, the second viewport's quad", 320, 200, GREEN);
    CheckPixel("the quad inside its viewport", 480, 120, GREEN);
    CheckPixel("the quad left of its viewport", 100, 120, BLACK);
    CheckNoError("no error");
}

void TestEmptyViewport()
{
    BeginGroup("empty viewport");
    ResetState();
    ClearSurface(BLACK, WIDTH, HEIGHT);
    glViewport(100, 100, 0, 50);
    FillPastViewport(RED);
    glViewport(100, 100, 50, 0);
    FillPastViewport(RED);
    glViewport(700, 100, 100, 100);
    FillPastViewport(RED);
    CheckPixel("nothing drawn at the viewport's origin", 100, 100, BLACK);
    CheckPixel("nothing drawn elsewhere", 320, 240, BLACK);
    CheckPixel("nothing drawn at the right edge", 639, 150, BLACK);
    CheckNoError("no error");
    glViewport(0, 0, WIDTH, HEIGHT);
    FillPastViewport(GREEN, 1.0f);
    CheckPixel("drawing again after them", 320, 240, GREEN);
}

void TestDrawPixels()
{
    BeginGroup("glDrawPixels");
    ResetState();
    ClearSurface(BLACK, WIDTH, HEIGHT);
    glViewport(0, 0, 100, 100);
    uint8_t pixels[8 * 8 * 4];
    for (size_t index = 0; index < sizeof(pixels); index += 4) {
        pixels[index] = 0;
        pixels[index + 1] = 0;
        pixels[index + 2] = 255;
        pixels[index + 3] = 255;
    }
    glWindowPos2i(300, 300);
    glDrawPixels(8, 8, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    CheckPixel("pixels drawn outside the viewport", 304, 304, BLUE);
    FillPastViewport(RED);
    CheckPixel("a draw after them stays in the viewport", 200, 200, BLACK);
    CheckPixel("and fills it", 50, 50, RED);
    CheckNoError("no error");
}

// --- Framebuffer objects

// A colour texture of width x height without data, nearest filtering, clamped: swizzled when both sides are powers of two,
// linear otherwise.
GLuint NewColorTexture(int width, int height)
{
    GLuint name = 0;
    glGenTextures(1, &name);
    glBindTexture(GL_TEXTURE_2D, name);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    return name;
}

// Viewports in a framebuffer object of width x height, whose rows count up from its first line (the window's count up from
// its last): GL's y is the same in both, so the checks are too.
void TestFramebufferObject(const char *group, int width, int height)
{
    BeginGroup(group);
    ResetState();
    GLuint texture = NewColorTexture(width, height);
    GLuint framebuffer = 0;
    glGenFramebuffersEXT(1, &framebuffer);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, framebuffer);
    glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_2D, texture, 0);
    GLenum framebufferStatus = glCheckFramebufferStatusEXT(GL_FRAMEBUFFER_EXT);
    char detail[48];
    std::snprintf(detail, sizeof(detail), "status 0x%04X", framebufferStatus);
    Report(framebufferStatus == GL_FRAMEBUFFER_COMPLETE_EXT, "complete", detail);
    int halfWidth = width / 2;
    int halfHeight = height / 2;

    // The issue's example in the top half.
    ClearSurface(BLACK, width, height);
    glViewport(0, halfHeight, width, halfHeight);
    ClearTo(BLUE);
    IssueTriangle(RED);
    CheckPixel("the triangle inside the top half", halfWidth, height * 3 / 4, RED);
    CheckPixel("the viewport's bottom row", halfWidth, halfHeight, RED);
    CheckPixel("the row below it", halfWidth, halfHeight - 1, BLUE);
    CheckPixel("below the viewport", halfWidth, height / 4, BLUE);

    // Split in four.
    ClearSurface(BLACK, width, height);
    constexpr Color PLAYERS[4] = {RED, GREEN, BLUE, YELLOW};
    const int origins[4][2] = {{0, halfHeight}, {halfWidth, halfHeight}, {0, 0}, {halfWidth, 0}};
    for (int player = 0; player < 4; player++) {
        glViewport(origins[player][0], origins[player][1], halfWidth, halfHeight);
        FillPastViewport(PLAYERS[player]);
    }
    CheckPixel("top left quarter", halfWidth / 2, height * 3 / 4, RED);
    CheckPixel("top right quarter", width * 3 / 4, height * 3 / 4, GREEN);
    CheckPixel("bottom left quarter", halfWidth / 2, height / 4, BLUE);
    CheckPixel("bottom right quarter", width * 3 / 4, height / 4, YELLOW);
    CheckPixel("bottom left's last pixel", halfWidth - 1, halfHeight - 1, BLUE);

    // Partly off the surface.
    ClearSurface(BLACK, width, height);
    glViewport(halfWidth, -halfHeight, width, height);
    FillPastViewport(GREEN);
    CheckPixel("off the surface: drawn part", width * 3 / 4, height / 4, GREEN);
    CheckPixel("off the surface: above it", width * 3 / 4, height * 3 / 4, BLACK);
    CheckPixel("off the surface: left of it", halfWidth - 1, height / 4, BLACK);

    // Cut by the scissor box.
    ClearSurface(BLACK, width, height);
    glViewport(0, 0, halfWidth, height);
    glScissor(0, 0, width, halfHeight);
    glEnable(GL_SCISSOR_TEST);
    FillPastViewport(RED);
    glDisable(GL_SCISSOR_TEST);
    CheckPixel("viewport and scissor box: inside both", halfWidth / 2, height / 4, RED);
    CheckPixel("viewport and scissor box: in the viewport only", halfWidth / 2, height * 3 / 4, BLACK);
    CheckPixel("viewport and scissor box: in the scissor box only", width * 3 / 4, height / 4, BLACK);

    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
    glDeleteFramebuffersEXT(1, &framebuffer);
    glDeleteTextures(1, &texture);
    CheckNoError("no error");
}

// --- The scene the title keeps showing

// Four players, each with a spinning triangle far larger than its viewport.
void DrawShowcase(int frame)
{
    ResetState();
    ClearSurface(BLACK, WIDTH, HEIGHT);
    constexpr Color PLAYERS[4] = {RED, GREEN, BLUE, YELLOW};
    constexpr int ORIGINS[4][2] = {{0, 240}, {320, 240}, {0, 0}, {320, 0}};
    for (int player = 0; player < 4; player++) {
        glViewport(ORIGINS[player][0] + 4, ORIGINS[player][1] + 4, 312, 232);
        glLoadIdentity();
        glRotatef(static_cast<float>(frame * (player + 1)), 0.0f, 0.0f, 1.0f);
        SetColor(PLAYERS[player]);
        glBegin(GL_TRIANGLES);
        glVertex2f(-0.2f, -0.2f);
        glVertex2f(0.2f, -0.2f);
        glVertex2f(0.0f, 3.0f);
        glEnd();
    }
    status::DrawOverFrame();
    gl::SwapBuffers();
}

}  // namespace

int main()
{
    if (!video::SetMode(WIDTH, HEIGHT, 32, video::DEFAULT_REFRESH_HZ))
        return 1;
    gl::ContextResult result = gl::ContextResult::SUCCESS;
    gl::Context *context = gl::CreateContext(gl::ContextAttributes{}, &result);
    if (context == nullptr || !gl::MakeCurrent(context)) {
        std::printf("gl_viewport: no context: %s\n", gl::DescribeContextResult(result));
        return 1;
    }
    std::printf("gl_viewport: start\n");
    status::Start("gl_viewport", GROUPS, status::Display::OVER_GPU);
    TestIssueExample();
    TestSplitScreen();
    TestViewportOffSurface();
    TestScissorAndViewport();
    TestClears();
    TestLinesAndPoints();
    TestVertexProgram();
    TestEmptyViewport();
    TestDrawPixels();
    TestFramebufferObject("swizzled framebuffer object", 64, 64);
    TestFramebufferObject("linear framebuffer object", 96, 64);
    std::printf("gl_viewport: done, %d passed, %d failed\n", passed, failed);
    status::Finish();

    for (int frame = 0;; frame++)
        DrawShowcase(frame);
}
