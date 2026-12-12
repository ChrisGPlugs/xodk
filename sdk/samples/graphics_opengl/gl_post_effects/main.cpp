// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// GL post effects: full-screen effects drawn after the scene, through framebuffer objects (EXT_framebuffer_object). A
// colonnade at dusk with a fire burning between its rows is drawn into a colour texture and a depth texture
// (ARB_depth_texture), and then:
//
// - Depth of field: the picture is shrunk to a sixteenth (four taps a pixel, one pass) and blurred across and down at
//   that size; a pass to the screen then mixes the sharp and the blurred picture by how far each pixel's depth lies
//   from the focus. The register combiners (NV_register_combiners) work the mix out from the depth texture, which
//   samples its depth's top 8 bits as alpha without a compare: |depth - focus|, scaled, picks the blurred picture.
// - Heat haze: the air above the fire shimmers. A quad over it reads the picture through a texture shader's offset
//   stage (NV_texture_shader's GL_OFFSET_TEXTURE_2D_NV, the NV2A's bump-environment read): unit 0 holds a scrolling map
//   of signed offsets (GL_DSDT8_NV), unit 1 reads the picture moved by them, unit 2 a soft mask that fades the quad's
//   edges out.
//
// Each pass's GPU time is measured on one frame in eight (glFinish before and after the pass, so the other frames run
// freely) and shown on screen in a panel of XODK UI's widgets drawn over the OpenGL frame (ui::OpenOverlay); the
// picture is never read back by the CPU (sdk/PERFORMANCE.md).
//
// A cycles the effects (off, depth of field, heat haze, both), the left stick or the D-pad moves the focus, X shows the
// blur amount the depth gives each pixel, BACK ends the title.

#include <GL/gl.h>
#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <numbers>
#include <xodk.hpp>
#include <string>
#include <vector>

using xodk::math::Matrix4;
using xodk::math::Vector3;

namespace {

namespace ui = xodk::ui;
using xodk::input::gamepad::Button;

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;
// The depth of field's blur is drawn at a quarter of the screen's width and height.
constexpr int SMALL_WIDTH = WIDTH / 4;
constexpr int SMALL_HEIGHT = HEIGHT / 4;
constexpr float NEAR_DISTANCE = 1.0f;
constexpr float FAR_DISTANCE = 50.0f;
// The frustum's half height at distance 1 (a vertical field of view of about 53 degrees).
constexpr float HALF_HEIGHT = 0.5f;
constexpr float HALF_WIDTH = HALF_HEIGHT * WIDTH / HEIGHT;
constexpr float TAU = 2.0f * std::numbers::pi_v<float>;
// Dusk: the clear colour and the fog's.
constexpr GLfloat DUSK[4] = {0.17f, 0.12f, 0.2f, 1.0f};
// Where the fire burns, and the shimmering air's quad above it (world units).
constexpr Vector3 FIRE{0.0f, 0.7f, -9.5f};
constexpr float HAZE_WIDTH = 2.4f;
constexpr float HAZE_HEIGHT = 3.6f;
// How far the haze moves the picture, in texels of the picture.
constexpr float HAZE_STRENGTH = 5.0f;
constexpr float MINIMUM_FOCUS = 2.0f;
constexpr float MAXIMUM_FOCUS = 40.0f;
// Each pass's GPU time is measured on one frame in this many.
constexpr int TIMED_FRAME_INTERVAL = 8;

// The effects A cycles through.
enum class Effects : int { NONE, DEPTH_OF_FIELD, HEAT_HAZE, BOTH, COUNT };

const char *DescribeEffects(Effects effects)
{
    switch (effects) {
    case Effects::NONE:
        return "No effects";
    case Effects::DEPTH_OF_FIELD:
        return "Depth of field";
    case Effects::HEAT_HAZE:
        return "Heat haze";
    default:
        return "Depth of field and heat haze";
    }
}

// The passes of a frame, timed apart.
enum class Pass : int { SCENE, SHRINK, BLUR, FOCUS, COPY, HAZE, COUNT };

constexpr const char *PASS_NAMES[] = {"scene", "shrink", "blur", "focus", "copy", "haze"};

// --- Textures

// A texture of width x height texels from pixels in format, filtered linearly, repeating or clamped.
GLuint MakeTexture(int width, int height, GLint internalFormat, GLenum format, GLenum type, const void *pixels, bool repeat)
{
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, width, height, 0, format, type, pixels);
    return texture;
}

// Worn flagstones: light and dark squares with a little noise, mipmapped (the floor is seen far off).
GLuint MakeFloorTexture()
{
    constexpr int SIZE = 128;
    std::vector<uint8_t> texels(SIZE * SIZE * 3);
    uint32_t noise = 12345;
    for (int y = 0; y < SIZE; y++) {
        for (int x = 0; x < SIZE; x++) {
            noise = noise * 1664525u + 1013904223u;
            bool light = (x < SIZE / 2) == (y < SIZE / 2);
            bool joint = x % (SIZE / 2) < 2 || y % (SIZE / 2) < 2;
            float shade = (light ? 0.62f : 0.42f) + static_cast<float>(noise >> 24) / 255.0f * 0.12f;
            if (joint)
                shade = 0.2f;
            uint8_t *texel = &texels[static_cast<size_t>((y * SIZE + x) * 3)];
            texel[0] = static_cast<uint8_t>(shade * 235.0f);
            texel[1] = static_cast<uint8_t>(shade * 225.0f);
            texel[2] = static_cast<uint8_t>(shade * 210.0f);
        }
    }
    GLuint texture = MakeTexture(SIZE, SIZE, GL_RGB, GL_RGB, GL_UNSIGNED_BYTE, nullptr, true);
    glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, SIZE, SIZE, 0, GL_RGB, GL_UNSIGNED_BYTE, texels.data());
    return texture;
}

// A flame: a tongue white-yellow at its root, orange and then red towards its tip, soft at its edges.
GLuint MakeFlameTexture()
{
    constexpr int SIZE = 64;
    std::vector<uint8_t> texels(SIZE * SIZE * 4);
    for (int y = 0; y < SIZE; y++) {
        // Height up the flame, 0 at its root.
        float up = (static_cast<float>(y) + 0.5f) / SIZE;
        float halfWidth = 0.85f * std::pow(1.0f - up, 0.6f) * std::min(up * 6.0f, 1.0f);
        for (int x = 0; x < SIZE; x++) {
            float across = std::abs((static_cast<float>(x) + 0.5f) / SIZE * 2.0f - 1.0f);
            float inside = halfWidth > 0.0f ? std::clamp(1.0f - across / halfWidth, 0.0f, 1.0f) : 0.0f;
            float alpha = std::sqrt(inside) * (1.0f - up * 0.5f);
            uint8_t *texel = &texels[static_cast<size_t>((y * SIZE + x) * 4)];
            texel[0] = 255;
            texel[1] = static_cast<uint8_t>(std::clamp(1.0f - up * 1.1f, 0.15f, 1.0f) * 230.0f);
            texel[2] = static_cast<uint8_t>(std::clamp(0.7f - up * 2.0f, 0.0f, 1.0f) * 200.0f);
            texel[3] = static_cast<uint8_t>(alpha * 255.0f);
        }
    }
    return MakeTexture(SIZE, SIZE, GL_RGBA, GL_RGBA, GL_UNSIGNED_BYTE, texels.data(), false);
}

// The haze's offsets: the slopes of a field of waves that repeats across the texture's edges, as signed (ds, dt)
// pairs (GL_DSDT8_NV), 0 where the field is flat.
GLuint MakeHazeOffsets()
{
    constexpr int SIZE = 64;
    auto height = [](float u, float v) {
        return std::sin(TAU * (u * 2.0f + v)) + 0.6f * std::sin(TAU * (v * 3.0f - u)) + 0.4f * std::sin(TAU * (u * 5.0f + v * 4.0f));
    };
    std::vector<int8_t> offsets(SIZE * SIZE * 2);
    constexpr float STEP = 1.0f / SIZE;
    for (int y = 0; y < SIZE; y++) {
        for (int x = 0; x < SIZE; x++) {
            float u = static_cast<float>(x) * STEP;
            float v = static_cast<float>(y) * STEP;
            float slopeU = (height(u + STEP, v) - height(u - STEP, v)) * 3.0f;
            float slopeV = (height(u, v + STEP) - height(u, v - STEP)) * 3.0f;
            size_t index = static_cast<size_t>(y * SIZE + x) * 2;
            offsets[index] = static_cast<int8_t>(std::lround(std::clamp(slopeU, -1.0f, 1.0f) * 127.0f));
            offsets[index + 1] = static_cast<int8_t>(std::lround(std::clamp(slopeV, -1.0f, 1.0f) * 127.0f));
        }
    }
    return MakeTexture(SIZE, SIZE, GL_DSDT8_NV, GL_DSDT_NV, GL_BYTE, offsets.data(), true);
}

// How much the haze shows across its quad: nothing at its edges, most just above the flames, fading away upwards.
// Grey with alpha, two bytes a texel.
GLuint MakeHazeMask()
{
    constexpr int SIZE = 64;
    std::vector<uint8_t> texels(SIZE * SIZE * 2);
    for (int y = 0; y < SIZE; y++) {
        float up = (static_cast<float>(y) + 0.5f) / SIZE;
        float rise = std::clamp(up / 0.25f, 0.0f, 1.0f);
        float vertical = rise * rise * (3.0f - 2.0f * rise) * std::pow(1.0f - up, 1.2f);
        for (int x = 0; x < SIZE; x++) {
            float across = std::sin(std::numbers::pi_v<float> * (static_cast<float>(x) + 0.5f) / SIZE);
            texels[static_cast<size_t>((y * SIZE + x) * 2)] = 255;
            texels[static_cast<size_t>((y * SIZE + x) * 2 + 1)] = static_cast<uint8_t>(std::clamp(across * across * vertical * 1.6f, 0.0f, 1.0f) * 255.0f);
        }
    }
    return MakeTexture(SIZE, SIZE, GL_LUMINANCE_ALPHA, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, texels.data(), false);
}

// --- The scene

// The textures and display lists the scene draws with.
struct Scene {
    GLuint floorTexture = 0;
    GLuint flameTexture = 0;
    GLuint floorList = 0;
    GLuint stoneList = 0;
};

// A box from corner low to corner high, its faces lit (normals outwards).
void DrawBox(Vector3 low, Vector3 high)
{
    glBegin(GL_QUADS);
    glNormal3f(0.0f, 0.0f, 1.0f);
    glVertex3f(low.x, low.y, high.z);
    glVertex3f(high.x, low.y, high.z);
    glVertex3f(high.x, high.y, high.z);
    glVertex3f(low.x, high.y, high.z);
    glNormal3f(0.0f, 0.0f, -1.0f);
    glVertex3f(high.x, low.y, low.z);
    glVertex3f(low.x, low.y, low.z);
    glVertex3f(low.x, high.y, low.z);
    glVertex3f(high.x, high.y, low.z);
    glNormal3f(1.0f, 0.0f, 0.0f);
    glVertex3f(high.x, low.y, high.z);
    glVertex3f(high.x, low.y, low.z);
    glVertex3f(high.x, high.y, low.z);
    glVertex3f(high.x, high.y, high.z);
    glNormal3f(-1.0f, 0.0f, 0.0f);
    glVertex3f(low.x, low.y, low.z);
    glVertex3f(low.x, low.y, high.z);
    glVertex3f(low.x, high.y, high.z);
    glVertex3f(low.x, high.y, low.z);
    glNormal3f(0.0f, 1.0f, 0.0f);
    glVertex3f(low.x, high.y, high.z);
    glVertex3f(high.x, high.y, high.z);
    glVertex3f(high.x, high.y, low.z);
    glVertex3f(low.x, high.y, low.z);
    glEnd();
}

// The floor (a grid, so the fire's light falls off across it) and the stonework (two rows of pillars, a crate in front
// and the fire's pedestal) as display lists: their vertices stay in GPU memory.
void BuildScene(Scene &scene)
{
    scene.floorTexture = MakeFloorTexture();
    scene.flameTexture = MakeFlameTexture();
    scene.floorList = glGenLists(2);
    scene.stoneList = scene.floorList + 1;

    glNewList(scene.floorList, GL_COMPILE);
    glBegin(GL_QUADS);
    glNormal3f(0.0f, 1.0f, 0.0f);
    for (int row = 0; row < 42; row++) {
        float near = 3.0f - static_cast<float>(row);
        float far = near - 1.0f;
        for (int column = 0; column < 24; column++) {
            float left = static_cast<float>(column) - 12.0f;
            float right = left + 1.0f;
            glTexCoord2f(left * 0.5f, near * 0.5f);
            glVertex3f(left, 0.0f, near);
            glTexCoord2f(right * 0.5f, near * 0.5f);
            glVertex3f(right, 0.0f, near);
            glTexCoord2f(right * 0.5f, far * 0.5f);
            glVertex3f(right, 0.0f, far);
            glTexCoord2f(left * 0.5f, far * 0.5f);
            glVertex3f(left, 0.0f, far);
        }
    }
    glEnd();
    glEndList();

    glNewList(scene.stoneList, GL_COMPILE);
    glColor3f(0.75f, 0.7f, 0.62f);
    for (int pair = 0; pair < 9; pair++) {
        float z = -3.5f - 4.0f * static_cast<float>(pair);
        for (float x : {-3.0f, 3.0f}) {
            DrawBox(Vector3{x - 0.3f, 0.0f, z - 0.3f}, Vector3{x + 0.3f, 4.2f, z + 0.3f});
            DrawBox(Vector3{x - 0.45f, 4.2f, z - 0.45f}, Vector3{x + 0.45f, 4.6f, z + 0.45f});
            DrawBox(Vector3{x - 0.45f, 0.0f, z - 0.45f}, Vector3{x + 0.45f, 0.3f, z + 0.45f});
        }
    }
    glColor3f(0.5f, 0.36f, 0.22f);
    DrawBox(Vector3{0.75f, 0.0f, -3.1f}, Vector3{1.45f, 0.7f, -2.4f});
    glColor3f(0.3f, 0.28f, 0.27f);
    DrawBox(Vector3{FIRE.x - 0.5f, 0.0f, FIRE.z - 0.5f}, Vector3{FIRE.x + 0.5f, FIRE.y, FIRE.z + 0.5f});
    glEndList();
}

// The fire's flicker at seconds, about 0.8 to 1.2.
float Flicker(float seconds)
{
    return 1.0f + 0.12f * std::sin(seconds * 13.0f) + 0.08f * std::sin(seconds * 23.0f + 1.0f);
}

// The camera, swaying slowly from side to side and looking at the fire.
Matrix4 CameraView(float seconds)
{
    Vector3 eye{1.4f * std::sin(seconds * 0.15f), 1.8f, 1.5f};
    return xodk::math::MakeLookAt(eye, Vector3{0.0f, 1.4f, FIRE.z}, Vector3{0.0f, 1.0f, 0.0f});
}

// The flames: three tongues facing the camera (along its right axis), added onto what is behind them.
void DrawFlames(const Scene &scene, const Matrix4 &view, float seconds)
{
    Vector3 right{view.columns[0].x, view.columns[1].x, view.columns[2].x};
    glBindTexture(GL_TEXTURE_2D, scene.flameTexture);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glDepthMask(GL_FALSE);
    glBegin(GL_QUADS);
    for (int tongue = 0; tongue < 3; tongue++) {
        float phase = static_cast<float>(tongue) * 2.1f;
        float height = 1.4f + 0.35f * std::sin(seconds * 9.0f + phase) - 0.3f * static_cast<float>(tongue == 1);
        float width = 0.9f - 0.15f * static_cast<float>(tongue);
        Vector3 root = FIRE + right * (0.25f * static_cast<float>(tongue - 1));
        Vector3 sway = right * (0.15f * std::sin(seconds * 5.0f + phase));
        Vector3 corners[4] = {root - right * (width / 2.0f), root + right * (width / 2.0f), root + right * (width / 2.0f) + sway + Vector3{0.0f, height, 0.0f},
                              root - right * (width / 2.0f) + sway + Vector3{0.0f, height, 0.0f}};
        constexpr float TEXTURE_CORNERS[4][2] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
        glColor4f(1.0f, 1.0f, 1.0f, 0.9f);
        for (int corner = 0; corner < 4; corner++) {
            glTexCoord2f(TEXTURE_CORNERS[corner][0], TEXTURE_CORNERS[corner][1]);
            glVertex3f(corners[corner].x, corners[corner].y, corners[corner].z);
        }
    }
    glEnd();
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

// Draws the scene with the current framebuffer and viewport: the floor and stonework lit by the fire and the dusk sky,
// fogged into the distance, then the flames.
void DrawScene(const Scene &scene, const Matrix4 &view, float seconds)
{
    glClearColor(DUSK[0], DUSK[1], DUSK[2], DUSK[3]);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glFrustum(-HALF_WIDTH * NEAR_DISTANCE, HALF_WIDTH * NEAR_DISTANCE, -HALF_HEIGHT * NEAR_DISTANCE, HALF_HEIGHT * NEAR_DISTANCE, NEAR_DISTANCE,
              FAR_DISTANCE);
    glMatrixMode(GL_MODELVIEW);
    glLoadMatrixf(view.Data());
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);

    // The fire's warm light, flickering, and a cold light from the sky.
    float flicker = Flicker(seconds);
    const GLfloat firePosition[4] = {FIRE.x, FIRE.y + 0.6f, FIRE.z, 1.0f};
    const GLfloat fireColour[4] = {0.95f * flicker, 0.5f * flicker, 0.2f * flicker, 1.0f};
    static const GLfloat SKY_DIRECTION[4] = {-0.3f, 1.0f, 0.4f, 0.0f};
    static const GLfloat SKY_COLOUR[4] = {0.16f, 0.18f, 0.32f, 1.0f};
    static const GLfloat AMBIENT[4] = {0.1f, 0.09f, 0.14f, 1.0f};
    glLightfv(GL_LIGHT0, GL_POSITION, firePosition);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, fireColour);
    glLightf(GL_LIGHT0, GL_CONSTANT_ATTENUATION, 0.6f);
    glLightf(GL_LIGHT0, GL_QUADRATIC_ATTENUATION, 0.04f);
    glLightfv(GL_LIGHT1, GL_POSITION, SKY_DIRECTION);
    glLightfv(GL_LIGHT1, GL_DIFFUSE, SKY_COLOUR);
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, AMBIENT);
    glEnable(GL_LIGHT0);
    glEnable(GL_LIGHT1);
    glEnable(GL_LIGHTING);
    glEnable(GL_COLOR_MATERIAL);
    glFogi(GL_FOG_MODE, GL_LINEAR);
    glFogf(GL_FOG_START, 12.0f);
    glFogf(GL_FOG_END, 45.0f);
    glFogfv(GL_FOG_COLOR, DUSK);
    glEnable(GL_FOG);

    glColor3f(1.0f, 1.0f, 1.0f);
    glBindTexture(GL_TEXTURE_2D, scene.floorTexture);
    glEnable(GL_TEXTURE_2D);
    glCallList(scene.floorList);
    glDisable(GL_TEXTURE_2D);
    glCallList(scene.stoneList);

    glDisable(GL_LIGHTING);
    glDisable(GL_COLOR_MATERIAL);
    glDisable(GL_FOG);
    DrawFlames(scene, view, seconds);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
}

// The window depth (0 at the near plane, 1 at the far one) of a point distance in front of the camera, as glFrustum
// and the default depth range give it.
float WindowDepth(float distance)
{
    return FAR_DISTANCE * (distance - NEAR_DISTANCE) / ((FAR_DISTANCE - NEAR_DISTANCE) * distance);
}

// --- Render targets

// A colour texture with a framebuffer object drawing into it, and a depth texture when the scene draws into it. Sides
// that are not powers of two keep both linear, as a depth texture always is (a framebuffer object's buffers are both
// swizzled or both linear).
struct RenderTarget {
    GLuint colour = 0;
    GLuint depth = 0;
    GLuint framebuffer = 0;
    int width = 0;
    int height = 0;
};

// False when the GL cannot draw into it (SDL_GetError says why). Made at start-up: making GPU memory mid-frame stalls.
bool MakeRenderTarget(RenderTarget &target, int width, int height, bool withDepth)
{
    target.width = width;
    target.height = height;
    // BGRA, the GPU's own order: given as RGBA, the first draw into it would convert it on the CPU.
    target.colour = MakeTexture(width, height, GL_RGBA8, GL_BGRA, GL_UNSIGNED_BYTE, nullptr, false);
    glGenFramebuffersEXT(1, &target.framebuffer);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, target.framebuffer);
    glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_2D, target.colour, 0);
    if (withDepth) {
        // Read without a compare: the depth's top 8 bits as alpha, nearest so neighbouring depths are not mixed.
        target.depth = MakeTexture(width, height, GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr, false);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_TEXTURE_2D, target.depth, 0);
    }
    GLenum status = glCheckFramebufferStatusEXT(GL_FRAMEBUFFER_EXT);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE_EXT)
        return SDL_SetError("framebuffer object %dx%d incomplete (0x%04X)", width, height, status);
    return true;
}

// Starts a flat pass into target (the screen for nullptr): its whole viewport, in units of 0 to 1 across and up.
void BeginFlatPass(const RenderTarget *target)
{
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, target != nullptr ? target->framebuffer : 0);
    glViewport(0, 0, target != nullptr ? target->width : WIDTH, target != nullptr ? target->height : HEIGHT);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, 1.0, 0.0, 1.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

// Binds textures to units 0 up and enables 2D texturing on those units only; unit 0 stays the active one.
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

// A quad over the whole viewport; unit u's texture coordinates are moved by offsets[u] (in 0-1 units of its texture).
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

// --- Register combiners

// One input of a combiner: a register, its mapping and the part of it read (GL_RGB, GL_ALPHA or GL_BLUE).
struct CombinerInput {
    GLenum input;
    GLenum mapping;
    GLenum usage;
};

CombinerInput Color(GLenum input, GLenum mapping = GL_UNSIGNED_IDENTITY_NV)
{
    return CombinerInput{input, mapping, GL_RGB};
}

CombinerInput Alpha(GLenum input, GLenum mapping = GL_UNSIGNED_IDENTITY_NV)
{
    return CombinerInput{input, mapping, GL_ALPHA};
}

// 0 and 1 for the colour and the alpha portions.
const CombinerInput ZERO_COLOR = Color(GL_ZERO);
const CombinerInput ONE_COLOR = Color(GL_ZERO, GL_UNSIGNED_INVERT_NV);
const CombinerInput ZERO_ALPHA = Alpha(GL_ZERO);
const CombinerInput ONE_ALPHA = Alpha(GL_ZERO, GL_UNSIGNED_INVERT_NV);

// General combiner stage's portion (GL_RGB or GL_ALPHA): output = scale x (a x b + c x d).
void SetSum(GLenum stage, GLenum portion, CombinerInput a, CombinerInput b, CombinerInput c, CombinerInput d, GLenum output, GLenum scale)
{
    const CombinerInput inputs[4] = {a, b, c, d};
    for (int variable = 0; variable < 4; variable++) {
        glCombinerInputNV(stage, portion, static_cast<GLenum>(GL_VARIABLE_A_NV + variable), inputs[variable].input, inputs[variable].mapping,
                          inputs[variable].usage);
    }
    glCombinerOutputNV(stage, portion, GL_DISCARD_NV, GL_DISCARD_NV, output, scale, GL_NONE, GL_FALSE, GL_FALSE, GL_FALSE);
}

// A portion whose results are not kept.
void SetUnused(GLenum stage, GLenum portion)
{
    glCombinerOutputNV(stage, portion, GL_DISCARD_NV, GL_DISCARD_NV, GL_DISCARD_NV, GL_NONE, GL_NONE, GL_FALSE, GL_FALSE, GL_FALSE);
}

// The final combiner: colour = a x b + (1 - a) x c + d, alpha = g.
void SetFinal(CombinerInput a, CombinerInput b, CombinerInput c, CombinerInput d, CombinerInput g)
{
    const CombinerInput inputs[4] = {a, b, c, d};
    for (int variable = 0; variable < 4; variable++)
        glFinalCombinerInputNV(static_cast<GLenum>(GL_VARIABLE_A_NV + variable), inputs[variable].input, inputs[variable].mapping, inputs[variable].usage);
    glFinalCombinerInputNV(GL_VARIABLE_E_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glFinalCombinerInputNV(GL_VARIABLE_F_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glFinalCombinerInputNV(GL_VARIABLE_G_NV, g.input, g.mapping, g.usage);
}

// The average of units 0 to 3: (t0 + t1) / 2 and (t2 + t3) / 2, then the half of their sum.
void SetAverageOfFourUnits()
{
    glCombinerParameteriNV(GL_NUM_GENERAL_COMBINERS_NV, 3);
    SetSum(GL_COMBINER0_NV, GL_RGB, Color(GL_TEXTURE0_ARB), ONE_COLOR, Color(GL_TEXTURE1_ARB), ONE_COLOR, GL_SPARE0_NV, GL_SCALE_BY_ONE_HALF_NV);
    SetUnused(GL_COMBINER0_NV, GL_ALPHA);
    SetSum(GL_COMBINER1_NV, GL_RGB, Color(GL_TEXTURE2_ARB), ONE_COLOR, Color(GL_TEXTURE3_ARB), ONE_COLOR, GL_SPARE1_NV, GL_SCALE_BY_ONE_HALF_NV);
    SetUnused(GL_COMBINER1_NV, GL_ALPHA);
    SetSum(GL_COMBINER2_NV, GL_RGB, Color(GL_SPARE0_NV), ONE_COLOR, Color(GL_SPARE1_NV), ONE_COLOR, GL_SPARE0_NV, GL_SCALE_BY_ONE_HALF_NV);
    SetUnused(GL_COMBINER2_NV, GL_ALPHA);
    SetFinal(ZERO_COLOR, ZERO_COLOR, ZERO_COLOR, Color(GL_SPARE0_NV), ONE_ALPHA);
}

// --- Depth of field

// Shrinks the scene into small, a quarter of its width and height: each pixel the average of four bilinear taps, one
// texel off its centre diagonally, so of the 4 x 4 scene texels under it.
void ShrinkPass(const RenderTarget &scene, const RenderTarget &small)
{
    BeginFlatPass(&small);
    BindUnits({scene.colour, scene.colour, scene.colour, scene.colour});
    SetAverageOfFourUnits();
    glEnable(GL_REGISTER_COMBINERS_NV);
    float x = 1.0f / static_cast<float>(scene.width);
    float y = 1.0f / static_cast<float>(scene.height);
    DrawViewportQuad({{{-x, -y}, {x, -y}, {-x, y}, {x, y}}});
    glDisable(GL_REGISTER_COMBINERS_NV);
}

// Blurs from into to along (stepX, stepY), in texels: four bilinear taps at -2.5, -0.5, 0.5 and 2.5 steps, each the
// average of two texels, so seven texels in all.
void BlurPass(const RenderTarget &from, const RenderTarget &to, float stepX, float stepY)
{
    BeginFlatPass(&to);
    BindUnits({from.colour, from.colour, from.colour, from.colour});
    SetAverageOfFourUnits();
    glEnable(GL_REGISTER_COMBINERS_NV);
    float x = stepX / static_cast<float>(from.width);
    float y = stepY / static_cast<float>(from.height);
    DrawViewportQuad({{{-2.5f * x, -2.5f * y}, {-0.5f * x, -0.5f * y}, {0.5f * x, 0.5f * y}, {2.5f * x, 2.5f * y}}});
    glDisable(GL_REGISTER_COMBINERS_NV);
}

// Mixes the sharp scene and the blurred one into target (the screen for nullptr) by each pixel's distance from the
// focus, in window depth: the blur amount is 16 x (depth - focus) behind the focus and 8 x (focus - depth) in front of
// it, at most 1, so it grows as fast in front as behind in the scene's units (depth is crowded towards the far plane).
// focusOnly shows the blur amount in grey instead.
void FocusPass(const RenderTarget &scene, const RenderTarget &blurred, const RenderTarget *target, float focusDepth, bool focusOnly)
{
    BeginFlatPass(target);
    BindUnits({scene.colour, scene.depth, blurred.colour});
    const GLfloat focus[4] = {focusDepth, focusDepth, focusDepth, focusDepth};
    glCombinerParameterfvNV(GL_CONSTANT_COLOR0_NV, focus);
    glCombinerParameteriNV(GL_NUM_GENERAL_COMBINERS_NV, 2);
    // 0: behind the focus 4 x (depth - focus) in spare 0's colour, in front 2 x (focus - depth) in its alpha; each is
    // negative on the other side.
    SetSum(GL_COMBINER0_NV, GL_RGB, Alpha(GL_TEXTURE1_ARB), ONE_COLOR, Color(GL_CONSTANT_COLOR0_NV, GL_SIGNED_NEGATE_NV), ONE_COLOR, GL_SPARE0_NV,
           GL_SCALE_BY_FOUR_NV);
    SetSum(GL_COMBINER0_NV, GL_ALPHA, Alpha(GL_TEXTURE1_ARB, GL_SIGNED_NEGATE_NV), ONE_ALPHA, Alpha(GL_CONSTANT_COLOR0_NV), ONE_ALPHA, GL_SPARE0_NV,
           GL_SCALE_BY_TWO_NV);
    // 1: the positive one of the two (the unsigned mapping clamps the other to 0), x 4: the blur amount.
    SetSum(GL_COMBINER1_NV, GL_RGB, Color(GL_SPARE0_NV), ONE_COLOR, Alpha(GL_SPARE0_NV), ONE_COLOR, GL_SPARE0_NV, GL_SCALE_BY_FOUR_NV);
    SetUnused(GL_COMBINER1_NV, GL_ALPHA);
    // Final: blurred x amount + sharp x (1 - amount).
    if (focusOnly)
        SetFinal(ZERO_COLOR, ZERO_COLOR, ZERO_COLOR, Color(GL_SPARE0_NV), ONE_ALPHA);
    else
        SetFinal(Color(GL_SPARE0_NV), Color(GL_TEXTURE2_ARB), Color(GL_TEXTURE0_ARB), ZERO_COLOR, ONE_ALPHA);
    glEnable(GL_REGISTER_COMBINERS_NV);
    DrawViewportQuad({});
    glDisable(GL_REGISTER_COMBINERS_NV);
}

// --- Heat haze and the screen

// Copies picture onto the screen as it is.
void CopyPass(const RenderTarget &picture)
{
    BeginFlatPass(nullptr);
    BindUnits({picture.colour});
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    DrawViewportQuad({});
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
}

// The point's place on the screen, 0 to 1 across and up.
xodk::math::Vector2 ProjectToScreen(const Matrix4 &view, Vector3 point)
{
    Vector3 eye = xodk::math::TransformPoint(view, point);
    float x = eye.x / -eye.z / HALF_WIDTH;
    float y = eye.y / -eye.z / HALF_HEIGHT;
    return xodk::math::Vector2{0.5f + 0.5f * x, 0.5f + 0.5f * y};
}

// Draws the shimmering air above the fire over the screen, from picture (what the screen shows): a quad standing over
// the flames, facing the camera, reads picture at its own place moved by the scrolling offsets, and fades out at its
// edges (the mask's alpha, blended).
void HazePass(const RenderTarget &picture, const Matrix4 &view, GLuint offsets, GLuint mask, float seconds)
{
    BeginFlatPass(nullptr);
    BindUnits({offsets, picture.colour, mask});
    // The texture shader: unit 0's offsets move unit 1's read, unit 2 is read as it is, unit 3 is off.
    glEnable(GL_TEXTURE_SHADER_NV);
    const GLenum operations[4] = {GL_TEXTURE_2D, GL_OFFSET_TEXTURE_2D_NV, GL_TEXTURE_2D, GL_NONE};
    for (int unit = 0; unit < 4; unit++) {
        glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + unit));
        glTexEnvi(GL_TEXTURE_SHADER_NV, GL_SHADER_OPERATION_NV, operations[unit]);
    }
    glActiveTexture(GL_TEXTURE1);
    glTexEnvi(GL_TEXTURE_SHADER_NV, GL_PREVIOUS_TEXTURE_INPUT_NV, GL_TEXTURE0_ARB);
    // The picture is linear (not a power of two), so its offset read is in texels.
    const GLfloat offsetMatrix[4] = {HAZE_STRENGTH, 0.0f, 0.0f, HAZE_STRENGTH};
    glTexEnvfv(GL_TEXTURE_SHADER_NV, GL_OFFSET_TEXTURE_MATRIX_NV, offsetMatrix);
    glActiveTexture(GL_TEXTURE0);

    // The combiners: the moved picture, its alpha the mask's x the vertex alpha (the fire's flicker).
    glCombinerParameteriNV(GL_NUM_GENERAL_COMBINERS_NV, 1);
    SetSum(GL_COMBINER0_NV, GL_RGB, Color(GL_TEXTURE1_ARB), ONE_COLOR, ZERO_COLOR, ZERO_COLOR, GL_SPARE0_NV, GL_NONE);
    SetSum(GL_COMBINER0_NV, GL_ALPHA, Alpha(GL_TEXTURE2_ARB), Alpha(GL_PRIMARY_COLOR_NV), ZERO_ALPHA, ZERO_ALPHA, GL_SPARE0_NV, GL_NONE);
    SetFinal(ZERO_COLOR, ZERO_COLOR, ZERO_COLOR, Color(GL_SPARE0_NV), Alpha(GL_SPARE0_NV));
    glEnable(GL_REGISTER_COMBINERS_NV);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    // The quad's corners on the screen, its offsets scrolling upwards as hot air rises.
    Vector3 right{view.columns[0].x, view.columns[1].x, view.columns[2].x};
    Vector3 up{0.0f, 1.0f, 0.0f};
    Vector3 base = FIRE + Vector3{0.0f, 0.1f, 0.0f};
    const Vector3 corners[4] = {base - right * (HAZE_WIDTH / 2.0f), base + right * (HAZE_WIDTH / 2.0f), base + right * (HAZE_WIDTH / 2.0f) + up * HAZE_HEIGHT,
                                base - right * (HAZE_WIDTH / 2.0f) + up * HAZE_HEIGHT};
    constexpr float MASK_CORNERS[4][2] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
    float scroll = -seconds * 0.6f;
    float sway = 0.05f * std::sin(seconds * 0.7f);
    glColor4f(1.0f, 1.0f, 1.0f, std::min(0.85f * Flicker(seconds), 1.0f));
    glBegin(GL_QUADS);
    for (int corner = 0; corner < 4; corner++) {
        xodk::math::Vector2 screen = ProjectToScreen(view, corners[corner]);
        glMultiTexCoord2f(GL_TEXTURE0, MASK_CORNERS[corner][0] * 0.8f + sway, MASK_CORNERS[corner][1] * 1.2f + scroll);
        glMultiTexCoord2f(GL_TEXTURE1, screen.x, screen.y);
        glMultiTexCoord2f(GL_TEXTURE2, MASK_CORNERS[corner][0], MASK_CORNERS[corner][1]);
        glVertex2f(screen.x, screen.y);
    }
    glEnd();
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
    glDisable(GL_BLEND);
    glDisable(GL_REGISTER_COMBINERS_NV);
    glDisable(GL_TEXTURE_SHADER_NV);
}

// --- Timing

// Each pass's GPU time: on a timed frame, the GPU is waited for (glFinish) before the frame and after each pass, and the
// time since the last wait is that pass's. Untimed frames wait for nothing.
struct PassClock {
    std::array<uint64_t, static_cast<size_t>(Pass::COUNT)> nanoseconds{};
    std::array<int, static_cast<size_t>(Pass::COUNT)> frames{};
    bool timing = false;
    uint64_t last = 0;
};

void StartFrame(PassClock &clock, bool timing)
{
    clock.timing = timing;
    if (!timing)
        return;
    glFinish();
    clock.last = SDL_GetTicksNS();
}

void EndPass(PassClock &clock, Pass pass)
{
    if (!clock.timing)
        return;
    glFinish();
    uint64_t now = SDL_GetTicksNS();
    clock.nanoseconds[static_cast<size_t>(pass)] += now - clock.last;
    clock.frames[static_cast<size_t>(pass)]++;
    clock.last = now;
}

// "scene 1.20   blur 0.31 ...": each pass from first up to (not including) end that ran, its average milliseconds.
std::string DescribePassTimes(const PassClock &clock, Pass first = Pass::SCENE, Pass end = Pass::COUNT)
{
    std::string text;
    for (auto pass = static_cast<size_t>(first); pass < static_cast<size_t>(end); pass++) {
        if (clock.frames[pass] == 0)
            continue;
        char part[32];
        double milliseconds = static_cast<double>(clock.nanoseconds[pass]) / clock.frames[pass] / 1e6;
        std::snprintf(part, sizeof(part), "%s%s %.2f", text.empty() ? "" : "   ", PASS_NAMES[pass], milliseconds);
        text += part;
    }
    return text;
}

// --- The panel

// The panel at the screen's top left and the buttons along the bottom, in logical units (ui::GetScreenArea).
constexpr float PANEL_LEFT = 24;
constexpr float PANEL_TOP = 20;
constexpr float PANEL_WIDTH = 330;
constexpr float ROW_HEIGHT = 20;
constexpr float VALUE_LEFT = 140;
constexpr float HINTS_FROM_BOTTOM = 32;

// What the panel shows besides the settings: the last second's frames and its pass times, as DescribePassTimes words
// them (empty while nothing is measured yet).
struct Measurements {
    int framesLastSecond = 0;
    std::string firstPasses;
    std::string otherPasses;
};

// A row's name at the left and a switch after it.
void DrawSwitchRow(ui::Panel &panel, const char *name, bool on, bool usable)
{
    const ui::Theme &theme = ui::GetTheme();
    ui::DrawText(panel.x, panel.y + 2, name, usable ? theme.text : theme.dimText);
    ui::DrawSwitch(panel.x + VALUE_LEFT, panel.y, on, false, usable);
    panel.y += ROW_HEIGHT;
}

// The effects and the blur amount as switches, the focus on a slider, the frame rate and each pass's GPU time in a panel, drawn
// over the frame with XODK UI, and the buttons along the bottom.
void DrawPanel(bool depthOfField, bool heatHaze, bool focusOnly, float focusDistance, const Measurements &measurements)
{
    const ui::Theme &theme = ui::GetTheme();
    ui::Rect screen = ui::GetScreenArea();
    ui::Panel panel = ui::DrawPanel(ui::Rect{PANEL_LEFT, PANEL_TOP, PANEL_WIDTH, 4 * ROW_HEIGHT + 56});
    panel.y += 6;
    char text[64];
    std::snprintf(text, sizeof(text), "%d fps", measurements.framesLastSecond);
    ui::DrawText(panel.x + panel.width - ui::MeasureText(text), panel.y + 2, text, theme.accentLight);
    DrawSwitchRow(panel, "Depth of field", depthOfField, true);
    DrawSwitchRow(panel, "Heat haze", heatHaze, true);
    // The focus on a slider that moves as evenly as the stick moves it (by a share of the distance), its value after it.
    ui::DrawText(panel.x, panel.y + 2, "Focus", depthOfField ? theme.text : theme.dimText);
    std::snprintf(text, sizeof(text), "%.1f m", static_cast<double>(focusDistance));
    float valueWidth = ui::MeasureText("00.0 m");
    float fraction = std::log(focusDistance / MINIMUM_FOCUS) / std::log(MAXIMUM_FOCUS / MINIMUM_FOCUS);
    ui::DrawSlider(ui::Rect{panel.x + VALUE_LEFT, panel.y, panel.width - VALUE_LEFT - valueWidth - 12, 12}, fraction, false, depthOfField);
    ui::DrawText(panel.x + panel.width - valueWidth, panel.y + 2, text, depthOfField ? theme.text : theme.dimText);
    panel.y += ROW_HEIGHT;
    DrawSwitchRow(panel, "Blur amount", focusOnly, depthOfField);
    ui::DrawPanelSection(panel, "GPU ms");
    ui::DrawText(panel.x, panel.y, measurements.firstPasses.empty() ? "measuring" : measurements.firstPasses, theme.text);
    ui::DrawText(panel.x, panel.y + 12, measurements.otherPasses, theme.text);
    ui::DrawHints(PANEL_LEFT, screen.h - HINTS_FROM_BOTTOM,
                  {{ui::GamepadGlyph(Button::A), "EFFECTS"},
                   {ui::ArrowGlyph(ui::ButtonShape::UP_DOWN), "FOCUS"},
                   {ui::GamepadGlyph(Button::X), "BLUR AMOUNT"}});
}

// Shows what failed and its reason in a message box (answered with A), or on the debug screen without SDL's video.
int Fail(const char *what)
{
    std::string message = what;
    if (*SDL_GetError() != '\0')
        message += std::string(": ") + SDL_GetError();
    std::printf("gl_post_effects: %s\n", message.c_str());
    if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "GL Post Effects", message.c_str(), nullptr) &&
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
    // The window needs no depth buffer: the scene draws into its own.
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
    SDL_Window *window = SDL_CreateWindow("GL Post Effects", WIDTH, HEIGHT, SDL_WINDOW_OPENGL);
    SDL_GLContext context = window != nullptr ? SDL_GL_CreateContext(window) : nullptr;
    if (context == nullptr)
        return Fail("OpenGL context");
    SDL_GL_SetSwapInterval(1);

    Scene scene;
    BuildScene(scene);
    GLuint hazeOffsets = MakeHazeOffsets();
    GLuint hazeMask = MakeHazeMask();
    RenderTarget sceneTarget;
    RenderTarget composed;
    RenderTarget smallA;
    RenderTarget smallB;
    if (!MakeRenderTarget(sceneTarget, WIDTH, HEIGHT, true) || !MakeRenderTarget(composed, WIDTH, HEIGHT, false) ||
        !MakeRenderTarget(smallA, SMALL_WIDTH, SMALL_HEIGHT, false) || !MakeRenderTarget(smallB, SMALL_WIDTH, SMALL_HEIGHT, false))
        return Fail("Render target");
    // The panel and the buttons are XODK UI's widgets over the OpenGL frame: the window's swap shows them.
    if (!ui::OpenOverlay())
        std::printf("gl_post_effects: the widgets did not open\n");

    SDL_Gamepad *gamepad = nullptr;
    Effects effects = Effects::BOTH;
    bool focusOnly = false;
    float focusDistance = 11.0f;
    PassClock clock;
    // The last second's frames and pass times, as the panel shows them.
    Measurements measurements;
    Uint64 start = SDL_GetTicks();
    Uint64 previous = start;
    Uint64 secondStart = start;
    int frames = 0;
    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) {
                running = false;
            } else if (event.type == SDL_EVENT_GAMEPAD_ADDED && gamepad == nullptr) {
                gamepad = SDL_OpenGamepad(event.gdevice.which);
            } else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH) {
                effects = static_cast<Effects>((static_cast<int>(effects) + 1) % static_cast<int>(Effects::COUNT));
                clock = PassClock{};
                measurements.firstPasses.clear();
                measurements.otherPasses.clear();
            } else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_WEST) {
                focusOnly = !focusOnly;
            } else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_BACK) {
                running = false;
            }
        }
        Uint64 now = SDL_GetTicks();
        float elapsed = static_cast<float>(now - previous) / 1000.0f;
        previous = now;
        float seconds = static_cast<float>(now - start) / 1000.0f;
        if (gamepad != nullptr) {
            float stick = static_cast<float>(SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTY)) / -32767.0f;
            if (std::abs(stick) < 0.25f)
                stick = 0.0f;
            if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_UP))
                stick = 1.0f;
            if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_DOWN))
                stick = -1.0f;
            // Faster far off, where depth changes slowly.
            if (stick != 0.0f)
                focusDistance = std::clamp(focusDistance * (1.0f + stick * elapsed), MINIMUM_FOCUS, MAXIMUM_FOCUS);
        }
        bool depthOfField = effects == Effects::DEPTH_OF_FIELD || effects == Effects::BOTH;
        bool heatHaze = effects == Effects::HEAT_HAZE || effects == Effects::BOTH;
        Matrix4 view = CameraView(seconds);

        StartFrame(clock, frames % TIMED_FRAME_INTERVAL == 0);
        glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, sceneTarget.framebuffer);
        glViewport(0, 0, WIDTH, HEIGHT);
        DrawScene(scene, view, seconds);
        EndPass(clock, Pass::SCENE);
        // The picture the haze reads: the scene, or the depth of field's result when both run.
        const RenderTarget *picture = &sceneTarget;
        if (depthOfField) {
            ShrinkPass(sceneTarget, smallA);
            EndPass(clock, Pass::SHRINK);
            BlurPass(smallA, smallB, 1.0f, 0.0f);
            BlurPass(smallB, smallA, 0.0f, 1.0f);
            EndPass(clock, Pass::BLUR);
            FocusPass(sceneTarget, smallA, heatHaze ? &composed : nullptr, WindowDepth(focusDistance), focusOnly);
            EndPass(clock, Pass::FOCUS);
            picture = &composed;
        }
        if (!depthOfField || heatHaze) {
            CopyPass(*picture);
            EndPass(clock, Pass::COPY);
        }
        if (heatHaze) {
            HazePass(*picture, view, hazeOffsets, hazeMask, seconds);
            EndPass(clock, Pass::HAZE);
        }
        // The passes leave texture units on: the next frame's scene starts with every unit off.
        BindUnits({});
        ui::BeginFrame();
        DrawPanel(depthOfField, heatHaze, focusOnly, focusDistance, measurements);
        ui::EndFrame();
        SDL_GL_SwapWindow(window);

        frames++;
        if (now - secondStart >= 1000) {
            measurements.firstPasses = DescribePassTimes(clock, Pass::SCENE, Pass::FOCUS);
            measurements.otherPasses = DescribePassTimes(clock, Pass::FOCUS);
            measurements.framesLastSecond = frames;
            std::printf("gl_post_effects: %d frames a second, %s, GPU ms: %s, GL error 0x%04X\n", frames, DescribeEffects(effects),
                        DescribePassTimes(clock).c_str(), glGetError());
            secondStart = now;
            frames = 0;
            clock = PassClock{};
        }
    }
    ui::Close();
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
