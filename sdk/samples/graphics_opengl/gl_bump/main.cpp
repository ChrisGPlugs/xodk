// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// GL Bump: dot3 bump mapping with NV_register_combiners. A cube of bumpy tiles turns under a white light that circles
// it. Every pixel is lit by its own normal: texture unit 0 holds a normal map (each texel a direction, x, y and z in
// red, green and blue, 0 to 1 for -1 to 1), unit 1 the tiles' colours. The light's direction goes in as the vertex
// colour, turned into each face's own frame (tangent, bitangent, normal) on the CPU, so the register combiners compare
// it with the normal map's directions:
//   general combiner 0: spare 0 = expand(normal map) . expand(light)     (the diffuse term, a dot product)
//   general combiner 1: spare 0 = spare 0 x tiles + ambient x tiles       (lit colour plus a little ambient light)
// The final combiner keeps its initial set-up, which passes spare 0 on. BACK on a pad (or Escape) ends the title; the
// frame rate goes to the debug output once a second.

#include <GL/gl.h>
#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <xodk.hpp>
#include <vector>

namespace {

using xodk::math::Quaternion;
using xodk::math::Vector3;

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;

// --- Textures

constexpr int TEXTURE_SIZE = 128;
constexpr int TILE_SIZE = 32;  // four tiles across a face

// A texture of TEXTURE_SIZE x TEXTURE_SIZE RGBA texels from texel(x, y, rgb), repeating, mipmapped.
template <typename Texel>
GLuint MakeTexture(Texel texel)
{
    std::vector<GLubyte> image(TEXTURE_SIZE * TEXTURE_SIZE * 4);
    for (int y = 0; y < TEXTURE_SIZE; y++) {
        for (int x = 0; x < TEXTURE_SIZE; x++) {
            GLubyte *to = &image[static_cast<size_t>(y * TEXTURE_SIZE + x) * 4];
            texel(x, y, to);
            to[3] = 255;
        }
    }
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, TEXTURE_SIZE, TEXTURE_SIZE, 0, GL_RGBA, GL_UNSIGNED_BYTE, image.data());
    return texture;
}

// A direction of -1 to 1 as a colour of 0 to 255.
GLubyte EncodeComponent(float value)
{
    return static_cast<GLubyte>(std::lround((value * 0.5f + 0.5f) * 255.0f));
}

// Each tile a rounded cushion: flat in its middle, its edges sloping down to a groove.
GLuint MakeNormalMap()
{
    return MakeTexture([](int x, int y, GLubyte *rgb) {
        // -1 to 1 across the tile.
        float u = (static_cast<float>(x % TILE_SIZE) + 0.5f) / (TILE_SIZE / 2.0f) - 1.0f;
        float v = (static_cast<float>(y % TILE_SIZE) + 0.5f) / (TILE_SIZE / 2.0f) - 1.0f;
        // The slope grows towards the edges (u^5 and v^5 keep the middle flat).
        Vector3 normal = xodk::math::Normalize(Vector3{-1.5f * std::pow(u, 5.0f), -1.5f * std::pow(v, 5.0f), 1.0f});
        rgb[0] = EncodeComponent(normal.x);
        rgb[1] = EncodeComponent(normal.y);
        rgb[2] = EncodeComponent(normal.z);
    });
}

// Terracotta tiles of slightly different shades, with dark grooves.
GLuint MakeTiles()
{
    return MakeTexture([](int x, int y, GLubyte *rgb) {
        int tile = (x / TILE_SIZE) * 5 + (y / TILE_SIZE) * 3;
        float shade = 0.8f + 0.05f * static_cast<float>(tile % 5);
        bool groove = x % TILE_SIZE == 0 || y % TILE_SIZE == 0;
        float light = groove ? 0.3f : shade;
        rgb[0] = static_cast<GLubyte>(200.0f * light);
        rgb[1] = static_cast<GLubyte>(110.0f * light);
        rgb[2] = static_cast<GLubyte>(70.0f * light);
    });
}

// --- The register combiners

void SetUpCombiners()
{
    static const GLfloat AMBIENT[4] = {0.2f, 0.2f, 0.25f, 1.0f};
    glCombinerParameterfvNV(GL_CONSTANT_COLOR0_NV, AMBIENT);
    glCombinerParameteriNV(GL_NUM_GENERAL_COMBINERS_NV, 2);
    // Combiner 0: AB = expand(texture 0) . expand(primary colour) into spare 0.
    glCombinerInputNV(GL_COMBINER0_NV, GL_RGB, GL_VARIABLE_A_NV, GL_TEXTURE0_ARB, GL_EXPAND_NORMAL_NV, GL_RGB);
    glCombinerInputNV(GL_COMBINER0_NV, GL_RGB, GL_VARIABLE_B_NV, GL_PRIMARY_COLOR_NV, GL_EXPAND_NORMAL_NV, GL_RGB);
    glCombinerOutputNV(GL_COMBINER0_NV, GL_RGB, GL_SPARE0_NV, GL_DISCARD_NV, GL_DISCARD_NV, GL_NONE, GL_NONE, GL_TRUE, GL_FALSE, GL_FALSE);
    // Combiner 1: A x B + C x D = spare 0 x tiles + ambient x tiles.
    glCombinerInputNV(GL_COMBINER1_NV, GL_RGB, GL_VARIABLE_A_NV, GL_SPARE0_NV, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glCombinerInputNV(GL_COMBINER1_NV, GL_RGB, GL_VARIABLE_B_NV, GL_TEXTURE1_ARB, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glCombinerInputNV(GL_COMBINER1_NV, GL_RGB, GL_VARIABLE_C_NV, GL_CONSTANT_COLOR0_NV, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glCombinerInputNV(GL_COMBINER1_NV, GL_RGB, GL_VARIABLE_D_NV, GL_TEXTURE1_ARB, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glCombinerOutputNV(GL_COMBINER1_NV, GL_RGB, GL_DISCARD_NV, GL_DISCARD_NV, GL_SPARE0_NV, GL_NONE, GL_NONE, GL_FALSE, GL_FALSE, GL_FALSE);
    glEnable(GL_REGISTER_COMBINERS_NV);
}

// --- The cube

// A face: its normal, and the directions its texture's s (tangent) and t (bitangent) run in.
struct Face {
    Vector3 normal;
    Vector3 tangent;
    Vector3 bitangent;
};

constexpr Face FACES[6] = {
    {{0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},    {{0.0f, 0.0f, -1.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},
    {{1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f}},   {{-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}},
    {{0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}},   {{0.0f, -1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}},
};

// Draws the cube turned by rotation, lit from the world-space direction light: per face, the light's direction in the
// face's frame is the vertex colour.
void DrawCube(Quaternion rotation, Vector3 light)
{
    Vector3 objectLight = xodk::math::Rotate(xodk::math::Invert(rotation), light);
    glPushMatrix();
    glMultMatrixf(xodk::math::MakeRotation(rotation).Data());
    glBegin(GL_QUADS);
    for (const Face &face : FACES) {
        Vector3 local{xodk::math::Dot(objectLight, face.tangent), xodk::math::Dot(objectLight, face.bitangent), xodk::math::Dot(objectLight, face.normal)};
        glColor3f(local.x * 0.5f + 0.5f, local.y * 0.5f + 0.5f, local.z * 0.5f + 0.5f);
        constexpr float CORNERS[4][2] = {{-1.0f, -1.0f}, {1.0f, -1.0f}, {1.0f, 1.0f}, {-1.0f, 1.0f}};
        for (const auto &corner : CORNERS) {
            Vector3 position = face.normal + corner[0] * face.tangent + corner[1] * face.bitangent;
            float s = corner[0] * 0.5f + 0.5f;
            float t = corner[1] * 0.5f + 0.5f;
            glMultiTexCoord2f(GL_TEXTURE0, s, t);
            glMultiTexCoord2f(GL_TEXTURE1, s, t);
            glVertex3f(position.x, position.y, position.z);
        }
    }
    glEnd();
    glPopMatrix();
}

// --- The frame

void SetUpCamera()
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    double aspect = static_cast<double>(WIDTH) / HEIGHT;
    glFrustum(-0.5 * aspect, 0.5 * aspect, -0.5, 0.5, 1.0, 20.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslatef(0.0f, 0.0f, -5.0f);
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
        std::printf("gl_bump: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window *window = SDL_CreateWindow("GL Bump", WIDTH, HEIGHT, SDL_WINDOW_OPENGL);
    SDL_GLContext context = window != nullptr ? SDL_GL_CreateContext(window) : nullptr;
    if (context == nullptr) {
        std::printf("gl_bump: %s\n", SDL_GetError());
        return 1;
    }
    const char *extensions = reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS));
    if (extensions == nullptr || !SDL_strstr(extensions, "GL_NV_register_combiners")) {
        std::printf("gl_bump: no GL_NV_register_combiners\n");
        return 1;
    }
    SDL_GL_SetSwapInterval(1);
    glActiveTexture(GL_TEXTURE0);
    GLuint normalMap = MakeNormalMap();
    glEnable(GL_TEXTURE_2D);
    glActiveTexture(GL_TEXTURE1);
    GLuint tiles = MakeTiles();
    glEnable(GL_TEXTURE_2D);
    SetUpCombiners();
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glClearColor(0.05f, 0.05f, 0.08f, 1.0f);
    SetUpCamera();

    bool running = true;
    Uint64 start = SDL_GetTicks();
    Uint64 secondStart = start;
    int framesThisSecond = 0;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_GAMEPAD_ADDED)
                SDL_OpenGamepad(event.gdevice.which);
            if (IsQuit(event))
                running = false;
        }
        float time = static_cast<float>(SDL_GetTicks() - start) / 1000.0f;
        Quaternion spin = xodk::math::MakeQuaternion(Vector3{0.0f, 1.0f, 0.0f}, time * 0.5f);
        Quaternion tilt = xodk::math::MakeQuaternion(Vector3{1.0f, 0.0f, 0.0f}, 0.4f + 0.3f * std::sin(time * 0.3f));
        // The light circles the cube in front of it, a little above.
        Vector3 light = xodk::math::Normalize(Vector3{std::cos(time * 1.1f), 0.5f, std::fabs(std::sin(time * 1.1f)) + 0.3f});
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        DrawCube(tilt * spin, light);
        SDL_GL_SwapWindow(window);

        framesThisSecond++;
        Uint64 now = SDL_GetTicks();
        if (now - secondStart >= 1000) {
            std::printf("gl_bump: %d frames a second, GL error 0x%04X\n", framesThisSecond, glGetError());
            secondStart = now;
            framesThisSecond = 0;
        }
    }
    glDeleteTextures(1, &normalMap);
    glDeleteTextures(1, &tiles);
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
