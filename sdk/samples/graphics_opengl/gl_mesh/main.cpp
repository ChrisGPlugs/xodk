// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// GL Mesh: the gpu_mesh sample in OpenGL 1.5. The textured 3D "XODK" of sdk/samples/graphics_gpu/gpu_mesh (its verts.h and texture.h) tumbles
// about its X and Y axes at speeds that drift towards new random targets every three seconds, lit per vertex by one
// white point light (fixed-function lighting with a specular highlight) and textured (GL_MODULATE). Its vertices and
// indices live in buffer objects (glBufferData once, glDrawElements every frame), the texture is a 256 x 256 BGRA image
// with mipmaps (GL_GENERATE_MIPMAP), its texel coordinates scaled to GL's 0 to 1 by the texture matrix. The frame count
// and rate are in the text overlay. For its first ten seconds the logo holds a fixed pose, the gpu_mesh sample's, so that
// captures of the two samples compare; A on a pad (or Space) holds the pose again or lets it go. The depth buffer, depth
// range, culling and lighting state are printed when it starts. BACK on a pad (or Escape) ends the title.

#include <GL/gl.h>
#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <numbers>
#include <xodk.hpp>
#include <random>

using Clock = std::chrono::steady_clock;

namespace {

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;

struct [[gnu::packed]] Vertex {
    float position[3];
    float normal[3];
    float textureCoordinates[2];
};

// The gpu_mesh sample's geometry and texture (verts.h holds two 16-bit indices in each 32-bit word).
#include "../../graphics_gpu/gpu_mesh/texture.h"
#include "../../graphics_gpu/gpu_mesh/verts.h"

constexpr GLsizei INDEX_COUNT = static_cast<GLsizei>(sizeof(indices) / sizeof(indices[0]) * 2);

// The camera, its near and far planes and the light, as the gpu_mesh sample has them.
constexpr GLfloat CAMERA_Z = 165.0f;
constexpr GLdouble NEAR_PLANE = 1.0;
constexpr GLdouble FAR_PLANE = 10000.0;
constexpr GLfloat LIGHT_POSITION[4] = {60.0f, 120.0f, 200.0f, 1.0f};
constexpr float AMBIENT_LIGHT = 0.4f;

// The mesh's buffers and texture.
GLuint vertexBuffer = 0;
GLuint indexBuffer = 0;
GLuint texture = 0;

void UploadMesh()
{
    glGenBuffers(1, &vertexBuffer);
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
    glGenBuffers(1, &indexBuffer);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices, GL_STATIC_DRAW);

    // texture.h's bytes are blue, green, red, alpha.
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(texture_width), static_cast<GLsizei>(texture_height), 0, GL_BGRA,
                 GL_UNSIGNED_BYTE, texture_rgba);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glEnable(GL_TEXTURE_2D);
    // The mesh's texture coordinates are in texels.
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    glScalef(1.0f / static_cast<float>(texture_width), 1.0f / static_cast<float>(texture_height), 1.0f);
    glMatrixMode(GL_MODELVIEW);
}

// The arrays point into the vertex buffer (offsets of Vertex), the indices come from the index buffer.
void UseMeshArrays()
{
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glVertexPointer(3, GL_FLOAT, sizeof(Vertex), reinterpret_cast<const void *>(offsetof(Vertex, position)));
    glNormalPointer(GL_FLOAT, sizeof(Vertex), reinterpret_cast<const void *>(offsetof(Vertex, normal)));
    glTexCoordPointer(2, GL_FLOAT, sizeof(Vertex), reinterpret_cast<const void *>(offsetof(Vertex, textureCoordinates)));
}

// One white point light with a specular highlight (power 64), and a little ambient light.
void SetUpLighting()
{
    const GLfloat white[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    const GLfloat black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    const GLfloat ambient[4] = {AMBIENT_LIGHT, AMBIENT_LIGHT, AMBIENT_LIGHT, 1.0f};
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, ambient);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, white);
    glLightfv(GL_LIGHT0, GL_SPECULAR, white);
    glLightfv(GL_LIGHT0, GL_AMBIENT, black);
    glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT, white);
    glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE, white);
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, white);
    glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 64.0f);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glEnable(GL_NORMALIZE);
    glEnable(GL_DEPTH_TEST);
}

// The pose (rotations about X and Y, in radians) the logo holds for the first seconds, as the gpu_mesh sample's does.
constexpr float FIXED_POSE[2] = {0.35f, 0.6f};
constexpr auto POSE_HOLD = std::chrono::seconds(10);

// Prints what a capture on a console is compared by: the depth and stencil buffer, the depth test and range, the near
// and far planes, culling and lighting.
void PrintDrawingState()
{
    GLint depthBits = 0;
    GLint stencilBits = 0;
    GLint depthFunction = 0;
    GLint cullMode = 0;
    GLint frontFace = 0;
    GLfloat depthRange[2] = {};
    glGetIntegerv(GL_DEPTH_BITS, &depthBits);
    glGetIntegerv(GL_STENCIL_BITS, &stencilBits);
    glGetIntegerv(GL_DEPTH_FUNC, &depthFunction);
    glGetIntegerv(GL_CULL_FACE_MODE, &cullMode);
    glGetIntegerv(GL_FRONT_FACE, &frontFace);
    glGetFloatv(GL_DEPTH_RANGE, depthRange);
    std::printf("gl_mesh: depth %d bits, stencil %d bits, depth test %s (function 0x%04X), depth range %.2f to %.2f, near %.1f, far %.1f\n", depthBits,
                stencilBits, glIsEnabled(GL_DEPTH_TEST) ? "on" : "off", depthFunction, static_cast<double>(depthRange[0]),
                static_cast<double>(depthRange[1]), NEAR_PLANE, FAR_PLANE);
    std::printf("gl_mesh: culling %s (mode 0x%04X, front face 0x%04X), lighting %s, normalize %s, texture %s, GL error 0x%04X\n",
                glIsEnabled(GL_CULL_FACE) ? "on" : "off", cullMode, frontFace, glIsEnabled(GL_LIGHTING) ? "on" : "off",
                glIsEnabled(GL_NORMALIZE) ? "on" : "off", glIsEnabled(GL_TEXTURE_2D) ? "on" : "off", glGetError());
}

std::minstd_rand randomNumbers(static_cast<std::minstd_rand::result_type>(Clock::now().time_since_epoch().count()));

// A random spin speed in radians a second, 0.3 to 1.2 either way.
float RandomSpinSpeed()
{
    float speed = std::uniform_real_distribution<float>(0.3f, 1.2f)(randomNumbers);
    return std::bernoulli_distribution(0.5)(randomNumbers) ? speed : -speed;
}

float SecondsBetween(Clock::time_point earlier, Clock::time_point later)
{
    return std::chrono::duration<float>(later - earlier).count();
}

// A on a pad or Space: hold the fixed pose, or let it go.
bool IsPoseToggle(const SDL_Event &event)
{
    if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH)
        return true;
    return event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_SPACE;
}

bool IsQuit(const SDL_Event &event)
{
    if (event.type == SDL_EVENT_QUIT)
        return true;
    if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_BACK)
        return true;
    return event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE;
}

// The frame count and rate (and whether the pose is held), drawn over the frame with the GPU's text overlay.
void DrawOverlay(int framesTotal, int framesPerSecond, bool poseHeld)
{
    xodk::graphics::gpu::ClearOverlay();
    xodk::graphics::gpu::PrintOverlay("GL Mesh Demo\n");
    xodk::graphics::gpu::PrintOverlay("Frames: %d\n", framesTotal);
    if (framesPerSecond > 0)
        xodk::graphics::gpu::PrintOverlay("FPS: %d\n", framesPerSecond);
    if (poseHeld)
        xodk::graphics::gpu::PrintOverlay("Fixed pose");
    xodk::graphics::gpu::DrawOverlay();
    // The overlay draws with its own methods: GL sends its state again before its next draw.
    xodk::graphics::gpu::InvalidateState();
}

}  // namespace

int main()
{
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        std::printf("gl_mesh: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window *window = SDL_CreateWindow("GL Mesh", WIDTH, HEIGHT, SDL_WINDOW_OPENGL);
    SDL_GLContext context = window != nullptr ? SDL_GL_CreateContext(window) : nullptr;
    if (context == nullptr) {
        std::printf("gl_mesh: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetSwapInterval(1);
    UploadMesh();
    UseMeshArrays();
    SetUpLighting();
    glClearColor(48.0f / 255.0f, 56.0f / 255.0f, 72.0f / 255.0f, 1.0f);

    // The camera looks down -Z from (0, 0, 165), as the gpu_mesh sample's does.
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    double aspect = static_cast<double>(WIDTH) / HEIGHT;
    glFrustum(-aspect, aspect, -1.0, 1.0, NEAR_PLANE, FAR_PLANE);
    glMatrixMode(GL_MODELVIEW);
    PrintDrawingState();

    Clock::time_point now = Clock::now();
    Clock::time_point previousFrame = now;
    Clock::time_point lastSpinChange = now;
    Clock::time_point lastSecond = now;
    float spinSpeed[2] = {RandomSpinSpeed(), RandomSpinSpeed()};
    float spinTarget[2] = {spinSpeed[0], spinSpeed[1]};
    float angle[2] = {FIXED_POSE[0], FIXED_POSE[1]};
    bool poseHeld = true;
    Clock::time_point poseRelease = now + POSE_HOLD;
    int framesThisSecond = 0;
    int framesTotal = 0;
    int framesPerSecond = 0;
    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_GAMEPAD_ADDED)
                SDL_OpenGamepad(event.gdevice.which);
            if (IsPoseToggle(event)) {
                poseHeld = !poseHeld;
                poseRelease = {};
            }
            if (IsQuit(event))
                running = false;
        }
        if (poseRelease != Clock::time_point{} && now > poseRelease) {
            poseHeld = false;
            poseRelease = {};
        }
        // The spin speeds ease towards new random targets every three seconds.
        float elapsed = SecondsBetween(previousFrame, now);
        previousFrame = now;
        if (now - lastSpinChange > std::chrono::seconds(3)) {
            spinTarget[0] = RandomSpinSpeed();
            spinTarget[1] = RandomSpinSpeed();
            lastSpinChange = now;
        }
        for (int axis = 0; axis < 2; axis++) {
            spinSpeed[axis] += (spinTarget[axis] - spinSpeed[axis]) * std::min(elapsed * 0.8f, 1.0f);
            if (poseHeld)
                angle[axis] = FIXED_POSE[axis];
            else
                angle[axis] = std::fmod(angle[axis] + spinSpeed[axis] * elapsed, 2.0f * std::numbers::pi_v<float>);
        }

        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glLoadIdentity();
        glTranslatef(0.0f, 0.0f, -CAMERA_Z);
        // The light is given in world space, after the camera.
        glLightfv(GL_LIGHT0, GL_POSITION, LIGHT_POSITION);
        constexpr float DEGREES = 180.0f / std::numbers::pi_v<float>;
        glRotatef(angle[0] * DEGREES, 1.0f, 0.0f, 0.0f);
        glRotatef(angle[1] * DEGREES, 0.0f, 1.0f, 0.0f);
        glDrawElements(GL_TRIANGLES, INDEX_COUNT, GL_UNSIGNED_SHORT, nullptr);
        DrawOverlay(framesTotal, framesPerSecond, poseHeld);
        SDL_GL_SwapWindow(window);

        framesThisSecond++;
        framesTotal++;
        now = Clock::now();
        if (now - lastSecond > std::chrono::seconds(1)) {
            framesPerSecond = framesThisSecond;
            std::printf("gl_mesh: %d frames a second, GL error 0x%04X\n", framesPerSecond, glGetError());
            framesThisSecond = 0;
            lastSecond = now;
        }
    }
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
