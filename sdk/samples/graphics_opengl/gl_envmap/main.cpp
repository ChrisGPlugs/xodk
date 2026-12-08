// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// GL envmap: a chrome torus reflecting its surroundings, and a bloom drawn after the scene. The surroundings are a cube
// map (ARB_texture_cube_map) whose six faces are generated at start-up: a sunset sky with a sun over a checkered plain.
// The sky is drawn from the cube map behind everything, and the torus samples it with reflection vectors the fixed function
// generates (GL_REFLECTION_MAP texture coordinates, turned back into the world by the texture matrix).
//
// The post-process: the scene is drawn into a texture through a framebuffer object (EXT_framebuffer_object), not to
// the screen. Its bright parts are kept (a GL_COMBINE subtract), shrunk into a small texture and blurred there in two
// passes, across and down, each drawing the texture a few times at offsets, blended; then the scene and the blurred
// light added over it go to the screen. Rendering to a texture is the base of every full-screen effect.
//
// The left stick turns the camera (it turns by itself when the stick rests), A turns the bloom on and off, X shows the
// blurred light alone, BACK ends the title. The frame rate goes to the debug output once a second.

#include <GL/gl.h>
#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <numbers>
#include <xodk.hpp>
#include <string>
#include <vector>

using xodk::math::Vector3;

namespace {

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;
constexpr int CUBE_SIZE = 256;
// The scene's texture: the smallest power-of-two size that holds the screen (the NV2A draws into swizzled textures of
// power-of-two sides); the screen fills its lower left part.
constexpr int SCENE_WIDTH = 1024;
constexpr int SCENE_HEIGHT = 512;
constexpr float SCENE_RIGHT = static_cast<float>(WIDTH) / SCENE_WIDTH;
constexpr float SCENE_TOP = static_cast<float>(HEIGHT) / SCENE_HEIGHT;
constexpr int GLOW_SIZE = 256;
// The frustum's half height at distance 1 (a vertical field of view of about 58 degrees).
constexpr float FRUSTUM_HALF_HEIGHT = 0.55f;

// --- The environment

// The colour seen looking along direction: a sky from orange at the horizon to deep blue, a sun, and a checkered plain
// below that fades into the haze.
Vector3 Environment(Vector3 direction)
{
    Vector3 view = xodk::math::Normalize(direction);
    const Vector3 horizon{1.0f, 0.55f, 0.3f};
    const Vector3 zenith{0.08f, 0.15f, 0.45f};
    if (view.y >= 0.0f) {
        Vector3 sky = horizon + std::sqrt(view.y) * (zenith - horizon);
        float sun = xodk::math::Dot(view, xodk::math::Normalize(Vector3{0.6f, 0.25f, -0.75f}));
        float glow = sun > 0.995f ? 1.0f : std::pow(std::max(sun, 0.0f), 60.0f) * 0.6f;
        return sky + glow * (Vector3{1.0f, 1.0f, 0.9f} - sky);
    }
    // Where the view meets the plain one unit below, and how far that is.
    float distance = 1.0f / -view.y;
    // Squares half that height across.
    float x = view.x * distance * 2.0f;
    float z = view.z * distance * 2.0f;
    bool light = (static_cast<int>(std::floor(x)) + static_cast<int>(std::floor(z))) % 2 == 0;
    Vector3 ground = light ? Vector3{0.6f, 0.58f, 0.52f} : Vector3{0.12f, 0.13f, 0.16f};
    float haze = std::min(distance / 25.0f, 1.0f);
    return ground + haze * (horizon - ground);
}

// The direction of texel (u, v) (-1 to 1 across the face) of each cube face, as the cube map lays its faces out.
Vector3 FaceDirection(int face, float u, float v)
{
    switch (face) {
    case 0:
        return Vector3{1.0f, -v, -u};  // +X
    case 1:
        return Vector3{-1.0f, -v, u};  // -X
    case 2:
        return Vector3{u, 1.0f, v};    // +Y
    case 3:
        return Vector3{u, -1.0f, -v};  // -Y
    case 4:
        return Vector3{u, -v, 1.0f};   // +Z
    default:
        return Vector3{-u, -v, -1.0f}; // -Z
    }
}

GLuint MakeEnvironmentCube()
{
    GLuint cube = 0;
    glGenTextures(1, &cube);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cube);
    std::vector<uint8_t> texels(CUBE_SIZE * CUBE_SIZE * 3);
    for (int face = 0; face < 6; face++) {
        for (int y = 0; y < CUBE_SIZE; y++) {
            for (int x = 0; x < CUBE_SIZE; x++) {
                float u = (static_cast<float>(x) + 0.5f) / CUBE_SIZE * 2.0f - 1.0f;
                float v = (static_cast<float>(y) + 0.5f) / CUBE_SIZE * 2.0f - 1.0f;
                Vector3 colour = Environment(FaceDirection(face, u, v));
                uint8_t *texel = &texels[static_cast<size_t>((y * CUBE_SIZE + x) * 3)];
                texel[0] = static_cast<uint8_t>(std::clamp(colour.x, 0.0f, 1.0f) * 255.0f);
                texel[1] = static_cast<uint8_t>(std::clamp(colour.y, 0.0f, 1.0f) * 255.0f);
                texel[2] = static_cast<uint8_t>(std::clamp(colour.z, 0.0f, 1.0f) * 255.0f);
            }
        }
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, 0, GL_RGB, CUBE_SIZE, CUBE_SIZE, 0, GL_RGB, GL_UNSIGNED_BYTE, texels.data());
    }
    // One level, no mipmaps.
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return cube;
}

// --- The scene

// The torus's triangles: positions and normals, three floats each.
std::vector<GLfloat> torusPositions;
std::vector<GLfloat> torusNormals;

void BuildTorus()
{
    constexpr int RING = 48;
    constexpr int TUBE = 24;
    constexpr float TURN = 2.0f * std::numbers::pi_v<float>;
    auto add = [](float u, float v) {
        Vector3 normal{std::cos(v) * std::cos(u), std::sin(v), std::cos(v) * std::sin(u)};
        Vector3 position = Vector3{std::cos(u), 0.0f, std::sin(u)} + 0.42f * normal;
        torusPositions.insert(torusPositions.end(), {position.x, position.y, position.z});
        torusNormals.insert(torusNormals.end(), {normal.x, normal.y, normal.z});
    };
    for (int ring = 0; ring < RING; ring++) {
        float u0 = TURN * static_cast<float>(ring) / RING;
        float u1 = TURN * static_cast<float>(ring + 1) / RING;
        for (int tube = 0; tube < TUBE; tube++) {
            float v0 = TURN * static_cast<float>(tube) / TUBE;
            float v1 = TURN * static_cast<float>(tube + 1) / TUBE;
            add(u0, v0);
            add(u0, v1);
            add(u1, v1);
            add(u0, v0);
            add(u1, v1);
            add(u1, v0);
        }
    }
}

// The sky: one quad over the whole screen, two units in front of the camera, with the same GL_REFLECTION_MAP texture
// coordinates as the torus. Each corner's normal is set square to the direction the camera looks at it, so the
// reflected direction is that view direction itself; the texture matrix turns it into the world. A quad in front of
// the camera draws no geometry behind it, as a skybox cube around the camera would.
void DrawSky(float yaw, float pitch)
{
    constexpr float HALF_WIDTH = FRUSTUM_HALF_HEIGHT * WIDTH / HEIGHT;
    static const float CORNERS[4][2] = {{-HALF_WIDTH, -FRUSTUM_HALF_HEIGHT}, {HALF_WIDTH, -FRUSTUM_HALF_HEIGHT}, {HALF_WIDTH, FRUSTUM_HALF_HEIGHT},
                                        {-HALF_WIDTH, FRUSTUM_HALF_HEIGHT}};
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    glRotatef(-yaw, 0.0f, 1.0f, 0.0f);
    glRotatef(-pitch, 1.0f, 0.0f, 0.0f);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glDepthMask(GL_FALSE);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_TEXTURE_CUBE_MAP);
    for (GLenum coordinate : {GL_S, GL_T, GL_R})
        glTexGeni(coordinate, GL_TEXTURE_GEN_MODE, GL_REFLECTION_MAP);
    glEnable(GL_TEXTURE_GEN_S);
    glEnable(GL_TEXTURE_GEN_T);
    glEnable(GL_TEXTURE_GEN_R);
    glBegin(GL_QUADS);
    for (const float *corner : CORNERS) {
        // Square to (x, y, -1): the view direction crossed with the z axis.
        Vector3 normal = xodk::math::Normalize(Vector3{corner[1], -corner[0], 0.0f});
        glNormal3f(normal.x, normal.y, normal.z);
        glVertex3f(2.0f * corner[0], 2.0f * corner[1], -2.0f);
    }
    glEnd();
    glDisable(GL_TEXTURE_GEN_S);
    glDisable(GL_TEXTURE_GEN_T);
    glDisable(GL_TEXTURE_GEN_R);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
}

// The torus with reflection-map texture coordinates: GL makes them in eye space, and the texture matrix turns them
// back by the camera's rotation, into the world the cube map was made in.
void DrawTorus(float yaw, float pitch, float spin)
{
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    glRotatef(-yaw, 0.0f, 1.0f, 0.0f);
    glRotatef(-pitch, 1.0f, 0.0f, 0.0f);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslatef(0.0f, 0.0f, -4.0f);
    glRotatef(pitch, 1.0f, 0.0f, 0.0f);
    glRotatef(yaw, 0.0f, 1.0f, 0.0f);
    glRotatef(spin, 1.0f, 0.3f, 0.0f);
    for (GLenum coordinate : {GL_S, GL_T, GL_R})
        glTexGeni(coordinate, GL_TEXTURE_GEN_MODE, GL_REFLECTION_MAP);
    glEnable(GL_TEXTURE_GEN_S);
    glEnable(GL_TEXTURE_GEN_T);
    glEnable(GL_TEXTURE_GEN_R);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glVertexPointer(3, GL_FLOAT, 0, torusPositions.data());
    glNormalPointer(GL_FLOAT, 0, torusNormals.data());
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(torusPositions.size() / 3));
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glDisable(GL_TEXTURE_GEN_S);
    glDisable(GL_TEXTURE_GEN_T);
    glDisable(GL_TEXTURE_GEN_R);
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    glDisable(GL_TEXTURE_CUBE_MAP);
}

// --- Render targets

// A texture with a framebuffer object drawing into it, and a depth buffer when the scene needs one.
struct Target {
    GLuint texture = 0;
    GLuint framebuffer = 0;
    GLuint depth = 0;
};

// False when the GL cannot draw into it (SDL_GetError says why).
bool MakeTarget(Target &target, int width, int height, bool withDepth)
{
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
    GLenum status = glCheckFramebufferStatusEXT(GL_FRAMEBUFFER_EXT);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE_EXT)
        return SDL_SetError("framebuffer object %dx%d incomplete (0x%04X)", width, height, status);
    return true;
}

// Draws texture over the whole viewport, its corner at (right, top) in texture coordinates, moved by (offsetX, offsetY).
void DrawTextureQuad(GLuint texture, float right, float top, float offsetX, float offsetY)
{
    glBindTexture(GL_TEXTURE_2D, texture);
    glBegin(GL_QUADS);
    glTexCoord2f(offsetX, offsetY);
    glVertex2f(0.0f, 0.0f);
    glTexCoord2f(right + offsetX, offsetY);
    glVertex2f(1.0f, 0.0f);
    glTexCoord2f(right + offsetX, top + offsetY);
    glVertex2f(1.0f, 1.0f);
    glTexCoord2f(offsetX, top + offsetY);
    glVertex2f(0.0f, 1.0f);
    glEnd();
}

// Starts drawing flat into target (or the screen for 0) over a viewport of width x height, in 0-1 units.
void BeginFlat(const Target *target, int width, int height)
{
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, target != nullptr ? target->framebuffer : 0);
    glViewport(0, 0, width, height);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, 1.0, 0.0, 1.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_TEXTURE_2D);
}

// The scene's bright parts, shrunk into glow: (texel - 0.75) x 4, through GL_COMBINE's subtract (GL_RGB_SCALE takes 1, 2
// or 4 only), so 0.75 to 1 becomes 0 to 1.
void BrightPass(const Target &scene, const Target &glow)
{
    static const GLfloat THRESHOLD[4] = {0.75f, 0.75f, 0.75f, 1.0f};
    BeginFlat(&glow, GLOW_SIZE, GLOW_SIZE);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE);
    glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_SUBTRACT);
    glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_RGB, GL_TEXTURE);
    glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE1_RGB, GL_CONSTANT);
    glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, THRESHOLD);
    glTexEnvf(GL_TEXTURE_ENV, GL_RGB_SCALE, 4.0f);
    DrawTextureQuad(scene.texture, SCENE_RIGHT, SCENE_TOP, 0.0f, 0.0f);
    glTexEnvf(GL_TEXTURE_ENV, GL_RGB_SCALE, 1.0f);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
}

// Blurs from into to along (stepX, stepY): seven taps with binomial weights, added up by blending.
void BlurPass(const Target &from, const Target &to, float stepX, float stepY)
{
    static const float WEIGHTS[7] = {1.0f / 64, 6.0f / 64, 15.0f / 64, 20.0f / 64, 15.0f / 64, 6.0f / 64, 1.0f / 64};
    BeginFlat(&to, GLOW_SIZE, GLOW_SIZE);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    for (int tap = 0; tap < 7; tap++) {
        float offset = static_cast<float>(tap - 3);
        glColor4f(WEIGHTS[tap], WEIGHTS[tap], WEIGHTS[tap], 1.0f);
        DrawTextureQuad(from.texture, 1.0f, 1.0f, offset * stepX, offset * stepY);
    }
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
    glDisable(GL_BLEND);
}

// The screen: the scene, the glow added over it (or the glow alone).
void Compose(const Target &scene, const Target &glow, bool bloom, bool glowOnly)
{
    BeginFlat(nullptr, WIDTH, HEIGHT);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    if (!glowOnly)
        DrawTextureQuad(scene.texture, SCENE_RIGHT, SCENE_TOP, 0.0f, 0.0f);
    if (bloom || glowOnly) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE);
        DrawTextureQuad(glow.texture, 1.0f, 1.0f, 0.0f, 0.0f);
        glDisable(GL_BLEND);
    }
    glDisable(GL_TEXTURE_2D);
}

// Shows what failed and its reason in a message box (answered with A), or on the debug screen without SDL's video.
int Fail(const char *what)
{
    std::string message = what;
    if (*SDL_GetError() != '\0')
        message += std::string(": ") + SDL_GetError();
    std::printf("gl_envmap: %s\n", message.c_str());
    if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "GL Envmap", message.c_str(), nullptr) &&
        xodk::graphics::video::SetMode(WIDTH, HEIGHT, 32, xodk::graphics::video::DEFAULT_REFRESH_HZ)) {
        xodk::debug::screen::Print("%s\n", message.c_str());
        SDL_Delay(10000);
    }
    SDL_Quit();
    return 1;
}

}  // namespace

int main()
{
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD))
        return Fail("SDL_Init");
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_Window *window = SDL_CreateWindow("GL Envmap", WIDTH, HEIGHT, SDL_WINDOW_OPENGL);
    SDL_GLContext context = window != nullptr ? SDL_GL_CreateContext(window) : nullptr;
    if (context == nullptr)
        return Fail("OpenGL context");
    SDL_GL_SetSwapInterval(1);
    GLuint environment = MakeEnvironmentCube();
    BuildTorus();
    Target scene;
    Target glow;
    Target blurred;
    if (!MakeTarget(scene, SCENE_WIDTH, SCENE_HEIGHT, true) || !MakeTarget(glow, GLOW_SIZE, GLOW_SIZE, false) ||
        !MakeTarget(blurred, GLOW_SIZE, GLOW_SIZE, false)) {
        std::string reason = SDL_GetError();
        SDL_GL_DestroyContext(context);
        SDL_DestroyWindow(window);
        SDL_SetError("%s", reason.c_str());
        return Fail("Render target");
    }
    glEnable(GL_CULL_FACE);
    glBindTexture(GL_TEXTURE_CUBE_MAP, environment);

    SDL_Gamepad *gamepad = nullptr;
    bool bloom = true;
    bool glowOnly = false;
    float yaw = 0.0f;
    float pitch = 10.0f;
    Uint64 previous = SDL_GetTicks();
    Uint64 secondStart = previous;
    int frames = 0;
    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT)
                running = false;
            else if (event.type == SDL_EVENT_GAMEPAD_ADDED && gamepad == nullptr)
                gamepad = SDL_OpenGamepad(event.gdevice.which);
            else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH)
                bloom = !bloom;
            else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_WEST)
                glowOnly = !glowOnly;
            else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_BACK)
                running = false;
        }
        Uint64 now = SDL_GetTicks();
        float seconds = static_cast<float>(now - previous) / 1000.0f;
        previous = now;
        float stickX = gamepad != nullptr ? static_cast<float>(SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTX)) / 32767.0f : 0.0f;
        float stickY = gamepad != nullptr ? static_cast<float>(SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTY)) / 32767.0f : 0.0f;
        bool steering = std::abs(stickX) > 0.25f || std::abs(stickY) > 0.25f;
        yaw += (steering ? stickX * 90.0f : 15.0f) * seconds;
        pitch = std::clamp(pitch + (steering ? stickY * 60.0f : 0.0f) * seconds, -60.0f, 60.0f);

        // The scene, into its texture.
        glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, scene.framebuffer);
        glViewport(0, 0, WIDTH, HEIGHT);
        glClear(GL_DEPTH_BUFFER_BIT);
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glFrustum(-FRUSTUM_HALF_HEIGHT * WIDTH / HEIGHT, FRUSTUM_HALF_HEIGHT * WIDTH / HEIGHT, -FRUSTUM_HALF_HEIGHT, FRUSTUM_HALF_HEIGHT, 1.0, 50.0);
        glMatrixMode(GL_MODELVIEW);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
        DrawSky(yaw, pitch);
        DrawTorus(yaw, pitch, static_cast<float>(now) * 0.03f);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);

        // The post-process, then the screen.
        BrightPass(scene, glow);
        BlurPass(glow, blurred, 1.5f / GLOW_SIZE, 0.0f);
        BlurPass(blurred, glow, 0.0f, 1.5f / GLOW_SIZE);
        Compose(scene, glow, bloom, glowOnly);
        glEnable(GL_DEPTH_TEST);
        SDL_GL_SwapWindow(window);

        frames++;
        if (now - secondStart >= 1000) {
            std::printf("gl_envmap: %d frames a second, bloom %s, GL error 0x%04X\n", frames, bloom ? "on" : "off", glGetError());
            secondStart = now;
            frames = 0;
        }
    }
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
