// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The OpenGL fixed-function tests (one small scene per state group, the fog sweep, point sprites), through SDL_GL_*:
// lighting (directional, point and spot lights, attenuation, specular, colour material, eight lights, two-sided
// lighting, normalisation), fog (linear, exp and exp2 over a sweep of distances; planar, absolute and radial distances;
// the fog coordinate), texture coordinate generation, clip planes, polygon modes, offset and stipple, the stencil test
// with two faces, blending (functions, equations, the constant colour, separate functions), the alpha test, the logic
// operation, points (size, parameters, sprites), lines, the shade model, the colour sum and the state queries. Each
// scene is drawn into the back buffer and read back pixel by pixel.
//
// One line per check goes to the debug output, so a console run's serial log is the result:
//     gl_state: PASS|FAIL <group>: <check> (<what was read>)
// A check xemu is known to get wrong (it lacks two-sided lighting, polygon stipple, logic operations and wide lines,
// and runs point sprites' t upwards) prints DEVIATION instead of FAIL when it fails; on a console it must print PASS.
// "gl_state: running <group>" comes before each group, so a GPU halt names it; "gl_state: done, P passed, F failed, D
// deviations" ends the run. Texture coordinates are seen without textures through texture stages in PASS_THROUGH mode
// (a pixel setup sent over GL's state, as tests/gl_hw_probe does, with the stage enabled: tests/gl_texgen_probe). The
// title then keeps drawing a lit scene for a screenshot.
// While the checks run the display shows the status screen (tests/common/test_status.hpp) in place of the GPU's frames;
// the frames drawn afterwards carry the status's name, counts and verdict at the top.

#include <GL/gl.h>
#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <utility>
#include <xodk.hpp>

#include "test_status.hpp"

namespace status = tests::status;
using namespace xodk::graphics;
using xodk::math::Vector3;

namespace {

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;

// The texture a coordinate stage is enabled with: 4 x 4 x 4 bytes in a 128-byte aligned block; its seven methods.
constexpr size_t STAGE_TEXTURE_BYTES = 128;
constexpr size_t STAGE_TEXTURE_ALIGNMENT = 128;
constexpr size_t STAGE_ENABLE_WORDS = 7 * 2;

int passed = 0;
int failed = 0;
int deviations = 0;

// The group the checks report under.
const char *currentGroup = "";

void BeginGroup(const char *group)
{
    currentGroup = group;
    std::printf("gl_state: running %s\n", group);
    status::Begin("%s", group);
}

void Report(bool ok, const char *check, const char *detail = "")
{
    if (ok)
        passed++;
    else
        failed++;
    status::Report(ok ? status::Verdict::PASS : status::Verdict::FAIL, "gl_state: %s %s: %s (%s)\n", ok ? "PASS" : "FAIL", currentGroup, check, detail);
}

// A check xemu gets wrong: a failure is a deviation, not a failure (gap names what xemu lacks).
void ReportXemuGap(bool ok, const char *check, const char *detail, const char *gap)
{
    if (ok) {
        passed++;
        status::Report(status::Verdict::PASS, "gl_state: PASS %s: %s (%s)\n", currentGroup, check, detail);
        return;
    }
    deviations++;
    status::Report(status::Verdict::DEVIATION, "gl_state: DEVIATION %s: %s (%s; xemu %s)\n", currentGroup, check, detail, gap);
}

// --- Reading pixels back

struct Pixel {
    int red;
    int green;
    int blue;
    int alpha;
};

// The back buffer's pixel at GL window coordinates (origin bottom left), once the GPU has drawn everything.
Pixel PixelAt(int x, int y)
{
    const auto *pixels = reinterpret_cast<const volatile uint32_t *>(gpu::GetBackBuffer());
    uint32_t pitch = gpu::GetFramebufferPitch() / sizeof(uint32_t);
    uint32_t value = pixels[static_cast<uint32_t>(HEIGHT - 1 - y) * pitch + static_cast<uint32_t>(x)];
    return Pixel{static_cast<int>((value >> 16) & 0xFF), static_cast<int>((value >> 8) & 0xFF), static_cast<int>(value & 0xFF),
                 static_cast<int>(value >> 24)};
}

bool Near(int value, int expected, int tolerance)
{
    return std::abs(value - expected) <= tolerance;
}

// A colour expected at (x, y); a channel of -1 is not checked.
bool PixelMatches(const Pixel &pixel, int red, int green, int blue, int tolerance)
{
    return (red < 0 || Near(pixel.red, red, tolerance)) && (green < 0 || Near(pixel.green, green, tolerance))
           && (blue < 0 || Near(pixel.blue, blue, tolerance));
}

void Describe(char *detail, size_t size, int x, int y, const Pixel &pixel, int red, int green, int blue)
{
    std::snprintf(detail, size, "(%d, %d) is %d %d %d, expected %d %d %d", x, y, pixel.red, pixel.green, pixel.blue, red, green, blue);
}

void CheckPixel(const char *check, int x, int y, int red, int green, int blue, int tolerance = 4)
{
    Pixel pixel = PixelAt(x, y);
    char detail[112];
    Describe(detail, sizeof(detail), x, y, pixel, red, green, blue);
    Report(PixelMatches(pixel, red, green, blue, tolerance), check, detail);
}

void CheckPixelXemuGap(const char *check, int x, int y, int red, int green, int blue, const char *gap)
{
    Pixel pixel = PixelAt(x, y);
    char detail[112];
    Describe(detail, sizeof(detail), x, y, pixel, red, green, blue);
    // Sprite coordinates are checked loosely (they vary across the pixel's neighbours); other values tightly.
    int tolerance = red < 0 || blue < 0 ? 16 : 4;
    ReportXemuGap(PixelMatches(pixel, red, green, blue, tolerance), check, detail, gap);
}

bool IsBlack(const Pixel &pixel)
{
    return pixel.red < 16 && pixel.green < 16 && pixel.blue < 16;
}

// Whether a pixel within radius of (x, y) is not black (an edge or point whose exact pixel the rounding decides).
bool AnyDrawnNear(int x, int y, int radius)
{
    for (int dy = -radius; dy <= radius; dy++) {
        for (int dx = -radius; dx <= radius; dx++) {
            if (!IsBlack(PixelAt(x + dx, y + dy)))
                return true;
        }
    }
    return false;
}

int Channel(double value)
{
    return static_cast<int>(std::lround(std::clamp(value, 0.0, 1.0) * 255.0));
}

// --- The scene's frame

// Window coordinates: x 0 to 640, y 0 to 480 (up), eye z from -zNear to -zFar.
void UseWindowProjection(double zNear = -1.0, double zFar = 1.0)
{
    glViewport(0, 0, WIDTH, HEIGHT);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, WIDTH, 0.0, HEIGHT, zNear, zFar);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

void ClearTo(float red, float green, float blue, float alpha = 1.0f)
{
    glClearColor(red, green, blue, alpha);
    glClearStencil(0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
}

void ClearToBlack()
{
    ClearTo(0.0f, 0.0f, 0.0f);
}

// A counter-clockwise (front-facing) quad at depth z with the current normal and colours; clockwise when reversed.
void DrawQuad(float x0, float y0, float x1, float y1, float z = 0.0f, bool clockwise = false)
{
    glBegin(GL_QUADS);
    if (clockwise) {
        glVertex3f(x0, y0, z);
        glVertex3f(x0, y1, z);
        glVertex3f(x1, y1, z);
        glVertex3f(x1, y0, z);
    } else {
        glVertex3f(x0, y0, z);
        glVertex3f(x1, y0, z);
        glVertex3f(x1, y1, z);
        glVertex3f(x0, y1, z);
    }
    glEnd();
}

void DrawFullScreen(float z = 0.0f)
{
    DrawQuad(0.0f, 0.0f, WIDTH, HEIGHT, z);
}

// A 9 x 9 quad centred on pixel (x, y): lighting and texture coordinates are computed per vertex, so a value checked at
// a pixel is drawn with vertices close to it.
void DrawPatch(int x, int y, float z = 0.0f)
{
    auto centreX = static_cast<float>(x) + 0.5f;
    auto centreY = static_cast<float>(y) + 0.5f;
    DrawQuad(centreX - 4.5f, centreY - 4.5f, centreX + 4.5f, centreY + 4.5f, z);
}

// Every state the scenes change, back to GL's initial values; GL sends all of it with the next command.
void ResetState()
{
    static const GLenum CAPABILITIES[] = {
        GL_LIGHTING, GL_LIGHT0, GL_LIGHT1, GL_LIGHT2, GL_LIGHT3, GL_LIGHT4, GL_LIGHT5, GL_LIGHT6, GL_LIGHT7, GL_COLOR_MATERIAL, GL_COLOR_SUM,
        GL_FOG, GL_TEXTURE_GEN_S, GL_TEXTURE_GEN_T, GL_TEXTURE_GEN_R, GL_TEXTURE_GEN_Q, GL_CLIP_PLANE0, GL_CLIP_PLANE1, GL_CLIP_PLANE2,
        GL_CLIP_PLANE3, GL_CLIP_PLANE4, GL_CLIP_PLANE5, GL_POLYGON_OFFSET_FILL, GL_POLYGON_OFFSET_LINE, GL_POLYGON_OFFSET_POINT,
        GL_POLYGON_STIPPLE, GL_STENCIL_TEST, GL_STENCIL_TEST_TWO_SIDE_EXT, GL_BLEND, GL_ALPHA_TEST, GL_COLOR_LOGIC_OP, GL_POINT_SPRITE,
        GL_POINT_SMOOTH, GL_LINE_SMOOTH, GL_LINE_STIPPLE, GL_DEPTH_TEST, GL_CULL_FACE, GL_NORMALIZE, GL_RESCALE_NORMAL,
    };
    for (GLenum capability : CAPABILITIES)
        glDisable(capability);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glShadeModel(GL_SMOOTH);
    glFrontFace(GL_CCW);
    glPointSize(1.0f);
    static const GLfloat NO_ATTENUATION[3] = {1.0f, 0.0f, 0.0f};
    glPointParameterfv(GL_POINT_DISTANCE_ATTENUATION, NO_ATTENUATION);
    glPointParameterf(GL_POINT_SIZE_MIN, 0.0f);
    glPointParameterf(GL_POINT_SIZE_MAX, 63.875f);
    glLineWidth(1.0f);
    glPolygonOffset(0.0f, 0.0f);
    glBlendFunc(GL_ONE, GL_ZERO);
    glBlendEquation(GL_FUNC_ADD);
    for (GLenum face : {GL_BACK, GL_FRONT}) {
        glActiveStencilFaceEXT(face);
        glStencilFunc(GL_ALWAYS, 0, ~0u);
        glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
        glStencilMask(~0u);
    }
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glLightModeli(GL_LIGHT_MODEL_TWO_SIDE, GL_FALSE);
    glLightModeli(GL_LIGHT_MODEL_COLOR_CONTROL, GL_SINGLE_COLOR);
    glFogi(GL_FOG_COORDINATE_SOURCE, GL_FRAGMENT_DEPTH);
    glFogi(GL_FOG_DISTANCE_MODE_NV, GL_EYE_PLANE_ABSOLUTE_NV);
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
    glNormal3f(0.0f, 0.0f, 1.0f);
    glSecondaryColor3f(0.0f, 0.0f, 0.0f);
    glFogCoordf(0.0f);
    UseWindowProjection();
    gpu::InvalidateState();
}

// --- Texture coordinates seen without textures

// Pixel setups that show stage 0's or stage 3's texture coordinates (s, t, r) as the colour.
shader::PixelSetup coordinatesOfStage0;
shader::PixelSetup coordinatesOfStage3;

// The texture the coordinate stages are enabled with (GPU memory, never sampled).
void *stageTexture = nullptr;

bool PreparePassThrough()
{
    if (coordinatesOfStage0.Assemble("ps.1.1\ntexcoord t0\nmov r0, t0\n") != shader::AssembleResult::SUCCESS) {
        std::printf("gl_state: pixel setup: %s\n", coordinatesOfStage0.GetDiagnostic().message);
        return false;
    }
    if (coordinatesOfStage3.Assemble("ps.1.1\ntexcoord t3\nmov r0, t3\n") != shader::AssembleResult::SUCCESS) {
        std::printf("gl_state: pixel setup: %s\n", coordinatesOfStage3.GetDiagnostic().message);
        return false;
    }
    stageTexture = gpu::AllocateMemory(STAGE_TEXTURE_BYTES, STAGE_TEXTURE_ALIGNMENT);
    return stageTexture != nullptr;
}

// The NV2A runs a PASS_THROUGH stage only while TEXTURE_CONTROL0 enables it: a disabled stage ignores the vertices'
// coordinates and reads (0, 0, 0, 1) (the 1.6 read 0 for every generated coordinate, 2026-11-26). The enabled stage
// gets a 4 x 4 A8R8G8B8 swizzled texture it never samples, 128-byte aligned with the pitch field at 64, as the NV2A
// requires.
void EnableStageWithoutTexture(uint32_t stage, gpu::PushBuffer &push)
{
    using gpu::TextureAddress;
    using gpu::TextureFilter;
    push.SetTextureOffset(stage, gpu::PhysicalAddressOf(stageTexture))
        .SetTextureFormat(stage, 2, false, gpu::BorderSource::COLOR, 2, gpu::TextureFormat::A8R8G8B8_SWIZZLED, 1, 2, 2, 0)
        .SetTextureControl0(stage, true, 0, 0)
        .SetTexturePitch(stage, 64)
        .SetTextureImageRectangle(stage, 4, 4)
        .SetTextureFilter(stage, 0, gpu::ConvolutionKernel::GAUSSIAN_3, TextureFilter::NEAREST, TextureFilter::NEAREST, false, false, false, false)
        .SetTextureAddress(stage, TextureAddress::CLAMP_TO_EDGE, false, TextureAddress::CLAMP_TO_EDGE, false, TextureAddress::CLAMP_TO_EDGE, false,
                           false);
}

// Sends setup over GL's combiners and enables stage, which it reads: GL resends only state it changed, so the next draws
// keep them (ResetState drops them).
void ShowCoordinates(const shader::PixelSetup &setup, uint32_t stage)
{
    gpu::PushBuffer push = gpu::Reserve(shader::PixelSetup::BIND_WORDS + STAGE_ENABLE_WORDS);
    setup.Write(push);
    EnableStageWithoutTexture(stage, push);
    gpu::EndPush(push);
}

// --- Lighting

void SetMaterial(const GLfloat ambient[4], const GLfloat diffuse[4], const GLfloat specular[4], const GLfloat emission[4], GLfloat shininess)
{
    glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT, ambient);
    glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE, diffuse);
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, specular);
    glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, emission);
    glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, shininess);
}

constexpr GLfloat BLACK[4] = {0.0f, 0.0f, 0.0f, 1.0f};
constexpr GLfloat WHITE[4] = {1.0f, 1.0f, 1.0f, 1.0f};

// Light 0 as GL starts it (white, directional towards +z), no ambient light, and a material of diffuse colour only.
void UseDiffuseScene(const GLfloat diffuse[4])
{
    ResetState();
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, BLACK);
    static const GLfloat DIRECTIONAL[4] = {0.0f, 0.0f, 1.0f, 0.0f};
    glLightfv(GL_LIGHT0, GL_POSITION, DIRECTIONAL);
    glLightfv(GL_LIGHT0, GL_AMBIENT, BLACK);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, WHITE);
    glLightfv(GL_LIGHT0, GL_SPECULAR, WHITE);
    glLightf(GL_LIGHT0, GL_CONSTANT_ATTENUATION, 1.0f);
    glLightf(GL_LIGHT0, GL_LINEAR_ATTENUATION, 0.0f);
    glLightf(GL_LIGHT0, GL_QUADRATIC_ATTENUATION, 0.0f);
    glLightf(GL_LIGHT0, GL_SPOT_CUTOFF, 180.0f);
    SetMaterial(BLACK, diffuse, BLACK, BLACK, 0.0f);
}

void TestDirectionalLight()
{
    static const GLfloat DIFFUSE[4] = {1.0f, 0.5f, 0.25f, 1.0f};
    UseDiffuseScene(DIFFUSE);
    ClearToBlack();
    glNormal3f(0.0f, 0.0f, 1.0f);
    DrawQuad(40, 40, 140, 140);
    // 60 degrees from the light: N.L = 0.5.
    glNormal3f(0.8660254f, 0.0f, 0.5f);
    DrawQuad(200, 40, 300, 140);
    glFinish();
    CheckPixel("directional light, normal towards it", 90, 90, 255, 128, 64);
    CheckPixel("directional light, normal at 60 degrees", 250, 90, 128, 64, 32);

    // The same through glDrawArrays with a normal array.
    static const GLfloat POSITIONS[] = {360, 40, 460, 40, 460, 140, 360, 40, 460, 140, 360, 140};
    static const GLfloat NORMALS[] = {0.8660254f, 0, 0.5f, 0.8660254f, 0, 0.5f, 0.8660254f, 0, 0.5f,
                                      0.8660254f, 0, 0.5f, 0.8660254f, 0, 0.5f, 0.8660254f, 0, 0.5f};
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glVertexPointer(2, GL_FLOAT, 0, POSITIONS);
    glNormalPointer(GL_FLOAT, 0, NORMALS);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glFinish();
    CheckPixel("directional light, normal array", 410, 90, 128, 64, 32);
}

void TestAmbientAndEmission()
{
    ResetState();
    glEnable(GL_LIGHTING);
    static const GLfloat MODEL_AMBIENT[4] = {0.2f, 0.4f, 0.6f, 1.0f};
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, MODEL_AMBIENT);
    SetMaterial(WHITE, BLACK, BLACK, BLACK, 0.0f);
    ClearToBlack();
    DrawQuad(40, 40, 140, 140);
    static const GLfloat EMISSION[4] = {0.0f, 0.25f, 0.0f, 1.0f};
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, BLACK);
    SetMaterial(BLACK, BLACK, BLACK, EMISSION, 0.0f);
    DrawQuad(200, 40, 300, 140);
    glFinish();
    CheckPixel("scene ambient times material ambient, no lights", 90, 90, 51, 102, 153);
    CheckPixel("material emission", 250, 90, 0, 64, 0);
}

// A local light 100 above the surface's centre.
void UseLocalLight()
{
    UseDiffuseScene(WHITE);
    static const GLfloat ABOVE[4] = {320.0f, 240.0f, 100.0f, 1.0f};
    glLightfv(GL_LIGHT0, GL_POSITION, ABOVE);
}

void TestPointLight()
{
    UseLocalLight();
    glLightf(GL_LIGHT0, GL_CONSTANT_ATTENUATION, 2.0f);
    ClearToBlack();
    DrawPatch(320, 240);
    DrawPatch(420, 240);
    glFinish();
    CheckPixel("point light below it, attenuation 1/2", 320, 240, 128, 128, 128);
    // 45 degrees off: N.L = 0.707.
    CheckPixel("point light 45 degrees off", 420, 240, 90, 90, 90);

    UseLocalLight();
    glLightf(GL_LIGHT0, GL_CONSTANT_ATTENUATION, 0.0f);
    glLightf(GL_LIGHT0, GL_LINEAR_ATTENUATION, 0.005f);
    glLightf(GL_LIGHT0, GL_QUADRATIC_ATTENUATION, 0.00005f);
    ClearToBlack();
    DrawPatch(320, 240);
    DrawPatch(420, 240);
    glFinish();
    // d = 100: 1 / (0.5 + 0.5) = 1.
    CheckPixel("point light, linear and quadratic attenuation", 320, 240, 255, 255, 255);
    // d = 141.4: 1 / (0.707 + 1.0) x 0.707 = 0.414.
    CheckPixel("point light, attenuation 45 degrees off", 420, 240, 106, 106, 106);
}

void TestSpotLight()
{
    UseLocalLight();
    static const GLfloat DOWN[3] = {0.0f, 0.0f, -1.0f};
    glLightfv(GL_LIGHT0, GL_SPOT_DIRECTION, DOWN);
    glLightf(GL_LIGHT0, GL_SPOT_CUTOFF, 30.0f);
    glLightf(GL_LIGHT0, GL_SPOT_EXPONENT, 0.0f);
    ClearToBlack();
    for (int x : {320, 420, 600})
        DrawPatch(x, 240);
    glFinish();
    CheckPixel("spot light, on its axis", 320, 240, 255, 255, 255, 8);
    // 45 degrees off the axis: outside the 30 degree cone.
    CheckPixel("spot light, outside the cone", 420, 240, 0, 0, 0, 8);
    CheckPixel("spot light, far outside the cone", 600, 240, 0, 0, 0, 8);
}

void TestSpecular()
{
    static const GLfloat DIFFUSE[4] = {0.5f, 0.0f, 0.0f, 1.0f};
    static const GLfloat SPECULAR[4] = {0.0f, 0.0f, 1.0f, 1.0f};
    for (GLenum control : {GL_SINGLE_COLOR, GL_SEPARATE_SPECULAR_COLOR}) {
        UseDiffuseScene(DIFFUSE);
        SetMaterial(BLACK, DIFFUSE, SPECULAR, BLACK, 20.0f);
        glLightModeli(GL_LIGHT_MODEL_COLOR_CONTROL, static_cast<GLint>(control));
        ClearToBlack();
        glNormal3f(0.0f, 0.0f, 1.0f);
        DrawQuad(40, 40, 140, 140);
        // 60 degrees off the half vector: 0.5^20, no highlight; N.L = 0.5.
        glNormal3f(0.8660254f, 0.0f, 0.5f);
        DrawQuad(200, 40, 300, 140);
        glFinish();
        bool separate = control == GL_SEPARATE_SPECULAR_COLOR;
        CheckPixel(separate ? "separate specular, highlight added at the end" : "single colour, highlight in the colour", 90, 90, 128, 0, 255, 8);
        CheckPixel(separate ? "separate specular, no highlight off the half vector" : "single colour, no highlight off the half vector", 250, 90,
                   64, 0, 0, 8);
    }
}

void TestColorMaterial()
{
    static const GLfloat RED[4] = {1.0f, 0.0f, 0.0f, 1.0f};
    UseDiffuseScene(RED);
    glEnable(GL_COLOR_MATERIAL);
    glColor3f(0.0f, 1.0f, 0.0f);
    ClearToBlack();
    DrawQuad(40, 40, 140, 140);
    glColorMaterial(GL_FRONT_AND_BACK, GL_EMISSION);
    glColor3f(0.0f, 0.0f, 0.5f);
    DrawQuad(200, 40, 300, 140);
    glFinish();
    CheckPixel("colour material takes ambient and diffuse from glColor", 90, 90, 0, 255, 0);
    CheckPixel("colour material takes emission from glColor", 250, 90, 255, 0, 128);
}

void TestEightLights()
{
    UseDiffuseScene(WHITE);
    static const GLfloat TENTH[4] = {0.1f, 0.1f, 0.1f, 1.0f};
    static const GLfloat DIRECTIONAL[4] = {0.0f, 0.0f, 1.0f, 0.0f};
    for (int light = 0; light < 8; light++) {
        GLenum name = GL_LIGHT0 + static_cast<GLenum>(light);
        glEnable(name);
        glLightfv(name, GL_POSITION, DIRECTIONAL);
        glLightfv(name, GL_DIFFUSE, TENTH);
        glLightfv(name, GL_SPECULAR, BLACK);
    }
    ClearToBlack();
    DrawQuad(40, 40, 140, 140);
    glFinish();
    CheckPixel("eight lights of 0.1 each", 90, 90, 204, 204, 204);
}

void TestTwoSidedLighting()
{
    static const GLfloat RED[4] = {1.0f, 0.0f, 0.0f, 1.0f};
    static const GLfloat BLUE[4] = {0.0f, 0.0f, 1.0f, 1.0f};
    UseDiffuseScene(RED);
    glMaterialfv(GL_BACK, GL_DIFFUSE, BLUE);
    glLightModeli(GL_LIGHT_MODEL_TWO_SIDE, GL_TRUE);
    ClearToBlack();
    glNormal3f(0.0f, 0.0f, 1.0f);
    DrawQuad(40, 40, 140, 140);
    // A back face, its normal away from the viewer: GL lights it with the back material and the reversed normal.
    glNormal3f(0.0f, 0.0f, -1.0f);
    DrawQuad(200, 40, 300, 140, 0.0f, true);
    glFinish();
    CheckPixel("two-sided lighting, front face", 90, 90, 255, 0, 0);
    CheckPixelXemuGap("two-sided lighting, back face with the back material", 250, 90, 0, 0, 255, "has no two-sided lighting");
}

void TestNormalization()
{
    for (GLenum capability : {GLenum{0}, GLenum{GL_NORMALIZE}, GLenum{GL_RESCALE_NORMAL}}) {
        UseDiffuseScene(WHITE);
        if (capability != 0)
            glEnable(capability);
        // Scaled by 2: the normals come out half as long.
        glScalef(2.0f, 2.0f, 2.0f);
        ClearToBlack();
        glNormal3f(0.0f, 0.0f, 1.0f);
        DrawQuad(20, 20, 70, 70);
        glFinish();
        if (capability == 0)
            CheckPixel("scaled model-view, no normalisation: half the light", 90, 90, 128, 128, 128);
        else
            CheckPixel(capability == GL_NORMALIZE ? "GL_NORMALIZE: full light" : "GL_RESCALE_NORMAL: full light", 90, 90, 255, 255, 255);
    }
}

void TestLighting()
{
    BeginGroup("lighting");
    TestDirectionalLight();
    TestAmbientAndEmission();
    TestPointLight();
    TestSpotLight();
    TestSpecular();
    TestColorMaterial();
    TestEightLights();
    TestTwoSidedLighting();
    TestNormalization();
}

// --- Fog

// Black quads at eye distances 10, 30, 50, 70 and 90 (and 150, past the end) in columns, white fog.
constexpr int FOG_DISTANCES[] = {10, 30, 50, 70, 90, 150};

void DrawFogColumns()
{
    UseWindowProjection(-1.0, 200.0);
    ClearToBlack();
    glColor3f(0.0f, 0.0f, 0.0f);
    int column = 0;
    for (int distance : FOG_DISTANCES) {
        float x = 20.0f + 100.0f * static_cast<float>(column++);
        DrawQuad(x, 40, x + 80, 120, -static_cast<float>(distance));
    }
    glFinish();
}

void UseFog(GLenum mode, float density, float start, float end)
{
    ResetState();
    glEnable(GL_FOG);
    glFogi(GL_FOG_MODE, static_cast<GLint>(mode));
    glFogf(GL_FOG_DENSITY, density);
    glFogf(GL_FOG_START, start);
    glFogf(GL_FOG_END, end);
    glFogfv(GL_FOG_COLOR, WHITE);
}

// The fog's share of the colour at distance (1 - f).
double FogAmount(GLenum mode, double distance)
{
    switch (mode) {
    case GL_LINEAR:
        return 1.0 - std::clamp((100.0 - distance) / 100.0, 0.0, 1.0);
    case GL_EXP:
        return 1.0 - std::exp(-0.02 * distance);
    default:
        return 1.0 - std::exp(-(0.02 * distance) * (0.02 * distance));
    }
}

void TestFogSweep(GLenum mode, const char *name)
{
    UseFog(mode, 0.02f, 0.0f, 100.0f);
    DrawFogColumns();
    int column = 0;
    for (int distance : FOG_DISTANCES) {
        int expected = Channel(FogAmount(mode, distance));
        char check[64];
        std::snprintf(check, sizeof(check), "%s fog at eye distance %d", name, distance);
        CheckPixel(check, 60 + 100 * column++, 80, expected, expected, expected, 6);
    }
}

void TestFog()
{
    BeginGroup("fog");
    TestFogSweep(GL_LINEAR, "linear");
    TestFogSweep(GL_EXP, "exp");
    TestFogSweep(GL_EXP2, "exp2");

    // The signed eye plane: GL's eye looks down -z, so the plane is (0, 0, -1, 0) and distances in front are positive.
    UseFog(GL_LINEAR, 1.0f, 0.0f, 100.0f);
    glFogi(GL_FOG_DISTANCE_MODE_NV, GL_EYE_PLANE);
    DrawFogColumns();
    CheckPixel("eye plane distance (signed), distance 50", 260, 80, 128, 128, 128, 6);

    // The radial distance: from the eye to the vertex.
    UseFog(GL_LINEAR, 1.0f, 0.0f, 400.0f);
    glFogi(GL_FOG_DISTANCE_MODE_NV, GL_EYE_RADIAL_NV);
    UseWindowProjection(-1.0, 200.0);
    ClearToBlack();
    glColor3f(0.0f, 0.0f, 0.0f);
    DrawQuad(190, 140, 210, 160, -50.0f);
    glFinish();
    int radial = Channel(std::sqrt(200.0 * 200.0 + 150.0 * 150.0 + 50.0 * 50.0) / 400.0);
    CheckPixel("radial distance", 200, 150, radial, radial, radial, 6);

    // The fog coordinate stands in for the distance.
    UseFog(GL_LINEAR, 1.0f, 0.0f, 100.0f);
    glFogi(GL_FOG_COORDINATE_SOURCE, GL_FOG_COORDINATE);
    UseWindowProjection();
    ClearToBlack();
    glColor3f(0.0f, 0.0f, 0.0f);
    glFogCoordf(25.0f);
    DrawQuad(40, 40, 140, 140);
    glFogCoordf(75.0f);
    DrawQuad(200, 40, 300, 140);
    glFinish();
    CheckPixel("fog coordinate 25", 90, 90, 64, 64, 64, 6);
    CheckPixel("fog coordinate 75", 250, 90, 191, 191, 191, 6);

    // Fog off again: the colour as it is.
    ResetState();
    ClearToBlack();
    glColor3f(0.0f, 0.0f, 0.0f);
    DrawQuad(40, 40, 140, 140, -0.5f);
    glFinish();
    CheckPixel("fog off", 90, 90, 0, 0, 0);
}

// --- Texture coordinate generation

void UseGeneration(GLenum coordinate, GLenum mode)
{
    glTexGeni(coordinate, GL_TEXTURE_GEN_MODE, static_cast<GLint>(mode));
    glEnable(GL_TEXTURE_GEN_S + (coordinate - GL_S));
}

// Draws a full-screen quad at depth z showing stage 0's generated coordinates.
void DrawCoordinates(float z = 0.0f)
{
    ClearToBlack();
    ShowCoordinates(coordinatesOfStage0, 0);
    DrawFullScreen(z);
    glFinish();
}

// Draws patches at depth z around the pixels, showing stage 0's generated coordinates.
void DrawCoordinatePatches(std::initializer_list<std::pair<int, int>> pixels, float z)
{
    ClearToBlack();
    ShowCoordinates(coordinatesOfStage0, 0);
    for (const auto &[x, y] : pixels)
        DrawPatch(x, y, z);
    glFinish();
}

// GL's sphere map coordinates at window pixel (x, y) of a surface at eye depth z facing the viewer (§2.11.4).
void SphereMapAt(float x, float y, float z, float *s, float *t)
{
    Vector3 u = xodk::math::Normalize(Vector3{x, y, z});
    Vector3 normal{0.0f, 0.0f, 1.0f};
    Vector3 reflected = u - 2.0f * xodk::math::Dot(normal, u) * normal;
    float m = 2.0f * xodk::math::Length(Vector3{reflected.x, reflected.y, reflected.z + 1.0f});
    *s = reflected.x / m + 0.5f;
    *t = reflected.y / m + 0.5f;
}

void TestTextureGeneration()
{
    BeginGroup("texture coordinate generation");
    ResetState();
    static const GLfloat S_PLANE[4] = {1.0f / WIDTH, 0.0f, 0.0f, 0.0f};
    static const GLfloat T_PLANE[4] = {0.0f, 1.0f / HEIGHT, 0.0f, 0.0f};
    glTexGenfv(GL_S, GL_OBJECT_PLANE, S_PLANE);
    glTexGenfv(GL_T, GL_OBJECT_PLANE, T_PLANE);
    UseGeneration(GL_S, GL_OBJECT_LINEAR);
    UseGeneration(GL_T, GL_OBJECT_LINEAR);
    DrawCoordinates();
    CheckPixel("object linear s = x / 640, t = y / 480", 320, 120, 128, 64, -1);
    CheckPixel("object linear, another pixel", 160, 360, 64, 192, -1);

    // The eye plane is taken through the inverse of the model-view matrix of its time: here x shifted by 64.
    ResetState();
    glTranslatef(64.0f, 0.0f, 0.0f);
    glTexGenfv(GL_S, GL_EYE_PLANE, S_PLANE);
    glLoadIdentity();
    UseGeneration(GL_S, GL_EYE_LINEAR);
    DrawCoordinates();
    CheckPixel("eye linear, plane taken at a shifted model-view", 320, 240, 102, -1, -1);

    ResetState();
    glNormal3f(0.6f, 0.8f, 0.0f);
    UseGeneration(GL_S, GL_NORMAL_MAP);
    UseGeneration(GL_T, GL_NORMAL_MAP);
    UseGeneration(GL_R, GL_NORMAL_MAP);
    DrawCoordinates();
    CheckPixel("normal map: the eye-space normal", 320, 240, 153, 204, 0);

    ResetState();
    UseGeneration(GL_S, GL_SPHERE_MAP);
    UseGeneration(GL_T, GL_SPHERE_MAP);
    DrawCoordinatePatches({{320, 240}, {100, 400}}, -0.5f);
    float s = 0.0f;
    float t = 0.0f;
    SphereMapAt(320.0f, 240.0f, -0.5f, &s, &t);
    CheckPixel("sphere map at the centre", 320, 240, Channel(s), Channel(t), -1, 6);
    SphereMapAt(100.0f, 400.0f, -0.5f, &s, &t);
    CheckPixel("sphere map near a corner", 100, 400, Channel(s), Channel(t), -1, 6);

    ResetState();
    UseGeneration(GL_S, GL_REFLECTION_MAP);
    UseGeneration(GL_T, GL_REFLECTION_MAP);
    UseGeneration(GL_R, GL_REFLECTION_MAP);
    DrawCoordinatePatches({{320, 240}}, -0.5f);
    Vector3 u = xodk::math::Normalize(Vector3{320.0f, 240.0f, -0.5f});
    CheckPixel("reflection map at the centre", 320, 240, Channel(u.x), Channel(u.y), -1, 6);
    ResetState();
}

// --- Clip planes

void TestClipPlanes()
{
    BeginGroup("clip planes");
    ResetState();
    static const GLdouble RIGHT_OF_320[4] = {1.0, 0.0, 0.0, -320.0};
    glClipPlane(GL_CLIP_PLANE0, RIGHT_OF_320);
    glEnable(GL_CLIP_PLANE0);
    ClearToBlack();
    glColor3f(1.0f, 0.0f, 0.0f);
    DrawFullScreen();
    glFinish();
    CheckPixel("one plane: clipped side", 100, 240, 0, 0, 0);
    CheckPixel("one plane: kept side", 500, 240, 255, 0, 0);

    // A plane given under a model-view shifted by 100 stays where that put it.
    ResetState();
    glTranslatef(100.0f, 0.0f, 0.0f);
    glClipPlane(GL_CLIP_PLANE0, RIGHT_OF_320);
    glLoadIdentity();
    glEnable(GL_CLIP_PLANE0);
    ClearToBlack();
    glColor3f(1.0f, 0.0f, 0.0f);
    DrawFullScreen();
    glFinish();
    CheckPixel("plane in eye coordinates: clipped up to 420", 400, 240, 0, 0, 0);
    CheckPixel("plane in eye coordinates: kept past 420", 450, 240, 255, 0, 0);

    // Six planes (two texture stages): a box from (100, 100) to (540, 380), and the depth between -0.5 and 0.5.
    ResetState();
    static const GLdouble PLANES[6][4] = {{1, 0, 0, -100}, {-1, 0, 0, 540}, {0, 1, 0, -100}, {0, -1, 0, 380}, {0, 0, 1, 0.5}, {0, 0, -1, 0.5}};
    for (int plane = 0; plane < 6; plane++) {
        glClipPlane(GL_CLIP_PLANE0 + static_cast<GLenum>(plane), PLANES[plane]);
        glEnable(GL_CLIP_PLANE0 + static_cast<GLenum>(plane));
    }
    ClearToBlack();
    glColor3f(0.0f, 1.0f, 0.0f);
    DrawFullScreen();
    glFinish();
    CheckPixel("six planes: inside", 320, 240, 0, 255, 0);
    CheckPixel("six planes: left of the box", 50, 240, 0, 0, 0);
    CheckPixel("six planes: right of the box", 590, 240, 0, 0, 0);
    CheckPixel("six planes: below the box", 320, 50, 0, 0, 0);
    CheckPixel("six planes: above the box", 320, 430, 0, 0, 0);
    ClearToBlack();
    DrawFullScreen(0.75f);
    glFinish();
    CheckPixel("six planes: beyond the depth planes", 320, 240, 0, 0, 0);

    // Planes off: the stages go back to the textures.
    for (int plane = 0; plane < 6; plane++)
        glDisable(GL_CLIP_PLANE0 + static_cast<GLenum>(plane));
    ClearToBlack();
    DrawFullScreen();
    glFinish();
    CheckPixel("planes off: nothing clipped", 50, 240, 0, 255, 0);
}

// --- Polygons

void TestPolygons()
{
    BeginGroup("polygons");
    ResetState();
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    ClearToBlack();
    glColor3f(1.0f, 1.0f, 0.0f);
    DrawQuad(100, 100, 300, 300);
    glFinish();
    CheckPixel("GL_LINE: inside empty", 200, 200, 0, 0, 0);
    Report(AnyDrawnNear(100, 200, 1), "GL_LINE: the left edge drawn");

    ResetState();
    glPolygonMode(GL_FRONT_AND_BACK, GL_POINT);
    glPointSize(6.0f);
    ClearToBlack();
    glColor3f(1.0f, 1.0f, 0.0f);
    DrawQuad(100, 100, 300, 300);
    glFinish();
    CheckPixel("GL_POINT: inside empty", 200, 200, 0, 0, 0);
    Report(AnyDrawnNear(300, 300, 2), "GL_POINT: a corner drawn");

    // Back faces as lines, front faces filled.
    ResetState();
    glPolygonMode(GL_BACK, GL_LINE);
    ClearToBlack();
    glColor3f(1.0f, 1.0f, 0.0f);
    DrawQuad(100, 100, 300, 300);
    DrawQuad(350, 100, 550, 300, 0.0f, true);
    glFinish();
    CheckPixel("front face filled", 200, 200, 255, 255, 0);
    CheckPixel("back face as lines: inside empty", 450, 200, 0, 0, 0);

    // A second quad at the same depth fails GL_LESS, unless the polygon offset brings it forward.
    ResetState();
    glEnable(GL_DEPTH_TEST);
    ClearToBlack();
    glColor3f(1.0f, 0.0f, 0.0f);
    DrawQuad(100, 100, 540, 380);
    glColor3f(0.0f, 1.0f, 0.0f);
    DrawQuad(100, 100, 320, 380);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(0.0f, -4.0f);
    DrawQuad(320, 100, 540, 380);
    glFinish();
    CheckPixel("coplanar quad without offset fails the depth test", 200, 240, 255, 0, 0);
    CheckPixel("coplanar quad with offset passes", 430, 240, 0, 255, 0);

    // Flat shading takes the last vertex's colour.
    ResetState();
    glShadeModel(GL_FLAT);
    ClearToBlack();
    glBegin(GL_TRIANGLES);
    glColor3f(1.0f, 0.0f, 0.0f);
    glVertex2f(100, 100);
    glColor3f(0.0f, 1.0f, 0.0f);
    glVertex2f(300, 100);
    glColor3f(0.0f, 0.0f, 1.0f);
    glVertex2f(200, 300);
    glEnd();
    glFinish();
    CheckPixel("flat shading: the last vertex's colour", 200, 166, 0, 0, 255);
}

void TestPolygonStipple()
{
    BeginGroup("polygon stipple");
    ResetState();
    // A checkerboard: row y, column x drawn where x + y is even.
    GLubyte pattern[128];
    for (int row = 0; row < 32; row++) {
        for (int byte = 0; byte < 4; byte++)
            pattern[row * 4 + byte] = row % 2 == 0 ? 0xAA : 0x55;
    }
    glPolygonStipple(pattern);
    GLubyte readBack[128] = {};
    glGetPolygonStipple(readBack);
    Report(readBack[0] == 0xAA && readBack[4] == 0x55, "glGetPolygonStipple returns the pattern");
    glEnable(GL_POLYGON_STIPPLE);
    ClearToBlack();
    glColor3f(1.0f, 1.0f, 1.0f);
    DrawFullScreen();
    glFinish();
    CheckPixel("stipple bit on: drawn", 100, 100, 255, 255, 255);
    CheckPixelXemuGap("stipple bit off: not drawn", 101, 100, 0, 0, 0, "has no polygon stipple");
    CheckPixelXemuGap("stipple bit off on the next row", 100, 101, 0, 0, 0, "has no polygon stipple");
    CheckPixel("stipple bit on, next row and column", 101, 101, 255, 255, 255);
}

// --- The stencil test

// Draws a black quad that writes ref into the stencil buffer through the faces set up.
void TestStencil()
{
    BeginGroup("stencil");
    ResetState();
    glEnable(GL_STENCIL_TEST);
    ClearToBlack();
    glStencilFunc(GL_ALWAYS, 1, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    glColor3f(0.0f, 0.0f, 0.0f);
    DrawQuad(0, 0, 320, HEIGHT);
    glStencilFunc(GL_EQUAL, 1, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glColor3f(1.0f, 0.0f, 0.0f);
    DrawFullScreen();
    glFinish();
    CheckPixel("stencil EQUAL 1 where 1 was written", 160, 240, 255, 0, 0);
    CheckPixel("stencil EQUAL 1 elsewhere", 480, 240, 0, 0, 0);

    // Incrementing twice, and decrementing 0 with wrapping to 255.
    ResetState();
    glEnable(GL_STENCIL_TEST);
    ClearToBlack();
    glColor3f(0.0f, 0.0f, 0.0f);
    glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
    DrawQuad(0, 0, 320, HEIGHT);
    DrawQuad(0, 0, 320, HEIGHT);
    glStencilOp(GL_KEEP, GL_KEEP, GL_DECR_WRAP);
    DrawQuad(320, 0, WIDTH, HEIGHT);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glStencilFunc(GL_EQUAL, 2, 0xFF);
    glColor3f(0.0f, 1.0f, 0.0f);
    DrawFullScreen();
    glStencilFunc(GL_EQUAL, 255, 0xFF);
    glColor3f(0.0f, 0.0f, 1.0f);
    DrawFullScreen();
    glFinish();
    CheckPixel("GL_INCR twice: 2", 160, 240, 0, 255, 0);
    CheckPixel("GL_DECR_WRAP of 0: 255", 480, 240, 0, 0, 255);

    // A stencil-only pass, as shadow volumes take: every colour channel masked, no depth writes. The NV2A stops a draw
    // that writes nothing; this one writes stencil values, which must count.
    std::printf("gl_state: running stencil-only pass\n");
    ResetState();
    glEnable(GL_STENCIL_TEST);
    ClearToBlack();
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_FALSE);
    glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
    glColor3f(1.0f, 1.0f, 1.0f);
    DrawQuad(0, 0, 320, HEIGHT);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glStencilFunc(GL_EQUAL, 1, 0xFF);
    glColor3f(1.0f, 0.0f, 1.0f);
    DrawFullScreen();
    glFinish();
    CheckPixel("stencil-only pass wrote 1", 160, 240, 255, 0, 255);
    CheckPixel("stencil-only pass: nothing outside it", 480, 240, 0, 0, 0);

    // Two-sided (EXT_stencil_two_side, then GL 2.0's separate functions): front faces write 1, back faces 2, in one
    // draw each.
    for (bool separateFunctions : {false, true}) {
        ResetState();
        glEnable(GL_STENCIL_TEST);
        ClearToBlack();
        if (separateFunctions) {
            glStencilFuncSeparate(GL_FRONT, GL_ALWAYS, 1, 0xFF);
            glStencilFuncSeparate(GL_BACK, GL_ALWAYS, 2, 0xFF);
            glStencilOpSeparate(GL_FRONT_AND_BACK, GL_KEEP, GL_KEEP, GL_REPLACE);
        } else {
            glActiveStencilFaceEXT(GL_FRONT);
            glStencilFunc(GL_ALWAYS, 1, 0xFF);
            glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
            glActiveStencilFaceEXT(GL_BACK);
            glStencilFunc(GL_ALWAYS, 2, 0xFF);
            glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
            glEnable(GL_STENCIL_TEST_TWO_SIDE_EXT);
        }
        glColor3f(0.0f, 0.0f, 0.0f);
        DrawQuad(0, 0, 320, HEIGHT);
        DrawQuad(320, 0, WIDTH, HEIGHT, 0.0f, true);
        glDisable(GL_STENCIL_TEST_TWO_SIDE_EXT);
        glActiveStencilFaceEXT(GL_FRONT);
        glStencilFuncSeparate(GL_FRONT_AND_BACK, GL_EQUAL, 1, 0xFF);
        glStencilOpSeparate(GL_FRONT_AND_BACK, GL_KEEP, GL_KEEP, GL_KEEP);
        glColor3f(1.0f, 0.0f, 0.0f);
        DrawFullScreen();
        glStencilFuncSeparate(GL_FRONT_AND_BACK, GL_EQUAL, 2, 0xFF);
        glColor3f(0.0f, 0.0f, 1.0f);
        DrawFullScreen();
        glFinish();
        CheckPixel(separateFunctions ? "glStencilFuncSeparate: front face wrote 1" : "two-sided stencil: front face wrote 1", 160, 240, 255, 0, 0);
        CheckPixel(separateFunctions ? "glStencilFuncSeparate: back face wrote 2" : "two-sided stencil: back face wrote 2", 480, 240, 0, 0, 255);
    }
}

// --- Blending, the alpha test and the logic operation

void DrawBlended(float red, float green, float blue, float alpha)
{
    glEnable(GL_BLEND);
    glColor4f(red, green, blue, alpha);
    DrawQuad(40, 40, 140, 140);
    glFinish();
}

void TestBlending()
{
    BeginGroup("blending");
    ResetState();
    ClearTo(0.0f, 0.0f, 1.0f);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    DrawBlended(1.0f, 0.0f, 0.0f, 0.5f);
    CheckPixel("SRC_ALPHA, ONE_MINUS_SRC_ALPHA", 90, 90, 128, 0, 128);

    ResetState();
    ClearTo(100.0f / 255.0f, 0.0f, 0.0f);
    glBlendFunc(GL_ONE, GL_ONE);
    DrawBlended(100.0f / 255.0f, 50.0f / 255.0f, 0.0f, 1.0f);
    CheckPixel("ONE, ONE adds", 90, 90, 200, 50, 0);

    ResetState();
    ClearTo(200.0f / 255.0f, 200.0f / 255.0f, 200.0f / 255.0f);
    glBlendFunc(GL_ONE, GL_ONE);
    glBlendEquation(GL_FUNC_REVERSE_SUBTRACT);
    DrawBlended(50.0f / 255.0f, 100.0f / 255.0f, 150.0f / 255.0f, 1.0f);
    CheckPixel("GL_FUNC_REVERSE_SUBTRACT: destination - source", 90, 90, 150, 100, 50);

    ResetState();
    ClearTo(200.0f / 255.0f, 50.0f / 255.0f, 100.0f / 255.0f);
    glBlendEquation(GL_MIN);
    DrawBlended(100.0f / 255.0f, 100.0f / 255.0f, 100.0f / 255.0f, 1.0f);
    CheckPixel("GL_MIN", 90, 90, 100, 50, 100);

    ResetState();
    ClearTo(200.0f / 255.0f, 50.0f / 255.0f, 100.0f / 255.0f);
    glBlendEquation(GL_MAX);
    DrawBlended(100.0f / 255.0f, 100.0f / 255.0f, 100.0f / 255.0f, 1.0f);
    CheckPixel("GL_MAX", 90, 90, 200, 100, 100);

    ResetState();
    ClearToBlack();
    glBlendColor(0.5f, 0.25f, 1.0f, 1.0f);
    glBlendFunc(GL_CONSTANT_COLOR, GL_ZERO);
    DrawBlended(1.0f, 1.0f, 1.0f, 1.0f);
    CheckPixel("GL_CONSTANT_COLOR from glBlendColor", 90, 90, 128, 64, 255);

    // Separate functions: colour from the source, alpha kept from the destination (the NV2A takes two passes).
    ResetState();
    ClearTo(0.0f, 0.0f, 0.0f, 0.25f);
    glBlendFuncSeparate(GL_ONE, GL_ZERO, GL_ZERO, GL_ONE);
    DrawBlended(1.0f, 0.5f, 0.0f, 1.0f);
    Pixel pixel = PixelAt(90, 90);
    char detail[96];
    std::snprintf(detail, sizeof(detail), "%d %d %d alpha %d, expected 255 128 0 alpha 64", pixel.red, pixel.green, pixel.blue, pixel.alpha);
    Report(PixelMatches(pixel, 255, 128, 0, 4) && Near(pixel.alpha, 64, 4), "glBlendFuncSeparate: colour from the source, alpha kept", detail);

    ResetState();
    ClearTo(0.0f, 0.5f, 1.0f, 0.25f);
    glBlendFuncSeparate(GL_ZERO, GL_ONE, GL_ONE, GL_ZERO);
    DrawBlended(1.0f, 0.0f, 0.0f, 0.75f);
    pixel = PixelAt(90, 90);
    std::snprintf(detail, sizeof(detail), "%d %d %d alpha %d, expected 0 128 255 alpha 191", pixel.red, pixel.green, pixel.blue, pixel.alpha);
    Report(PixelMatches(pixel, 0, 128, 255, 4) && Near(pixel.alpha, 191, 4), "glBlendFuncSeparate: colour kept, alpha from the source", detail);
}

void TestAlphaTest()
{
    BeginGroup("alpha test");
    ResetState();
    glEnable(GL_ALPHA_TEST);
    ClearToBlack();
    glAlphaFunc(GL_GREATER, 0.5f);
    glColor4f(1.0f, 0.0f, 0.0f, 0.4f);
    DrawQuad(40, 40, 140, 140);
    glAlphaFunc(GL_GREATER, 0.3f);
    DrawQuad(200, 40, 300, 140);
    glAlphaFunc(GL_LESS, 0.3f);
    DrawQuad(360, 40, 460, 140);
    glFinish();
    CheckPixel("alpha 0.4 GREATER 0.5: discarded", 90, 90, 0, 0, 0);
    CheckPixel("alpha 0.4 GREATER 0.3: drawn", 250, 90, 255, 0, 0);
    CheckPixel("alpha 0.4 LESS 0.3: discarded", 410, 90, 0, 0, 0);
}

void TestLogicOperation()
{
    BeginGroup("logic operation");
    ResetState();
    ClearTo(0x0F / 255.0f, 0xF0 / 255.0f, 0xAA / 255.0f);
    glEnable(GL_COLOR_LOGIC_OP);
    glLogicOp(GL_XOR);
    glColor3f(1.0f, 1.0f, 1.0f);
    DrawQuad(40, 40, 140, 140);
    glLogicOp(GL_INVERT);
    DrawQuad(200, 40, 300, 140);
    glLogicOp(GL_AND);
    glColor3f(0x33 / 255.0f, 0x33 / 255.0f, 0x33 / 255.0f);
    DrawQuad(360, 40, 460, 140);
    glFinish();
    CheckPixelXemuGap("GL_XOR with white", 90, 90, 0xF0, 0x0F, 0x55, "has no logic operations");
    CheckPixelXemuGap("GL_INVERT", 250, 90, 0xF0, 0x0F, 0x55, "has no logic operations");
    CheckPixelXemuGap("GL_AND", 410, 90, 0x03, 0x30, 0x22, "has no logic operations");
}

// --- Points, sprites and lines

// Window coordinates centred on the eye: eye (0, 0) is pixel (320, 240); depth 1 to 200.
void UseCentredProjection()
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(-WIDTH / 2, WIDTH / 2, -HEIGHT / 2, HEIGHT / 2, 1.0, 200.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

void DrawPoint(float x, float y, float z = 0.0f)
{
    glBegin(GL_POINTS);
    glVertex3f(x, y, z);
    glEnd();
}

void TestPoints()
{
    BeginGroup("points");
    ResetState();
    glPointSize(16.0f);
    ClearToBlack();
    glColor3f(1.0f, 1.0f, 1.0f);
    DrawPoint(100.5f, 100.5f);
    glFinish();
    CheckPixel("size 16: inside", 106, 100, 255, 255, 255);
    CheckPixel("size 16: outside", 112, 100, 0, 0, 0);

    // Distance attenuation: 16 / sqrt(0.02 x 100) = 11.3 at distance 100.
    ResetState();
    UseCentredProjection();
    glPointSize(16.0f);
    static const GLfloat LINEAR[3] = {0.0f, 0.02f, 0.0f};
    glPointParameterfv(GL_POINT_DISTANCE_ATTENUATION, LINEAR);
    ClearToBlack();
    glColor3f(1.0f, 1.0f, 1.0f);
    DrawPoint(0.5f, 0.5f, -100.0f);
    glFinish();
    CheckPixel("distance attenuation: inside 11 pixels", 324, 240, 255, 255, 255);
    CheckPixel("distance attenuation: outside 11 pixels", 328, 240, 0, 0, 0);

    // The size clamped to GL_POINT_SIZE_MAX.
    ResetState();
    glPointSize(16.0f);
    glPointParameterf(GL_POINT_SIZE_MAX, 4.0f);
    ClearToBlack();
    glColor3f(1.0f, 1.0f, 1.0f);
    DrawPoint(100.5f, 100.5f);
    glFinish();
    CheckPixel("GL_POINT_SIZE_MAX 4: inside", 101, 100, 255, 255, 255);
    CheckPixel("GL_POINT_SIZE_MAX 4: outside", 104, 100, 0, 0, 0);

    // Point sprites: stage 3's coordinates run 0 to 1 across the sprite, t downwards.
    ResetState();
    glEnable(GL_POINT_SPRITE);
    glPointSize(32.0f);
    ClearToBlack();
    ShowCoordinates(coordinatesOfStage3, 3);
    DrawPoint(320.0f, 240.0f);
    glFinish();
    CheckPixel("sprite on unit 3: s near its left", 310, 240, 48, -1, -1, 16);
    CheckPixel("sprite on unit 3: s near its right", 330, 240, 207, -1, -1, 16);
    // ARB_point_sprite: t is 0 at the sprite's top. xemu takes the host's point coordinate of its flipped surface.
    CheckPixelXemuGap("sprite on unit 3: t near its top", 320, 250, -1, 48, -1, "runs t upwards");
    CheckPixelXemuGap("sprite on unit 3: t near its bottom", 320, 230, -1, 207, -1, "runs t upwards");
    std::printf("gl_state: INFO points: sprites on unit 0 are checked in gl_combiners (unit 0 moves to stage 3 for point draws)\n");
    ResetState();
}

void TestLines()
{
    BeginGroup("lines");
    ResetState();
    glLineWidth(6.0f);
    ClearToBlack();
    glColor3f(1.0f, 1.0f, 1.0f);
    glBegin(GL_LINES);
    glVertex2f(100.0f, 240.5f);
    glVertex2f(540.0f, 240.5f);
    glEnd();
    glFinish();
    CheckPixel("width 6: on the line", 320, 240, 255, 255, 255);
    CheckPixelXemuGap("width 6: 2 pixels off", 320, 242, 255, 255, 255, "draws every line 1 pixel wide");
    CheckPixel("width 6: 5 pixels off", 320, 245, 0, 0, 0);
    std::printf("gl_state: INFO lines: GL_LINE_STIPPLE is not drawn (the NV2A has no line stipple)\n");
}

// --- The colour sum

void TestColorSum()
{
    BeginGroup("colour sum");
    ResetState();
    ClearToBlack();
    glColor3f(0.5f, 0.0f, 0.0f);
    glSecondaryColor3f(0.0f, 0.5f, 0.0f);
    DrawQuad(40, 40, 140, 140);
    glEnable(GL_COLOR_SUM);
    DrawQuad(200, 40, 300, 140);
    // Through a secondary colour array.
    static const GLfloat POSITIONS[] = {360, 40, 460, 40, 460, 140, 360, 140};
    static const GLubyte SECONDARY[] = {0, 0, 255, 0, 0, 255, 0, 0, 255, 0, 0, 255};
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_SECONDARY_COLOR_ARRAY);
    glVertexPointer(2, GL_FLOAT, 0, POSITIONS);
    glSecondaryColorPointer(3, GL_UNSIGNED_BYTE, 0, SECONDARY);
    glDrawArrays(GL_QUADS, 0, 4);
    glDisableClientState(GL_SECONDARY_COLOR_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glFinish();
    CheckPixel("GL_COLOR_SUM off: primary only", 90, 90, 128, 0, 0);
    CheckPixel("GL_COLOR_SUM on: primary + secondary", 250, 90, 128, 128, 0);
    CheckPixel("GL_COLOR_SUM on, secondary colour array", 410, 90, 128, 0, 255);
}

// --- Queries and errors

void TestQueries()
{
    BeginGroup("queries");
    ResetState();
    Report(glGetError() == GL_NO_ERROR, "no error after the scenes");
    glLightf(GL_LIGHT0, GL_SPOT_CUTOFF, 100.0f);
    Report(glGetError() == GL_INVALID_VALUE, "spot cutoff 100: GL_INVALID_VALUE");
    glFogi(GL_FOG_MODE, GL_LINE);
    Report(glGetError() == GL_INVALID_ENUM, "fog mode GL_LINE: GL_INVALID_ENUM");
    glTexGeni(GL_Q, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP);
    Report(glGetError() == GL_INVALID_ENUM, "sphere map for q: GL_INVALID_ENUM");

    glTranslatef(10.0f, 0.0f, 0.0f);
    static const GLfloat ORIGIN[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    glLightfv(GL_LIGHT1, GL_POSITION, ORIGIN);
    static const GLdouble PLANE[4] = {1.0, 0.0, 0.0, 0.0};
    glClipPlane(GL_CLIP_PLANE2, PLANE);
    glLoadIdentity();
    GLfloat position[4] = {};
    glGetLightfv(GL_LIGHT1, GL_POSITION, position);
    Report(position[0] == 10.0f && position[3] == 1.0f, "glGetLightfv: the position in eye coordinates");
    GLdouble plane[4] = {};
    glGetClipPlane(GL_CLIP_PLANE2, plane);
    Report(plane[0] == 1.0 && plane[3] == -10.0, "glGetClipPlane: the plane in eye coordinates");

    glFogi(GL_FOG_MODE, GL_EXP2);
    glLightModeli(GL_LIGHT_MODEL_TWO_SIDE, GL_TRUE);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ZERO, GL_DST_ALPHA);
    glPolygonMode(GL_BACK, GL_LINE);
    glEnable(GL_LIGHTING);
    GLint values[2] = {};
    glGetIntegerv(GL_FOG_MODE, values);
    Report(values[0] == GL_EXP2, "GL_FOG_MODE");
    GLboolean twoSide = GL_FALSE;
    glGetBooleanv(GL_LIGHT_MODEL_TWO_SIDE, &twoSide);
    Report(twoSide == GL_TRUE, "GL_LIGHT_MODEL_TWO_SIDE");
    glGetIntegerv(GL_BLEND_DST_ALPHA, values);
    Report(values[0] == GL_DST_ALPHA, "GL_BLEND_DST_ALPHA");
    glGetIntegerv(GL_POLYGON_MODE, values);
    Report(values[0] == GL_FILL && values[1] == GL_LINE, "GL_POLYGON_MODE front and back");
    Report(glIsEnabled(GL_LIGHTING) == GL_TRUE && glIsEnabled(GL_FOG) == GL_FALSE, "glIsEnabled of GL_LIGHTING and GL_FOG");
    glGetIntegerv(GL_MAX_CLIP_PLANES, values);
    Report(values[0] == 6, "GL_MAX_CLIP_PLANES 6");
    GLfloat material[4] = {};
    static const GLfloat SHINY[1] = {64.0f};
    glMaterialfv(GL_BACK, GL_SHININESS, SHINY);
    glGetMaterialfv(GL_BACK, GL_SHININESS, material);
    Report(material[0] == 64.0f, "glGetMaterialfv of the back shininess");
    Report(glGetError() == GL_NO_ERROR, "no error after the queries");
    ResetState();
}

// --- The screenshot scene

// A lit, fogged quad and a few sprites.
void DrawShowcase()
{
    static const GLfloat ORANGE[4] = {1.0f, 0.6f, 0.2f, 1.0f};
    UseDiffuseScene(ORANGE);
    UseLocalLight();
    SetMaterial(BLACK, ORANGE, WHITE, BLACK, 30.0f);
    ClearTo(0.1f, 0.1f, 0.2f);
    DrawQuad(40, 40, 600, 440);
    status::DrawOverFrame();
    SDL_GL_SwapWindow(SDL_GL_GetCurrentWindow());
}

void DrainEvents()
{
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        // Only emptying the queue.
    }
}

}  // namespace

int main()
{
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::printf("gl_state: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window *window = SDL_CreateWindow("gl_state", WIDTH, HEIGHT, SDL_WINDOW_OPENGL);
    SDL_GLContext context = window != nullptr ? SDL_GL_CreateContext(window) : nullptr;
    if (context == nullptr) {
        std::printf("gl_state: %s\n", SDL_GetError());
        return 1;
    }
    if (!PreparePassThrough())
        return 1;

    std::printf("gl_state: start\n");
    status::Start("gl_state", 14, status::Display::OVER_GPU);
    TestLighting();
    TestFog();
    TestTextureGeneration();
    TestClipPlanes();
    TestPolygons();
    TestPolygonStipple();
    TestStencil();
    TestBlending();
    TestAlphaTest();
    TestLogicOperation();
    TestPoints();
    TestLines();
    TestColorSum();
    TestQueries();
    std::printf("gl_state: done, %d passed, %d failed, %d deviations\n", passed, failed, deviations);
    status::Finish();

    for (;;) {
        DrainEvents();
        DrawShowcase();
    }
}
