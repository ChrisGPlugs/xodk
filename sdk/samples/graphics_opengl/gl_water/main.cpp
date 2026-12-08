// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// GL Water: a rippling lake that mirrors the sky and the pillars standing in it, with a texture shader's offset read
// (NV_texture_shader's GL_OFFSET_TEXTURE_2D_NV, the NV2A's bump-environment read). Three passes a frame:
//   1. The reflection: the scene mirrored in the water's plane (y = 0) is drawn into a 512 x 256 BGRA texture through
//      a framebuffer object. The mirror turns every triangle's winding round (glFrontFace(GL_CW)), a clip plane keeps
//      what stands above the water, and the sun's direction is set under the mirrored matrix, so the reflection is lit
//      from the mirrored sun.
//   2. The scene: the sky dome and the pillars, lit by fixed function.
//   3. The water: a vertex program gives unit 0 the ripples' coordinates (scrolling), unit 1 the pixel's place on the
//      screen (the clip position divided by w at each vertex: the NV2A has no projective offset read, so the water is
//      a fine grid), and the primary alpha a Fresnel term, more reflection at grazing angles. Unit 0's texture holds
//      signed offsets (GL_DSDT8_NV); the texture shader moves unit 1's read of the reflection by them. One general
//      combiner tints the reflection, the final combiner mixes it with the deep water's colour by the Fresnel term.
// The picture is 16-bit (R5G6B5, dithered) with a 24-bit depth and stencil buffer, at 720p when the console's video
// settings allow it. BACK on a pad (or Escape) ends the title. Once a second the debug output gets the frame time and
// each pass's GPU time, from the frame statistics (gl::BeginPass; xemu writes no GPU times).

#include <GL/gl.h>
#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <numbers>
#include <vector>
#include <xodk.hpp>

namespace {

using xodk::math::Matrix4;
using xodk::math::Vector3;
namespace gl = xodk::graphics::gl;

constexpr float TURN = 2.0f * std::numbers::pi_v<float>;
// The reflection's texture: power-of-two sides, so the offset read's units are the texture's (0 to 1 across).
constexpr int REFLECTION_WIDTH = 512;
constexpr int REFLECTION_HEIGHT = 256;
// How far the ripples move the reflection's read, in the texture's 0-1 units for an offset of 1.
constexpr float RIPPLE_STRENGTH = 0.03f;
constexpr Vector3 SUN = {-0.5f, 0.45f, -0.75f};

// --- The scene

// A box from low to high, each face with its normal, anticlockwise from outside.
void AddBox(Vector3 low, Vector3 high)
{
    const float x[2] = {low.x, high.x};
    const float y[2] = {low.y, high.y};
    const float z[2] = {low.z, high.z};
    // Per face: its normal axis and side, then its corners as (x, y, z) indices.
    const int faces[6][4][3] = {{{1, 0, 0}, {1, 1, 0}, {1, 1, 1}, {1, 0, 1}}, {{0, 0, 1}, {0, 1, 1}, {0, 1, 0}, {0, 0, 0}},
                                {{0, 1, 1}, {1, 1, 1}, {1, 1, 0}, {0, 1, 0}}, {{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}},
                                {{0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}}, {{1, 0, 0}, {0, 0, 0}, {0, 1, 0}, {1, 1, 0}}};
    const float normals[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    glBegin(GL_QUADS);
    for (int face = 0; face < 6; face++) {
        glNormal3fv(normals[face]);
        for (const auto &corner : faces[face])
            glVertex3f(x[corner[0]], y[corner[1]], z[corner[2]]);
    }
    glEnd();
}

// Pillars in a ring, of different heights and colours, standing in the water from below it.
GLuint MakePillars()
{
    GLuint list = glGenLists(1);
    glNewList(list, GL_COMPILE);
    for (int pillar = 0; pillar < 9; pillar++) {
        float angle = TURN * static_cast<float>(pillar) / 9.0f;
        float height = 1.5f + 1.2f * static_cast<float>((pillar * 5) % 4);
        Vector3 centre{5.5f * std::cos(angle), 0.0f, 5.5f * std::sin(angle)};
        glColor3f(0.55f + 0.4f * std::cos(angle), 0.5f + 0.3f * std::sin(angle * 2.0f), 0.6f - 0.3f * std::cos(angle));
        AddBox(centre + Vector3{-0.45f, -2.0f, -0.45f}, centre + Vector3{0.45f, height, 0.45f});
    }
    glEndList();
    return list;
}

// The sky around the origin: deep water's colour below the horizon, a warm haze at it, blue above, brighter towards
// the sun, in vertex colours.
GLuint MakeSky()
{
    constexpr int SEGMENTS = 32;
    constexpr float RADIUS = 90.0f;
    const float elevations[] = {-0.4f, -0.02f, 0.05f, 0.15f, 0.35f, 0.7f, 1.2f, 1.5707f};
    Vector3 sun = xodk::math::Normalize(SUN);
    GLuint list = glGenLists(1);
    glNewList(list, GL_COMPILE);
    for (size_t ring = 0; ring + 1 < std::size(elevations); ring++) {
        glBegin(GL_TRIANGLE_STRIP);
        for (int segment = 0; segment <= SEGMENTS; segment++) {
            float around = -TURN * static_cast<float>(segment) / SEGMENTS;
            for (float elevation : {elevations[ring], elevations[ring + 1]}) {
                Vector3 direction{std::cos(elevation) * std::cos(around), std::sin(elevation), std::cos(elevation) * std::sin(around)};
                float up = std::clamp(direction.y * 2.5f, 0.0f, 1.0f);
                float glow = std::pow(std::max(xodk::math::Dot(direction, sun), 0.0f), 8.0f);
                Vector3 colour = direction.y < 0.0f ? Vector3{0.05f, 0.12f, 0.16f} : Vector3{0.95f, 0.7f, 0.5f} * (1.0f - up) + Vector3{0.2f, 0.35f, 0.7f} * up;
                colour = colour + glow * Vector3{0.6f, 0.45f, 0.25f};
                glColor3f(std::min(colour.x, 1.0f), std::min(colour.y, 1.0f), std::min(colour.z, 1.0f));
                glVertex3f(direction.x * RADIUS, direction.y * RADIUS, direction.z * RADIUS);
            }
        }
        glEnd();
    }
    glEndList();
    return list;
}

// Draws the sky around eye and the pillars and the turning cube, under view (the camera's matrix, or the camera's
// with the mirror). The sun's direction is set under view, so a mirrored view lights from the mirrored sun.
void DrawScene(const Matrix4 &view, Vector3 eye, GLuint sky, GLuint pillars, float time)
{
    glLoadMatrixf(view.Data());
    glDisable(GL_LIGHTING);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glPushMatrix();
    glTranslatef(eye.x, 0.0f, eye.z);
    glCallList(sky);
    glPopMatrix();
    glEnable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    const GLfloat sun[4] = {SUN.x, SUN.y, SUN.z, 0.0f};
    glLightfv(GL_LIGHT0, GL_POSITION, sun);
    glEnable(GL_LIGHTING);
    glCallList(pillars);
    glTranslatef(0.0f, 1.6f + 0.3f * std::sin(time), 0.0f);
    glRotatef(time * 40.0f, 0.3f, 1.0f, 0.2f);
    glColor3f(0.95f, 0.8f, 0.3f);
    AddBox(Vector3{-0.7f, -0.7f, -0.7f}, Vector3{0.7f, 0.7f, 0.7f});
    glDisable(GL_LIGHTING);
}

// --- The water

// A grid over the lake, finest near the middle (a coordinate is 60 u |u|), so its per-vertex screen places stay close
// to the per-pixel ones the offset read would need.
GLuint MakeWaterGrid()
{
    constexpr int CELLS = 96;
    auto coordinate = [](int step) {
        float u = 2.0f * static_cast<float>(step) / CELLS - 1.0f;
        return 60.0f * u * std::fabs(u);
    };
    GLuint list = glGenLists(1);
    glNewList(list, GL_COMPILE);
    for (int row = 0; row < CELLS; row++) {
        glBegin(GL_TRIANGLE_STRIP);
        for (int column = 0; column <= CELLS; column++) {
            glVertex3f(coordinate(column), 0.0f, coordinate(row));
            glVertex3f(coordinate(column), 0.0f, coordinate(row + 1));
        }
        glEnd();
    }
    glEndList();
    return list;
}

// The ripples' slopes as signed (ds, dt) offsets, from waves that repeat across the texture's edges.
GLuint MakeRipples()
{
    constexpr int SIZE = 64;
    auto height = [](float u, float v) {
        return std::sin(TURN * (u * 3.0f + v)) + 0.5f * std::sin(TURN * (v * 4.0f - u * 2.0f)) + 0.3f * std::sin(TURN * (u * 7.0f + v * 5.0f));
    };
    std::vector<int8_t> offsets(SIZE * SIZE * 2);
    constexpr float STEP = 1.0f / SIZE;
    for (int y = 0; y < SIZE; y++) {
        for (int x = 0; x < SIZE; x++) {
            float u = static_cast<float>(x) * STEP;
            float v = static_cast<float>(y) * STEP;
            size_t index = static_cast<size_t>(y * SIZE + x) * 2;
            offsets[index] = static_cast<int8_t>(std::lround(std::clamp((height(u + STEP, v) - height(u - STEP, v)) * 2.0f, -1.0f, 1.0f) * 127.0f));
            offsets[index + 1] = static_cast<int8_t>(std::lround(std::clamp((height(u, v + STEP) - height(u, v - STEP)) * 2.0f, -1.0f, 1.0f) * 127.0f));
        }
    }
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    // Mipmapped: far away the offsets average out, and the distant water lies calm instead of shimmering.
    glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DSDT8_NV, SIZE, SIZE, 0, GL_DSDT_NV, GL_BYTE, offsets.data());
    return texture;
}

// env[0] the eye's position; env[1] the ripples' scroll (s, t) and scale (z). Texture coordinate 1 is the screen
// place, 0 to 1 across and up; the primary alpha the Fresnel term 0.3 + 0.7 (1 - N.V)^4 (N is up).
constexpr const char *WATER_PROGRAM = R"(!!ARBvp1.0
PARAM mvp[4] = { state.matrix.mvp };
PARAM eyePosition = program.env[0];
PARAM ripple = program.env[1];
PARAM constants = { 0.5, 1.0, 0.0, 0.7 };
PARAM base = { 0.3, 0.0, 0.0, 0.0 };
TEMP clip, view, scalars;
DP4 clip.x, mvp[0], vertex.position;
DP4 clip.y, mvp[1], vertex.position;
DP4 clip.z, mvp[2], vertex.position;
DP4 clip.w, mvp[3], vertex.position;
MOV result.position, clip;
MAD result.texcoord[0].xy, vertex.position.xzzz, ripple.z, ripple;
MOV result.texcoord[0].zw, constants.zzzy;
RCP scalars.w, clip.w;
MUL scalars.xy, clip, scalars.w;
MAD result.texcoord[1].xy, scalars, constants.x, constants.x;
MOV result.texcoord[1].zw, constants.zzzy;
SUB view, eyePosition, vertex.position;
DP3 scalars.x, view, view;
RSQ scalars.x, scalars.x;
MAD scalars.y, -view.y, scalars.x, constants.y;
MUL scalars.y, scalars.y, scalars.y;
MUL scalars.y, scalars.y, scalars.y;
MAD result.color.primary.w, scalars.y, constants.w, base.x;
MOV result.color.primary.xyz, constants.y;
END
)";

// Draws the lake: the texture shader reads the reflection on unit 1 moved by unit 0's offsets; units 2 and 3 do
// nothing. Unit 0 must stay enabled with its offsets bound: the NV2A runs a stage only while it is enabled.
void DrawWater(GLuint program, GLuint grid, GLuint ripples, GLuint reflection, Vector3 eye, float time)
{
    const GLenum operations[4] = {GL_TEXTURE_2D, GL_OFFSET_TEXTURE_2D_NV, GL_NONE, GL_NONE};
    const GLuint textures[2] = {ripples, reflection};
    for (int unit = 0; unit < 4; unit++) {
        glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + unit));
        if (unit < 2) {
            glBindTexture(GL_TEXTURE_2D, textures[unit]);
            glEnable(GL_TEXTURE_2D);
        }
        glTexEnvi(GL_TEXTURE_SHADER_NV, GL_SHADER_OPERATION_NV, operations[unit]);
    }
    glActiveTexture(GL_TEXTURE1);
    glTexEnvi(GL_TEXTURE_SHADER_NV, GL_PREVIOUS_TEXTURE_INPUT_NV, GL_TEXTURE0_ARB);
    const GLfloat offsetMatrix[4] = {RIPPLE_STRENGTH, 0.0f, 0.0f, RIPPLE_STRENGTH};
    glTexEnvfv(GL_TEXTURE_SHADER_NV, GL_OFFSET_TEXTURE_MATRIX_NV, offsetMatrix);
    glActiveTexture(GL_TEXTURE0);
    glEnable(GL_TEXTURE_SHADER_NV);

    // Spare 0 = the reflection x a blue-green tint; the final combiner: Fresnel x spare 0 + (1 - Fresnel) x deep water.
    static const GLfloat TINT[4] = {0.8f, 0.92f, 0.95f, 1.0f};
    static const GLfloat DEEP[4] = {0.03f, 0.1f, 0.13f, 1.0f};
    glCombinerParameterfvNV(GL_CONSTANT_COLOR0_NV, TINT);
    glCombinerParameterfvNV(GL_CONSTANT_COLOR1_NV, DEEP);
    glCombinerParameteriNV(GL_NUM_GENERAL_COMBINERS_NV, 1);
    glCombinerInputNV(GL_COMBINER0_NV, GL_RGB, GL_VARIABLE_A_NV, GL_TEXTURE1_ARB, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glCombinerInputNV(GL_COMBINER0_NV, GL_RGB, GL_VARIABLE_B_NV, GL_CONSTANT_COLOR0_NV, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glCombinerOutputNV(GL_COMBINER0_NV, GL_RGB, GL_SPARE0_NV, GL_DISCARD_NV, GL_DISCARD_NV, GL_NONE, GL_NONE, GL_FALSE, GL_FALSE, GL_FALSE);
    glCombinerOutputNV(GL_COMBINER0_NV, GL_ALPHA, GL_DISCARD_NV, GL_DISCARD_NV, GL_DISCARD_NV, GL_NONE, GL_NONE, GL_FALSE, GL_FALSE, GL_FALSE);
    glFinalCombinerInputNV(GL_VARIABLE_A_NV, GL_PRIMARY_COLOR_NV, GL_UNSIGNED_IDENTITY_NV, GL_ALPHA);
    glFinalCombinerInputNV(GL_VARIABLE_B_NV, GL_SPARE0_NV, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glFinalCombinerInputNV(GL_VARIABLE_C_NV, GL_CONSTANT_COLOR1_NV, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glFinalCombinerInputNV(GL_VARIABLE_D_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glFinalCombinerInputNV(GL_VARIABLE_G_NV, GL_ZERO, GL_UNSIGNED_INVERT_NV, GL_ALPHA);
    glEnable(GL_REGISTER_COMBINERS_NV);

    glBindProgramARB(GL_VERTEX_PROGRAM_ARB, program);
    glProgramEnvParameter4fARB(GL_VERTEX_PROGRAM_ARB, 0, eye.x, eye.y, eye.z, 1.0f);
    glProgramEnvParameter4fARB(GL_VERTEX_PROGRAM_ARB, 1, time * 0.03f, time * 0.02f, 0.12f, 0.0f);
    glEnable(GL_VERTEX_PROGRAM_ARB);
    glCallList(grid);
    glDisable(GL_VERTEX_PROGRAM_ARB);
    glDisable(GL_REGISTER_COMBINERS_NV);
    glDisable(GL_TEXTURE_SHADER_NV);
    for (int unit = 1; unit >= 0; unit--) {
        glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + unit));
        glDisable(GL_TEXTURE_2D);
    }
}

// --- The reflection's target

struct Target {
    GLuint texture = 0;
    GLuint depth = 0;
    GLuint framebuffer = 0;
};

// False when the GL cannot draw into it. Made at start-up: making GPU memory mid-frame stalls.
bool MakeTarget(Target &target)
{
    glGenTextures(1, &target.texture);
    glBindTexture(GL_TEXTURE_2D, target.texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    // BGRA, the GPU's own order: given as RGBA, the first draw into it would convert it on the CPU.
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, REFLECTION_WIDTH, REFLECTION_HEIGHT, 0, GL_BGRA, GL_UNSIGNED_BYTE, nullptr);
    glGenRenderbuffersEXT(1, &target.depth);
    glBindRenderbufferEXT(GL_RENDERBUFFER_EXT, target.depth);
    glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, GL_DEPTH24_STENCIL8_EXT, REFLECTION_WIDTH, REFLECTION_HEIGHT);
    glGenFramebuffersEXT(1, &target.framebuffer);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, target.framebuffer);
    glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_2D, target.texture, 0);
    glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_RENDERBUFFER_EXT, target.depth);
    bool complete = glCheckFramebufferStatusEXT(GL_FRAMEBUFFER_EXT) == GL_FRAMEBUFFER_COMPLETE_EXT;
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
    return complete;
}

// Draws the scene mirrored in the water's plane into target.
void DrawReflection(const Target &target, const Matrix4 &view, Vector3 eye, GLuint sky, GLuint pillars, float time)
{
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, target.framebuffer);
    glViewport(0, 0, REFLECTION_WIDTH, REFLECTION_HEIGHT);
    glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    Matrix4 mirrored = view * xodk::math::MakeScaling(Vector3{1.0f, -1.0f, 1.0f});
    glLoadMatrixf(mirrored.Data());
    // Above the water only; glClipPlane takes the plane in the space of the matrix loaded now, the scene's.
    static const GLdouble ABOVE_WATER[4] = {0.0, 1.0, 0.0, 0.0};
    glClipPlane(GL_CLIP_PLANE0, ABOVE_WATER);
    glEnable(GL_CLIP_PLANE0);
    glFrontFace(GL_CW);
    DrawScene(mirrored, eye, sky, pillars, time);
    glFrontFace(GL_CCW);
    glDisable(GL_CLIP_PLANE0);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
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

GLuint LoadProgram()
{
    GLuint program = 0;
    glGenProgramsARB(1, &program);
    glBindProgramARB(GL_VERTEX_PROGRAM_ARB, program);
    glProgramStringARB(GL_VERTEX_PROGRAM_ARB, GL_PROGRAM_FORMAT_ASCII_ARB, static_cast<GLsizei>(std::strlen(WATER_PROGRAM)), WATER_PROGRAM);
    GLint errorPosition = -1;
    glGetIntegerv(GL_PROGRAM_ERROR_POSITION_ARB, &errorPosition);
    if (errorPosition != -1)
        std::printf("gl_water: %s\n", reinterpret_cast<const char *>(glGetString(GL_PROGRAM_ERROR_STRING_ARB)));
    return program;
}

}  // namespace

int main()
{
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        std::printf("gl_water: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    // 16-bit colour (dithered) with 24-bit depth and stencil, which Z-cull works on (16-bit depth turns it off).
    const SDL_GLAttr attributes[6] = {SDL_GL_RED_SIZE, SDL_GL_GREEN_SIZE, SDL_GL_BLUE_SIZE, SDL_GL_ALPHA_SIZE, SDL_GL_DEPTH_SIZE, SDL_GL_STENCIL_SIZE};
    const int bits[6] = {5, 6, 5, 0, 24, 8};
    for (int attribute = 0; attribute < 6; attribute++)
        SDL_GL_SetAttribute(attributes[attribute], bits[attribute]);
    SDL_Point size = PickVideoSize();
    SDL_Window *window = SDL_CreateWindow("GL Water", size.x, size.y, SDL_WINDOW_OPENGL);
    SDL_GLContext context = window != nullptr ? SDL_GL_CreateContext(window) : nullptr;
    Target reflection;
    if (context == nullptr || !MakeTarget(reflection)) {
        std::printf("gl_water: no window, context or reflection target: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetSwapInterval(1);
    GLuint sky = MakeSky();
    GLuint pillars = MakePillars();
    GLuint grid = MakeWaterGrid();
    GLuint ripples = MakeRipples();
    GLuint program = LoadProgram();
    gl::FrameStatistics *statistics = gl::CreateFrameStatistics({.reportSeconds = 1.0f, .name = "gl_water"});
    const GLfloat sunlight[4] = {1.0f, 0.9f, 0.75f, 1.0f};
    const GLfloat ambient[4] = {0.3f, 0.32f, 0.4f, 1.0f};
    glLightfv(GL_LIGHT0, GL_DIFFUSE, sunlight);
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, ambient);
    glEnable(GL_LIGHT0);
    glEnable(GL_COLOR_MATERIAL);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glMatrixMode(GL_PROJECTION);
    double aspect = static_cast<double>(size.x) / size.y;
    glFrustum(-0.5 * aspect, 0.5 * aspect, -0.5, 0.5, 1.0, 200.0);
    glMatrixMode(GL_MODELVIEW);

    Uint64 start = SDL_GetTicksNS();
    bool running = true;
    while (running) {
        gl::BeginFrame(statistics);
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_GAMEPAD_ADDED)
                SDL_OpenGamepad(event.gdevice.which);
            if (IsQuit(event))
                running = false;
        }
        float time = static_cast<float>(SDL_GetTicksNS() - start) / 1e9f;
        float orbit = time * 0.15f;
        Vector3 eye{9.5f * std::cos(orbit), 2.2f, 9.5f * std::sin(orbit)};
        Matrix4 view = xodk::math::MakeLookAt(eye, Vector3{0.0f, 1.2f, 0.0f}, Vector3{0.0f, 1.0f, 0.0f});

        gl::BeginPass(statistics, "reflection");
        DrawReflection(reflection, view, eye, sky, pillars, time);
        gl::EndPass(statistics);
        glViewport(0, 0, size.x, size.y);
        glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        gl::BeginPass(statistics, "scene");
        DrawScene(view, eye, sky, pillars, time);
        gl::EndPass(statistics);
        gl::BeginPass(statistics, "water");
        glLoadMatrixf(view.Data());
        DrawWater(program, grid, ripples, reflection.texture, eye, time);
        gl::EndPass(statistics);
        if (gl::EndFrame(statistics)) {
            GLenum error = glGetError();
            if (error != GL_NO_ERROR)
                std::printf("gl_water: GL error 0x%04X\n", error);
        }
        SDL_GL_SwapWindow(window);
    }
    gl::DestroyFrameStatistics(statistics);
    glDeleteProgramsARB(1, &program);
    glDeleteTextures(1, &ripples);
    for (GLuint list : {sky, pillars, grid})
        glDeleteLists(list, 1);
    glDeleteFramebuffersEXT(1, &reflection.framebuffer);
    glDeleteRenderbuffersEXT(1, &reflection.depth);
    glDeleteTextures(1, &reflection.texture);
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
