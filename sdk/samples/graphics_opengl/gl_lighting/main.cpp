// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// GL Lighting: OpenGL 1.5's fixed-function lighting and fog. A torus turns above a floor, lit by two lights: a white
// directional light from the upper left, and an orange point light circling the torus, its brightness falling off
// with distance (glLightf's attenuation). The torus has a white specular highlight added after the diffuse colour
// (GL_SEPARATE_SPECULAR_COLOR); the floor is a grid of small quads, so the point light's pool shows on it (lighting
// is computed at the vertices), and fades into a blue-grey linear fog with distance. The torus comes from client
// arrays of positions and normals (glVertexPointer, glNormalPointer, glDrawArrays), the floor from immediate mode
// (glNormal3f, glVertex3f), the point light's marker is an unlit point (glPointSize). BACK on a pad (or Escape) ends
// the title; the frame rate goes to the debug output once a second.

#include <GL/gl.h>
#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <xodk.hpp>
#include <vector>

namespace {

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;

// --- The torus

constexpr int RING_SEGMENTS = 32;  // around the torus's centre
constexpr int TUBE_SEGMENTS = 16;  // around its tube
constexpr float RING_RADIUS = 1.0f;
constexpr float TUBE_RADIUS = 0.4f;

// Positions and normals of the torus's triangles, three floats each.
std::vector<GLfloat> torusPositions;
std::vector<GLfloat> torusNormals;

// The point and normal at ring angle u and tube angle v.
void AddTorusVertex(float u, float v)
{
    xodk::math::Vector3 centre{RING_RADIUS * std::cos(u), 0.0f, RING_RADIUS * std::sin(u)};
    xodk::math::Vector3 normal{std::cos(v) * std::cos(u), std::sin(v), std::cos(v) * std::sin(u)};
    xodk::math::Vector3 position = centre + TUBE_RADIUS * normal;
    torusPositions.insert(torusPositions.end(), {position.x, position.y, position.z});
    torusNormals.insert(torusNormals.end(), {normal.x, normal.y, normal.z});
}

void BuildTorus()
{
    constexpr float FULL_TURN = 2.0f * std::numbers::pi_v<float>;
    for (int ring = 0; ring < RING_SEGMENTS; ring++) {
        float u0 = FULL_TURN * static_cast<float>(ring) / RING_SEGMENTS;
        float u1 = FULL_TURN * static_cast<float>(ring + 1) / RING_SEGMENTS;
        for (int tube = 0; tube < TUBE_SEGMENTS; tube++) {
            float v0 = FULL_TURN * static_cast<float>(tube) / TUBE_SEGMENTS;
            float v1 = FULL_TURN * static_cast<float>(tube + 1) / TUBE_SEGMENTS;
            // Two counter-clockwise triangles, seen from outside.
            AddTorusVertex(u0, v0);
            AddTorusVertex(u0, v1);
            AddTorusVertex(u1, v1);
            AddTorusVertex(u0, v0);
            AddTorusVertex(u1, v1);
            AddTorusVertex(u1, v0);
        }
    }
}

void DrawTorus(float angle)
{
    static const GLfloat DIFFUSE[4] = {0.2f, 0.45f, 0.9f, 1.0f};
    static const GLfloat AMBIENT[4] = {0.2f, 0.45f, 0.9f, 1.0f};
    static const GLfloat SPECULAR[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE, DIFFUSE);
    glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT, AMBIENT);
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, SPECULAR);
    glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 40.0f);
    glPushMatrix();
    glTranslatef(0.0f, 0.2f, 0.0f);
    glRotatef(angle, 0.3f, 1.0f, 0.2f);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glVertexPointer(3, GL_FLOAT, 0, torusPositions.data());
    glNormalPointer(GL_FLOAT, 0, torusNormals.data());
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(torusPositions.size() / 3));
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glPopMatrix();
}

// --- The floor

constexpr int FLOOR_CELLS = 24;
constexpr float FLOOR_SIZE = 16.0f;
constexpr float FLOOR_HEIGHT = -1.2f;

// A grid of quads facing up: the point light's terms are computed at each vertex.
void DrawFloor()
{
    static const GLfloat DIFFUSE[4] = {0.7f, 0.7f, 0.65f, 1.0f};
    static const GLfloat AMBIENT[4] = {0.3f, 0.3f, 0.3f, 1.0f};
    static const GLfloat NO_SPECULAR[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE, DIFFUSE);
    glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT, AMBIENT);
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, NO_SPECULAR);
    constexpr float CELL = FLOOR_SIZE / FLOOR_CELLS;
    glNormal3f(0.0f, 1.0f, 0.0f);
    glBegin(GL_QUADS);
    for (int row = 0; row < FLOOR_CELLS; row++) {
        float z0 = -FLOOR_SIZE / 2 + CELL * static_cast<float>(row);
        for (int column = 0; column < FLOOR_CELLS; column++) {
            float x0 = -FLOOR_SIZE / 2 + CELL * static_cast<float>(column);
            glVertex3f(x0, FLOOR_HEIGHT, z0);
            glVertex3f(x0, FLOOR_HEIGHT, z0 + CELL);
            glVertex3f(x0 + CELL, FLOOR_HEIGHT, z0 + CELL);
            glVertex3f(x0 + CELL, FLOOR_HEIGHT, z0);
        }
    }
    glEnd();
}

// --- The lights

// Light 0: white, directional from the upper left. Light 1: orange, circling the torus, fading with distance.
void SetUpLights()
{
    static const GLfloat SCENE_AMBIENT[4] = {0.15f, 0.15f, 0.18f, 1.0f};
    static const GLfloat WHITE[4] = {0.8f, 0.8f, 0.8f, 1.0f};
    static const GLfloat ORANGE[4] = {1.0f, 0.55f, 0.15f, 1.0f};
    static const GLfloat BLACK[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, SCENE_AMBIENT);
    glLightModeli(GL_LIGHT_MODEL_COLOR_CONTROL, GL_SEPARATE_SPECULAR_COLOR);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, WHITE);
    glLightfv(GL_LIGHT0, GL_SPECULAR, WHITE);
    glLightfv(GL_LIGHT0, GL_AMBIENT, BLACK);
    glLightfv(GL_LIGHT1, GL_DIFFUSE, ORANGE);
    glLightfv(GL_LIGHT1, GL_SPECULAR, ORANGE);
    glLightfv(GL_LIGHT1, GL_AMBIENT, BLACK);
    glLightf(GL_LIGHT1, GL_CONSTANT_ATTENUATION, 0.3f);
    glLightf(GL_LIGHT1, GL_QUADRATIC_ATTENUATION, 0.15f);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glEnable(GL_LIGHT1);
}

// Positions are given each frame after the camera: glLightfv takes them through the model-view matrix of the moment,
// so they stay put in the scene as the camera moves.
void PlaceLights(const GLfloat orbiting[4])
{
    static const GLfloat UPPER_LEFT[4] = {-0.5f, 1.0f, 0.6f, 0.0f};
    glLightfv(GL_LIGHT0, GL_POSITION, UPPER_LEFT);
    glLightfv(GL_LIGHT1, GL_POSITION, orbiting);
}

// The point light's marker: an unlit, unfogged orange point.
void DrawLightMarker(const GLfloat position[4])
{
    glDisable(GL_LIGHTING);
    glDisable(GL_FOG);
    glPointSize(8.0f);
    glColor3f(1.0f, 0.7f, 0.3f);
    glBegin(GL_POINTS);
    glVertex3f(position[0], position[1], position[2]);
    glEnd();
    glEnable(GL_FOG);
    glEnable(GL_LIGHTING);
}

// --- The frame

void SetUpCamera(float time)
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    double aspect = static_cast<double>(WIDTH) / HEIGHT;
    glFrustum(-0.4 * aspect, 0.4 * aspect, -0.4, 0.4, 1.0, 40.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslatef(0.0f, -0.3f, -5.0f);
    glRotatef(20.0f + 5.0f * std::sin(time * 0.3f), 1.0f, 0.0f, 0.0f);
    glRotatef(time * 6.0f, 0.0f, 1.0f, 0.0f);
}

void SetUpFog()
{
    static const GLfloat FOG_COLOR[4] = {0.25f, 0.3f, 0.4f, 1.0f};
    glFogi(GL_FOG_MODE, GL_LINEAR);
    glFogf(GL_FOG_START, 5.0f);
    glFogf(GL_FOG_END, 14.0f);
    glFogfv(GL_FOG_COLOR, FOG_COLOR);
    glEnable(GL_FOG);
    glClearColor(FOG_COLOR[0], FOG_COLOR[1], FOG_COLOR[2], 1.0f);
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
        std::printf("gl_lighting: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window *window = SDL_CreateWindow("GL Lighting", WIDTH, HEIGHT, SDL_WINDOW_OPENGL);
    SDL_GLContext context = window != nullptr ? SDL_GL_CreateContext(window) : nullptr;
    if (context == nullptr) {
        std::printf("gl_lighting: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetSwapInterval(1);
    BuildTorus();
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    SetUpLights();
    SetUpFog();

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
        GLfloat orbiting[4] = {2.0f * std::cos(time * 1.3f), 0.4f + 0.5f * std::sin(time * 0.7f), 2.0f * std::sin(time * 1.3f), 1.0f};
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        SetUpCamera(time);
        PlaceLights(orbiting);
        DrawFloor();
        DrawTorus(time * 40.0f);
        DrawLightMarker(orbiting);
        SDL_GL_SwapWindow(window);

        framesThisSecond++;
        Uint64 now = SDL_GetTicks();
        if (now - secondStart >= 1000) {
            std::printf("gl_lighting: %d frames a second, GL error 0x%04X\n", framesThisSecond, glGetError());
            secondStart = now;
            framesThisSecond = 0;
        }
    }
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
