// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// GL Shadow: shadow mapping with OpenGL 1.5's framebuffer objects and depth textures (EXT_framebuffer_object,
// ARB_depth_texture, ARB_shadow). A torus and four pillars stand on a floor; a spot-like light circles above them and
// they cast shadows on the floor and on each other. Each frame takes three passes:
//   1. The shadow map: the scene's depth seen from the light, drawn into a 512 x 512 depth texture through a framebuffer
//      object with no colour buffer (glDrawBuffer(GL_NONE)). glPolygonOffset pushes the depths back a little, so a
//      surface does not shadow itself where its depth and the map's are the same ("shadow acne").
//   2. Ambient: the scene from the camera, lit by the ambient light only.
//   3. The light: the scene again with the light's diffuse colour, added (glBlendFunc(GL_ONE, GL_ONE), depth GL_LEQUAL)
//      through the shadow map: texture unit 0 compares each pixel's depth from the light (texture coordinate r, made by
//      eye-linear texture generation and the texture matrix bias x light projection x light view x inverse camera view)
//      with the map's (GL_TEXTURE_COMPARE_MODE GL_COMPARE_R_TO_TEXTURE, GL_LEQUAL): 1 where the light reaches the pixel, 0
//      in shadow, which GL_MODULATE multiplies the light's colour by.
// The matrices come from xodk::math (MakeLookAt, Invert). After the first frames the title checks that a point of the
// floor in the torus's shadow is darker than a lit one and prints "gl_shadow: PASS ..." or "FAIL ..."; then the light
// moves. BACK on a pad (or Escape) ends the title; the frame rate goes to the debug output once a second.

#include <GL/gl.h>
#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <xodk.hpp>
#include <vector>

namespace {

using xodk::math::Matrix4;
using xodk::math::Vector3;
using xodk::math::Vector4;

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;
constexpr int SHADOW_MAP_SIZE = 512;
constexpr double CAMERA_NEAR = 1.0;
constexpr double CAMERA_FAR = 40.0;
constexpr double LIGHT_NEAR = 2.0;
constexpr double LIGHT_FAR = 30.0;

// --- The scene

constexpr int RING_SEGMENTS = 32;
constexpr int TUBE_SEGMENTS = 16;
constexpr float RING_RADIUS = 1.0f;
constexpr float TUBE_RADIUS = 0.35f;
constexpr float FLOOR_HEIGHT = -1.0f;
constexpr float TORUS_HEIGHT = 0.6f;

std::vector<GLfloat> torusPositions;
std::vector<GLfloat> torusNormals;

void AddTorusVertex(float u, float v)
{
    Vector3 centre{RING_RADIUS * std::cos(u), 0.0f, RING_RADIUS * std::sin(u)};
    Vector3 normal{std::cos(v) * std::cos(u), std::sin(v), std::cos(v) * std::sin(u)};
    Vector3 position = centre + TUBE_RADIUS * normal;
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
            AddTorusVertex(u0, v0);
            AddTorusVertex(u0, v1);
            AddTorusVertex(u1, v1);
            AddTorusVertex(u0, v0);
            AddTorusVertex(u1, v1);
            AddTorusVertex(u1, v0);
        }
    }
}

void SetMaterial(float red, float green, float blue)
{
    const GLfloat color[4] = {red, green, blue, 1.0f};
    glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE, color);
}

// A box from (x0, 0, z0) to (x1, height, z1) above the floor, its faces counter-clockwise from outside.
void DrawBox(float x0, float z0, float x1, float z1, float height)
{
    float y0 = FLOOR_HEIGHT;
    float y1 = FLOOR_HEIGHT + height;
    glBegin(GL_QUADS);
    glNormal3f(0.0f, 0.0f, 1.0f);
    glVertex3f(x0, y0, z1);
    glVertex3f(x1, y0, z1);
    glVertex3f(x1, y1, z1);
    glVertex3f(x0, y1, z1);
    glNormal3f(0.0f, 0.0f, -1.0f);
    glVertex3f(x1, y0, z0);
    glVertex3f(x0, y0, z0);
    glVertex3f(x0, y1, z0);
    glVertex3f(x1, y1, z0);
    glNormal3f(1.0f, 0.0f, 0.0f);
    glVertex3f(x1, y0, z1);
    glVertex3f(x1, y0, z0);
    glVertex3f(x1, y1, z0);
    glVertex3f(x1, y1, z1);
    glNormal3f(-1.0f, 0.0f, 0.0f);
    glVertex3f(x0, y0, z0);
    glVertex3f(x0, y0, z1);
    glVertex3f(x0, y1, z1);
    glVertex3f(x0, y1, z0);
    glNormal3f(0.0f, 1.0f, 0.0f);
    glVertex3f(x0, y1, z1);
    glVertex3f(x1, y1, z1);
    glVertex3f(x1, y1, z0);
    glVertex3f(x0, y1, z0);
    glEnd();
}

// The floor as a grid of quads facing up (lighting is computed at the vertices).
void DrawFloor()
{
    constexpr int CELLS = 20;
    constexpr float SIZE = 14.0f;
    constexpr float CELL = SIZE / CELLS;
    SetMaterial(0.75f, 0.72f, 0.65f);
    glNormal3f(0.0f, 1.0f, 0.0f);
    glBegin(GL_QUADS);
    for (int row = 0; row < CELLS; row++) {
        float z0 = -SIZE / 2 + CELL * static_cast<float>(row);
        for (int column = 0; column < CELLS; column++) {
            float x0 = -SIZE / 2 + CELL * static_cast<float>(column);
            glVertex3f(x0, FLOOR_HEIGHT, z0);
            glVertex3f(x0, FLOOR_HEIGHT, z0 + CELL);
            glVertex3f(x0 + CELL, FLOOR_HEIGHT, z0 + CELL);
            glVertex3f(x0 + CELL, FLOOR_HEIGHT, z0);
        }
    }
    glEnd();
}

// The scene in model coordinates, on top of the model-view matrix of the pass.
void DrawScene(float time)
{
    DrawFloor();
    SetMaterial(0.9f, 0.35f, 0.2f);
    for (int pillar = 0; pillar < 4; pillar++) {
        float x = pillar % 2 == 0 ? -3.0f : 3.0f;
        float z = pillar < 2 ? -3.0f : 3.0f;
        DrawBox(x - 0.3f, z - 0.3f, x + 0.3f, z + 0.3f, 2.2f);
    }
    SetMaterial(0.25f, 0.5f, 0.95f);
    glPushMatrix();
    glTranslatef(0.0f, TORUS_HEIGHT, 0.0f);
    glRotatef(time * 30.0f, 0.2f, 1.0f, 0.1f);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glVertexPointer(3, GL_FLOAT, 0, torusPositions.data());
    glNormalPointer(GL_FLOAT, 0, torusNormals.data());
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(torusPositions.size() / 3));
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glPopMatrix();
}

// --- The shadow map

struct ShadowMap {
    GLuint texture;
    GLuint framebuffer;
};

// A 24-bit depth texture and a framebuffer object that draws only into it.
ShadowMap CreateShadowMap()
{
    ShadowMap map{};
    glGenTextures(1, &map.texture);
    glBindTexture(GL_TEXTURE_2D, map.texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_R_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glTexParameteri(GL_TEXTURE_2D, GL_DEPTH_TEXTURE_MODE, GL_LUMINANCE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, SHADOW_MAP_SIZE, SHADOW_MAP_SIZE, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glGenFramebuffersEXT(1, &map.framebuffer);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, map.framebuffer);
    glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_TEXTURE_2D, map.texture, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    GLenum status = glCheckFramebufferStatusEXT(GL_FRAMEBUFFER_EXT);
    std::printf("gl_shadow: %s the shadow map's framebuffer object is complete (0x%04X)\n", status == GL_FRAMEBUFFER_COMPLETE_EXT ? "PASS" : "FAIL",
                status);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
    return map;
}

// The light's projection: a 70-degree cone over the scene.
void LoadLightProjection()
{
    double side = LIGHT_NEAR * std::tan(35.0 * std::numbers::pi / 180.0);
    glFrustum(-side, side, -side, side, LIGHT_NEAR, LIGHT_FAR);
}

// Pass 1: the depths seen from the light, pushed back by a slope-scaled polygon offset.
void DrawShadowMap(const ShadowMap &map, const Matrix4 &lightView, float time)
{
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, map.framebuffer);
    glViewport(0, 0, SHADOW_MAP_SIZE, SHADOW_MAP_SIZE);
    glClear(GL_DEPTH_BUFFER_BIT);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    LoadLightProjection();
    glMatrixMode(GL_MODELVIEW);
    glLoadMatrixf(lightView.Data());
    glDisable(GL_LIGHTING);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(2.0f, 4.0f);
    DrawScene(time);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glEnable(GL_LIGHTING);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
    glViewport(0, 0, WIDTH, HEIGHT);
}

// Unit 0's coordinates for pass 3: eye-linear generation with the eye planes given under an identity model-view (the
// coordinates are the eye position), then the texture matrix takes them into the light's clip space and onto 0..1.
void SetUpShadowLookup(const ShadowMap &map, const Matrix4 &lightView, const Matrix4 &cameraView)
{
    static const GLfloat PLANES[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    static const GLenum COORDINATES[4] = {GL_S, GL_T, GL_R, GL_Q};
    static const GLenum GENERATIONS[4] = {GL_TEXTURE_GEN_S, GL_TEXTURE_GEN_T, GL_TEXTURE_GEN_R, GL_TEXTURE_GEN_Q};
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    for (int coordinate = 0; coordinate < 4; coordinate++) {
        glTexGeni(COORDINATES[coordinate], GL_TEXTURE_GEN_MODE, GL_EYE_LINEAR);
        glTexGenfv(COORDINATES[coordinate], GL_EYE_PLANE, PLANES[coordinate]);
        glEnable(GENERATIONS[coordinate]);
    }
    glPopMatrix();
    Matrix4 inverseCamera = xodk::math::Invert(cameraView);
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    glTranslatef(0.5f, 0.5f, 0.5f);
    glScalef(0.5f, 0.5f, 0.5f);
    LoadLightProjection();
    glMultMatrixf(lightView.Data());
    glMultMatrixf(inverseCamera.Data());
    glMatrixMode(GL_MODELVIEW);
    glBindTexture(GL_TEXTURE_2D, map.texture);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
}

void TearDownShadowLookup()
{
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_TEXTURE_GEN_S);
    glDisable(GL_TEXTURE_GEN_T);
    glDisable(GL_TEXTURE_GEN_R);
    glDisable(GL_TEXTURE_GEN_Q);
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
}

// --- The frame

struct Views {
    Vector3 light;
    Matrix4 lightView;
    Matrix4 cameraView;
};

Views ViewsAt(float time)
{
    Views views;
    float angle = time * 0.4f;
    views.light = Vector3{5.0f * std::cos(angle), 6.5f, 5.0f * std::sin(angle)};
    views.lightView = xodk::math::MakeLookAt(views.light, Vector3{0.0f, FLOOR_HEIGHT, 0.0f}, Vector3{0.0f, 1.0f, 0.0f});
    views.cameraView = xodk::math::MakeLookAt(Vector3{0.0f, 4.5f, 9.0f}, Vector3{0.0f, -0.5f, 0.0f}, Vector3{0.0f, 1.0f, 0.0f});
    return views;
}

// Passes 2 and 3 from the camera.
void DrawFromCamera(const ShadowMap &map, const Views &views, float time)
{
    static const GLfloat AMBIENT[4] = {0.25f, 0.25f, 0.3f, 1.0f};
    static const GLfloat NONE[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    static const GLfloat LIGHT[4] = {0.9f, 0.85f, 0.75f, 1.0f};
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    double aspect = static_cast<double>(WIDTH) / HEIGHT;
    glFrustum(-0.5 * aspect, 0.5 * aspect, -0.5, 0.5, CAMERA_NEAR, CAMERA_FAR);
    glMatrixMode(GL_MODELVIEW);
    glLoadMatrixf(views.cameraView.Data());
    const GLfloat position[4] = {views.light.x, views.light.y, views.light.z, 1.0f};
    glLightfv(GL_LIGHT0, GL_POSITION, position);

    // Pass 2: ambient.
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, AMBIENT);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, NONE);
    glDepthFunc(GL_LESS);
    DrawScene(time);

    // Pass 3: the light's diffuse colour where the shadow map says it reaches, added.
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, NONE);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, LIGHT);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    SetUpShadowLookup(map, views.lightView, views.cameraView);
    DrawScene(time);
    TearDownShadowLookup();
    glDisable(GL_BLEND);
    glDepthFunc(GL_LESS);
}

// Where a scene point lands on the window (GL window coordinates).
Vector3 WindowPointOf(const Views &views, Vector3 point)
{
    double aspect = static_cast<double>(WIDTH) / HEIGHT;
    Matrix4 projection = xodk::math::MakeFrustum(static_cast<float>(-0.5 * aspect), static_cast<float>(0.5 * aspect), -0.5f, 0.5f,
                                                 static_cast<float>(CAMERA_NEAR), static_cast<float>(CAMERA_FAR));
    Vector4 clip = projection * (views.cameraView * Vector4{point.x, point.y, point.z, 1.0f});
    return Vector3{(clip.x / clip.w * 0.5f + 0.5f) * WIDTH, (clip.y / clip.w * 0.5f + 0.5f) * HEIGHT, 0.0f};
}

int BrightnessAt(Vector3 windowPoint)
{
    GLubyte pixel[4] = {0, 0, 0, 0};
    glReadPixels(static_cast<GLint>(windowPoint.x), static_cast<GLint>(windowPoint.y), 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    return pixel[0] + pixel[1] + pixel[2];
}

// With the light at its start, the floor under the torus (seen from the light) is in shadow, a point beside it is lit.
void CheckShadow(const Views &views)
{
    // The light's ray through a point of the torus's ring meets the floor in the ring's shadow.
    Vector3 ringPoint{-RING_RADIUS, TORUS_HEIGHT, 0.0f};
    Vector3 shadowed = views.light + ((FLOOR_HEIGHT - views.light.y) / (ringPoint.y - views.light.y)) * (ringPoint - views.light);
    Vector3 lit{-2.0f, FLOOR_HEIGHT, 2.5f};
    int dark = BrightnessAt(WindowPointOf(views, shadowed));
    int bright = BrightnessAt(WindowPointOf(views, lit));
    std::printf("gl_shadow: %s the torus's shadow on the floor (brightness %d in shadow, %d lit)\n", dark + 60 < bright ? "PASS" : "FAIL", dark, bright);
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
        std::printf("gl_shadow: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window *window = SDL_CreateWindow("GL Shadow", WIDTH, HEIGHT, SDL_WINDOW_OPENGL);
    SDL_GLContext context = window != nullptr ? SDL_GL_CreateContext(window) : nullptr;
    if (context == nullptr) {
        std::printf("gl_shadow: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetSwapInterval(1);
    BuildTorus();
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glEnable(GL_NORMALIZE);
    glClearColor(0.1f, 0.12f, 0.16f, 1.0f);
    ShadowMap map = CreateShadowMap();

    bool running = true;
    Uint64 start = SDL_GetTicks();
    Uint64 secondStart = start;
    int framesThisSecond = 0;
    int frame = 0;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_GAMEPAD_ADDED)
                SDL_OpenGamepad(event.gdevice.which);
            if (IsQuit(event))
                running = false;
        }
        // The first frames hold the light and the torus still for the check.
        float time = frame < 3 ? 0.0f : static_cast<float>(SDL_GetTicks() - start) / 1000.0f;
        Views views = ViewsAt(time);
        DrawShadowMap(map, views.lightView, time);
        DrawFromCamera(map, views, time);
        if (frame == 2)
            CheckShadow(views);
        SDL_GL_SwapWindow(window);
        frame++;

        framesThisSecond++;
        Uint64 now = SDL_GetTicks();
        if (now - secondStart >= 1000) {
            std::printf("gl_shadow: %d frames a second, GL error 0x%04X\n", framesThisSecond, glGetError());
            secondStart = now;
            framesThisSecond = 0;
        }
    }
    glDeleteFramebuffersEXT(1, &map.framebuffer);
    glDeleteTextures(1, &map.texture);
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
