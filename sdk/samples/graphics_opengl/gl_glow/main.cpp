// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// GL Glow: neon bars that glow, the way the NV2A affords it at 720p: the glow is gathered small and added once.
//   1. The scene goes to the screen: a dark floor, dark pillars, and the neon bars turning between them.
//   2. The glow: the neon bars alone, in their colours, drawn into a quarter-size BGRA texture through a framebuffer
//      object; the pillars go in first as depth only (colour writes off), so they hide the bars behind them.
//   3. Blur across, into an eighth-size texture: four bilinear taps, each the mean of two texels, averaged by the
//      register combiners in one pass (eight texels wide).
//   4. Blur down at that size, the same way.
//   5. Add: one quad over the screen adds the wide blur and the quarter-size glow (a tighter core), each by its weight
//      (WIDE_GLOW_WEIGHT, CORE_GLOW_WEIGHT), both read in the same pass, blended with glBlendFunc(GL_ONE, GL_ONE).
// The glow is gathered in 32-bit textures and added to the 16-bit screen once: faint light added in many layers to
// R5G6B5 rounds away. Render targets are made BGRA (GL_RGBA8 with GL_BGRA), the GPU's own order, at start-up.
// The picture is 16-bit (R5G6B5, dithered) with a 24-bit depth and stencil buffer, at 720p when the console's video
// settings allow it. A turns the glow off and on, BACK (or Escape) ends the title. Once a second the debug output gets
// the frame statistics, with each pass's GPU time (gl::BeginPass; xemu writes no GPU times).

#include <GL/gl.h>
#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <numbers>
#include <xodk.hpp>

namespace {

using xodk::math::Matrix4;
using xodk::math::Vector3;
namespace gl = xodk::graphics::gl;

constexpr float TURN = 2.0f * std::numbers::pi_v<float>;

// --- The scene

// A box from low to high, anticlockwise from outside.
void AddBox(Vector3 low, Vector3 high)
{
    const float x[2] = {low.x, high.x};
    const float y[2] = {low.y, high.y};
    const float z[2] = {low.z, high.z};
    const int faces[6][4][3] = {{{1, 0, 0}, {1, 1, 0}, {1, 1, 1}, {1, 0, 1}}, {{0, 0, 1}, {0, 1, 1}, {0, 1, 0}, {0, 0, 0}},
                                {{0, 1, 1}, {1, 1, 1}, {1, 1, 0}, {0, 1, 0}}, {{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}},
                                {{0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}}, {{1, 0, 0}, {0, 0, 0}, {0, 1, 0}, {1, 1, 0}}};
    glBegin(GL_QUADS);
    for (const auto &face : faces) {
        for (const auto &corner : face)
            glVertex3f(x[corner[0]], y[corner[1]], z[corner[2]]);
    }
    glEnd();
}

// The floor (dark tiles, in vertex colours) and the pillars (dark, a little lighter at the top).
GLuint MakeRoom()
{
    GLuint list = glGenLists(1);
    glNewList(list, GL_COMPILE);
    glBegin(GL_QUADS);
    for (int row = -8; row < 8; row++) {
        for (int column = -8; column < 8; column++) {
            float shade = (row + column) % 2 == 0 ? 0.08f : 0.12f;
            glColor3f(shade, shade, shade * 1.3f);
            glVertex3f(static_cast<float>(column), 0.0f, static_cast<float>(row + 1));
            glVertex3f(static_cast<float>(column + 1), 0.0f, static_cast<float>(row + 1));
            glVertex3f(static_cast<float>(column + 1), 0.0f, static_cast<float>(row));
            glVertex3f(static_cast<float>(column), 0.0f, static_cast<float>(row));
        }
    }
    glEnd();
    for (int pillar = 0; pillar < 6; pillar++) {
        float angle = TURN * (static_cast<float>(pillar) + 0.5f) / 6.0f;
        Vector3 centre{5.5f * std::cos(angle), 0.0f, 5.5f * std::sin(angle)};
        glColor3f(0.16f, 0.15f, 0.2f);
        AddBox(centre + Vector3{-0.35f, 0.0f, -0.35f}, centre + Vector3{0.35f, 3.5f, 0.35f});
    }
    glEndList();
    return list;
}

// Six neon bars, standing in a ring and turning; each a bright colour.
void DrawNeon(float time)
{
    const float colours[6][3] = {{1.0f, 0.2f, 0.6f}, {0.2f, 0.9f, 1.0f}, {1.0f, 0.75f, 0.2f}, {0.5f, 1.0f, 0.3f}, {0.7f, 0.3f, 1.0f}, {1.0f, 0.35f, 0.2f}};
    for (int bar = 0; bar < 6; bar++) {
        float angle = TURN * static_cast<float>(bar) / 6.0f + time * 0.3f;
        glPushMatrix();
        glTranslatef(2.6f * std::cos(angle), 1.4f + 0.4f * std::sin(time + static_cast<float>(bar)), 2.6f * std::sin(angle));
        glRotatef(time * 50.0f + static_cast<float>(bar) * 30.0f, 0.3f, 0.2f, 1.0f);
        glColor3fv(colours[bar]);
        AddBox(Vector3{-0.06f, -0.8f, -0.06f}, Vector3{0.06f, 0.8f, 0.06f});
        glPopMatrix();
    }
}

// --- Render targets

struct Target {
    GLuint texture = 0;
    GLuint depth = 0;
    GLuint framebuffer = 0;
    int width = 0;
    int height = 0;
};

// A width x height colour texture with a framebuffer object, and a depth buffer when withDepth; false when the GL cannot
// draw into it. Made at start-up: making GPU memory mid-frame stalls.
bool MakeTarget(Target &target, int width, int height, bool withDepth)
{
    target.width = width;
    target.height = height;
    glGenTextures(1, &target.texture);
    glBindTexture(GL_TEXTURE_2D, target.texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    // BGRA, the GPU's own order: given as RGBA, the first draw into it would convert it on the CPU.
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_BGRA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffersEXT(1, &target.framebuffer);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, target.framebuffer);
    glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_2D, target.texture, 0);
    if (withDepth) {
        glGenRenderbuffersEXT(1, &target.depth);
        glBindRenderbufferEXT(GL_RENDERBUFFER_EXT, target.depth);
        glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, GL_DEPTH24_STENCIL8_EXT, width, height);
        glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_RENDERBUFFER_EXT, target.depth);
    }
    bool complete = glCheckFramebufferStatusEXT(GL_FRAMEBUFFER_EXT) == GL_FRAMEBUFFER_COMPLETE_EXT;
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
    return complete;
}

// Starts a flat pass over target (the screen when null, of screenWidth x screenHeight), in units of 0 to 1.
void BeginFlatPass(const Target *target, int screenWidth, int screenHeight)
{
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, target != nullptr ? target->framebuffer : 0);
    glViewport(0, 0, target != nullptr ? target->width : screenWidth, target != nullptr ? target->height : screenHeight);
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0.0, 1.0, 0.0, 1.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glDisable(GL_DEPTH_TEST);
}

void EndFlatPass()
{
    glEnable(GL_DEPTH_TEST);
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
}

// Binds textures to units 0 up and enables 2D texturing there only (none: every unit off).
void BindUnits(std::initializer_list<GLuint> textures)
{
    int unit = 0;
    for (GLuint texture : textures) {
        glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + unit));
        glBindTexture(GL_TEXTURE_2D, texture);
        glEnable(GL_TEXTURE_2D);
        unit++;
    }
    for (; unit < 4; unit++) {
        glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + unit));
        glDisable(GL_TEXTURE_2D);
    }
    glActiveTexture(GL_TEXTURE0);
}

// A quad over the viewport, unit u's coordinates moved by offsets[u] (in 0-1 units of its texture).
void DrawViewportQuad(const std::array<std::array<float, 2>, 4> &offsets)
{
    constexpr float CORNERS[4][2] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
    glBegin(GL_QUADS);
    for (const auto &corner : CORNERS) {
        for (int unit = 0; unit < 4; unit++)
            glMultiTexCoord2f(static_cast<GLenum>(GL_TEXTURE0 + unit), corner[0] + offsets[unit][0], corner[1] + offsets[unit][1]);
        glVertex2f(corner[0], corner[1]);
    }
    glEnd();
}

// --- The combiners

// Stage's colour: scale x (a + b), a and b two texture units' colours (or spare registers), into spare 0 or 1.
void SetSum(GLenum stage, GLenum a, GLenum b, GLenum output, GLenum scale)
{
    glCombinerInputNV(stage, GL_RGB, GL_VARIABLE_A_NV, a, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glCombinerInputNV(stage, GL_RGB, GL_VARIABLE_B_NV, GL_ZERO, GL_UNSIGNED_INVERT_NV, GL_RGB);
    glCombinerInputNV(stage, GL_RGB, GL_VARIABLE_C_NV, b, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glCombinerInputNV(stage, GL_RGB, GL_VARIABLE_D_NV, GL_ZERO, GL_UNSIGNED_INVERT_NV, GL_RGB);
    glCombinerOutputNV(stage, GL_RGB, GL_DISCARD_NV, GL_DISCARD_NV, output, scale, GL_NONE, GL_FALSE, GL_FALSE, GL_FALSE);
    glCombinerOutputNV(stage, GL_ALPHA, GL_DISCARD_NV, GL_DISCARD_NV, GL_DISCARD_NV, GL_NONE, GL_NONE, GL_FALSE, GL_FALSE, GL_FALSE);
}

// The final combiner passes spare 0 on, alpha 1.
void SetFinalSpare0()
{
    for (GLenum variable : {GL_VARIABLE_A_NV, GL_VARIABLE_B_NV, GL_VARIABLE_C_NV, GL_VARIABLE_E_NV, GL_VARIABLE_F_NV})
        glFinalCombinerInputNV(variable, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glFinalCombinerInputNV(GL_VARIABLE_D_NV, GL_SPARE0_NV, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glFinalCombinerInputNV(GL_VARIABLE_G_NV, GL_ZERO, GL_UNSIGNED_INVERT_NV, GL_ALPHA);
}

// Blurs from into to: the mean of units 0 to 3, each from's texture moved by taps[unit] texels along (stepX, stepY).
void BlurPass(const Target &from, const Target &to, const float taps[4], float stepX, float stepY)
{
    BeginFlatPass(&to, 0, 0);
    BindUnits({from.texture, from.texture, from.texture, from.texture});
    glCombinerParameteriNV(GL_NUM_GENERAL_COMBINERS_NV, 3);
    SetSum(GL_COMBINER0_NV, GL_TEXTURE0_ARB, GL_TEXTURE1_ARB, GL_SPARE0_NV, GL_SCALE_BY_ONE_HALF_NV);
    SetSum(GL_COMBINER1_NV, GL_TEXTURE2_ARB, GL_TEXTURE3_ARB, GL_SPARE1_NV, GL_SCALE_BY_ONE_HALF_NV);
    SetSum(GL_COMBINER2_NV, GL_SPARE0_NV, GL_SPARE1_NV, GL_SPARE0_NV, GL_SCALE_BY_ONE_HALF_NV);
    SetFinalSpare0();
    glEnable(GL_REGISTER_COMBINERS_NV);
    std::array<std::array<float, 2>, 4> offsets{};
    for (int unit = 0; unit < 4; unit++)
        offsets[unit] = {taps[unit] * stepX / static_cast<float>(from.width), taps[unit] * stepY / static_cast<float>(from.height)};
    DrawViewportQuad(offsets);
    glDisable(GL_REGISTER_COMBINERS_NV);
    EndFlatPass();
}

// How strongly the glow is added: the wide blur's and the tight core's weights, each 0 to 4. The right strength depends
// on how much of the screen emits: these few thin bars take a strong wide glow, while a scene of mostly neon edges at
// that strength washes the screen out. Start at wide + core (1 and 1) and raise it until the glow reads.
constexpr float WIDE_GLOW_WEIGHT = 4.0f;
constexpr float CORE_GLOW_WEIGHT = 1.0f;
// The combiner's constants hold 0 to 1; its output is scaled by 4 back up.
constexpr float GLOW_WEIGHT_SCALE = 4.0f;

// Adds WIDE_GLOW_WEIGHT x wide + CORE_GLOW_WEIGHT x core over the screen, both read in one pass.
void AddGlow(const Target &wide, const Target &core, int screenWidth, int screenHeight)
{
    BeginFlatPass(nullptr, screenWidth, screenHeight);
    BindUnits({wide.texture, core.texture});
    const GLfloat wideWeight[4] = {WIDE_GLOW_WEIGHT / GLOW_WEIGHT_SCALE, WIDE_GLOW_WEIGHT / GLOW_WEIGHT_SCALE, WIDE_GLOW_WEIGHT / GLOW_WEIGHT_SCALE, 1.0f};
    const GLfloat coreWeight[4] = {CORE_GLOW_WEIGHT / GLOW_WEIGHT_SCALE, CORE_GLOW_WEIGHT / GLOW_WEIGHT_SCALE, CORE_GLOW_WEIGHT / GLOW_WEIGHT_SCALE, 1.0f};
    glCombinerParameterfvNV(GL_CONSTANT_COLOR0_NV, wideWeight);
    glCombinerParameterfvNV(GL_CONSTANT_COLOR1_NV, coreWeight);
    // Spare 0 = 4 x (wide x constant 0 + core x constant 1).
    glCombinerParameteriNV(GL_NUM_GENERAL_COMBINERS_NV, 1);
    glCombinerInputNV(GL_COMBINER0_NV, GL_RGB, GL_VARIABLE_A_NV, GL_TEXTURE0_ARB, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glCombinerInputNV(GL_COMBINER0_NV, GL_RGB, GL_VARIABLE_B_NV, GL_CONSTANT_COLOR0_NV, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glCombinerInputNV(GL_COMBINER0_NV, GL_RGB, GL_VARIABLE_C_NV, GL_TEXTURE1_ARB, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glCombinerInputNV(GL_COMBINER0_NV, GL_RGB, GL_VARIABLE_D_NV, GL_CONSTANT_COLOR1_NV, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glCombinerOutputNV(GL_COMBINER0_NV, GL_RGB, GL_DISCARD_NV, GL_DISCARD_NV, GL_SPARE0_NV, GL_SCALE_BY_FOUR_NV, GL_NONE, GL_FALSE, GL_FALSE, GL_FALSE);
    glCombinerOutputNV(GL_COMBINER0_NV, GL_ALPHA, GL_DISCARD_NV, GL_DISCARD_NV, GL_DISCARD_NV, GL_NONE, GL_NONE, GL_FALSE, GL_FALSE, GL_FALSE);
    SetFinalSpare0();
    glEnable(GL_REGISTER_COMBINERS_NV);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    DrawViewportQuad({});
    glDisable(GL_BLEND);
    glDisable(GL_REGISTER_COMBINERS_NV);
    BindUnits({});
    EndFlatPass();
}

// --- The frame

// 720p when the console's video settings offer it, else 640 x 480.
SDL_Point PickVideoSize()
{
    int count = 0;
    SDL_DisplayMode **modes = SDL_GetFullscreenDisplayModes(SDL_GetPrimaryDisplay(), &count);
    SDL_Point size{640, 480};
    for (int mode = 0; mode < count; mode++) {
        if (modes[mode]->w == 1280 && modes[mode]->h == 720)
            size = SDL_Point{1280, 720};
    }
    SDL_free(modes);
    return size;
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
        std::printf("gl_glow: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    // 16-bit colour (dithered) with 24-bit depth and stencil, which Z-cull works on (16-bit depth turns it off).
    const SDL_GLAttr attributes[6] = {SDL_GL_RED_SIZE, SDL_GL_GREEN_SIZE, SDL_GL_BLUE_SIZE, SDL_GL_ALPHA_SIZE, SDL_GL_DEPTH_SIZE, SDL_GL_STENCIL_SIZE};
    const int bits[6] = {5, 6, 5, 0, 24, 8};
    for (int attribute = 0; attribute < 6; attribute++)
        SDL_GL_SetAttribute(attributes[attribute], bits[attribute]);
    SDL_Point size = PickVideoSize();
    SDL_Window *window = SDL_CreateWindow("GL Glow", size.x, size.y, SDL_WINDOW_OPENGL);
    SDL_GLContext context = window != nullptr ? SDL_GL_CreateContext(window) : nullptr;
    // The glow at a quarter of the screen's width and height, its blur at an eighth.
    Target glow;
    Target across;
    Target blurred;
    if (context == nullptr || !MakeTarget(glow, size.x / 4, size.y / 4, true) || !MakeTarget(across, size.x / 8, size.y / 8, false) ||
        !MakeTarget(blurred, size.x / 8, size.y / 8, false)) {
        std::printf("gl_glow: no window, context or render target: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetSwapInterval(1);
    GLuint room = MakeRoom();
    gl::FrameStatistics *statistics = gl::CreateFrameStatistics({.reportSeconds = 1.0f, .name = "gl_glow"});
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glMatrixMode(GL_PROJECTION);
    double aspect = static_cast<double>(size.x) / size.y;
    glFrustum(-0.5 * aspect, 0.5 * aspect, -0.5, 0.5, 1.0, 50.0);
    glMatrixMode(GL_MODELVIEW);

    bool glowing = true;
    Uint64 start = SDL_GetTicksNS();
    bool running = true;
    while (running) {
        gl::BeginFrame(statistics);
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_GAMEPAD_ADDED)
                SDL_OpenGamepad(event.gdevice.which);
            if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH)
                glowing = !glowing;
            if (IsQuit(event))
                running = false;
        }
        float time = static_cast<float>(SDL_GetTicksNS() - start) / 1e9f;
        float orbit = time * 0.2f;
        Matrix4 view = xodk::math::MakeLookAt(Vector3{7.5f * std::cos(orbit), 3.0f, 7.5f * std::sin(orbit)}, Vector3{0.0f, 1.2f, 0.0f},
                                              Vector3{0.0f, 1.0f, 0.0f});

        gl::BeginPass(statistics, "scene");
        glViewport(0, 0, size.x, size.y);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        glLoadMatrixf(view.Data());
        glCallList(room);
        DrawNeon(time);
        gl::EndPass(statistics);
        if (glowing) {
            gl::BeginPass(statistics, "glow");
            glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, glow.framebuffer);
            glViewport(0, 0, glow.width, glow.height);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
            glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
            glCallList(room);
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            DrawNeon(time);
            gl::EndPass(statistics);
            // Across from the quarter size to the eighth: each eighth-size pixel lies between two quarter-size texels.
            static const float ACROSS_TAPS[4] = {-3.0f, -1.0f, 1.0f, 3.0f};
            static const float DOWN_TAPS[4] = {-2.5f, -0.5f, 0.5f, 2.5f};
            gl::BeginPass(statistics, "across");
            BlurPass(glow, across, ACROSS_TAPS, 1.0f, 0.0f);
            gl::EndPass(statistics);
            gl::BeginPass(statistics, "down");
            BlurPass(across, blurred, DOWN_TAPS, 0.0f, 1.0f);
            gl::EndPass(statistics);
            gl::BeginPass(statistics, "add");
            AddGlow(blurred, glow, size.x, size.y);
            gl::EndPass(statistics);
        }
        if (gl::EndFrame(statistics)) {
            GLenum error = glGetError();
            if (error != GL_NO_ERROR)
                std::printf("gl_glow: GL error 0x%04X\n", error);
        }
        SDL_GL_SwapWindow(window);
    }
    gl::DestroyFrameStatistics(statistics);
    glDeleteLists(room, 1);
    for (Target *target : {&glow, &across, &blurred}) {
        glDeleteFramebuffersEXT(1, &target->framebuffer);
        glDeleteRenderbuffersEXT(1, &target->depth);
        glDeleteTextures(1, &target->texture);
    }
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
