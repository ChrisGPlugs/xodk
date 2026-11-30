// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The frame (renderer.hpp). Each kind of draw sets the whole of the GL state it depends on and leaves the state it
// changed as SetUpRenderer left it: depth test and writes on, back faces culled, no blending, fill mode, no vertex
// program or combiners, every texture unit off, no client arrays.

#include "renderer.hpp"

#include "light_shafts.hpp"
#include "signs.hpp"

#include <GL/glext.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>

namespace neon_alley {

namespace {

using xodk::math::Cross;

// The alley's air: a blue-black exponential fog (GL_EXP: e^(-density x distance) of a surface's colour stays), the
// clear colour too. The mist and steam step thickens it to a blue-violet haze, FOG_THICKENING more density at the Fog
// slider's full (the far end and the archway fade into it). Lightning adds FLASH_HAZE to the fog and FLASH_SKY to the
// sky (the clear colour), FLASH_AMBIENT to the ambient light and FLASH_SPECULAR to the highlights, each times its
// brightness.
constexpr GLfloat THIN_FOG_COLOR[4] = {0.035f, 0.04f, 0.07f, 1.0f};
constexpr GLfloat THICK_FOG_COLOR[4] = {0.06f, 0.05f, 0.1f, 1.0f};
constexpr float THIN_FOG_DENSITY = 0.03f;
constexpr float FOG_THICKENING = 0.06f;
constexpr Vector3 FLASH_HAZE = {0.22f, 0.24f, 0.32f};
constexpr Vector3 FLASH_SKY = {0.55f, 0.6f, 0.78f};
constexpr Vector3 FLASH_AMBIENT = {0.3f, 0.33f, 0.45f};
constexpr Vector3 FLASH_SPECULAR = {0.8f, 0.85f, 1.0f};

// The lamp: a warm sodium light, 1 / (1 + k d^2).
constexpr GLfloat LAMP_COLOR[4] = {1.0f, 0.8f, 0.55f, 1.0f};
constexpr float LAMP_ATTENUATION = 0.012f;
constexpr GLfloat AMBIENT[4] = {0.085f, 0.085f, 0.115f, 1.0f};
constexpr float FILL_ATTENUATION = 0.12f;
constexpr float FILL_STRENGTH = 0.55f;

// The bump combiners' lights: the lamp falls to nothing at LAMP_RANGE metres, (1 - d^2 / range^2)^2; the magenta neon
// light (the first fill) is the first sign's colour; the specular highlight is the lamp's.
constexpr float LAMP_RANGE = 17.0f;
constexpr BumpLighting BUMP_LIGHTING = {
    {1.0f, 0.8f, 0.55f, 1.0f},
    {1.0f, 0.88f, 0.7f, 1.0f},
    {0.6f, 0.08f, 0.38f, 1.0f},
    {0.085f, 0.085f, 0.115f, 1.0f},
    0.5f,
};

// The lightning's light: it comes down along SKY_DIRECTION (from above, a little from the alley's mouth), in
// FLASH_LIGHT's colour, casting the sky shadow map's hard shadows while it flashes (above FLASH_SHADOWS).
constexpr Vector3 SKY_DIRECTION = {0.28f, -0.92f, 0.27f};
constexpr Vector3 FLASH_LIGHT = {0.8f, 0.85f, 1.0f};
constexpr float FLASH_SHADOWS = 0.08f;

// The lamp's shade lets its light out in a cone: full within LAMP_CONE_INNER degrees of straight down along the swing,
// fading to none at LAMP_CONE_OUTER. Its shadow map covers the cone (a little wider), from LAMP_SHADOW_NEAR metres
// out to LAMP_SHADOW_FAR.
constexpr float LAMP_CONE_INNER = 52.0f;
constexpr float LAMP_CONE_OUTER = 72.0f;
constexpr double LAMP_SHADOW_NEAR = 0.1;
constexpr double LAMP_SHADOW_FAR = 24.0;
constexpr double LAMP_SHADOW_HALF_ANGLE = 73.0 * std::numbers::pi / 180.0;

// A 24-bit depth buffer's units: the shadow maps' r runs from 0 to this.
constexpr float SHADOW_DEPTH_UNITS = 16777215.0f;

// The halos' proxies: a disc at each light, this many metres across.
constexpr float HALO_PROXY_RADII[HALO_LIGHTS] = {0.2f, 0.45f, 0.8f};

// The puddles: the ripples' speed and scale, and how far they bend the reflection.
constexpr float RIPPLE_STRENGTH = 0.07f;
constexpr float RIPPLE_SCALE = 1.4f;  // ripple tiles a cobble texture's repeat (1.5 m), so each tile is about 1 m

// The finale sign ignites once it is this close and on screen.
constexpr float FINALE_IGNITION_DISTANCE = 24.0f;

constexpr float VERTICAL_FIELD_OF_VIEW = 70.0f * std::numbers::pi_v<float> / 180.0f;
constexpr float NEAR_PLANE = 0.1f;
constexpr float FAR_PLANE = 100.0f;

// The draws of the frame being drawn.
int drawCount = 0;

// --- Small helpers

void SetEnvironment(GLuint index, float x, float y, float z, float w)
{
    glProgramEnvParameter4fARB(GL_VERTEX_PROGRAM_ARB, index, x, y, z, w);
}

void SetEnvironment(GLuint index, Vector3 vector, float w)
{
    SetEnvironment(index, vector.x, vector.y, vector.z, w);
}

void SetEnvironment(GLuint index, const GLfloat value[4])
{
    glProgramEnvParameter4fvARB(GL_VERTEX_PROGRAM_ARB, index, value);
}

// color[0..2] + add x amount, alpha 1, into to.
void AddColor(const GLfloat color[4], Vector3 add, float amount, GLfloat (&to)[4])
{
    to[0] = std::min(color[0] + add.x * amount, 1.0f);
    to[1] = std::min(color[1] + add.y * amount, 1.0f);
    to[2] = std::min(color[2] + add.z * amount, 1.0f);
    to[3] = 1.0f;
}

void BindTexture(GLenum unit, GLenum target, GLuint texture)
{
    glActiveTexture(unit);
    glBindTexture(target, texture);
    glEnable(target);
}

void DrawStrip(const StripMesh &mesh)
{
    glDrawArrays(GL_TRIANGLE_STRIP, 0, mesh.vertexCount);
    drawCount++;
}

void CallList(GLuint list)
{
    glCallList(list);
    drawCount++;
}

Vector3 SignColor(int sign)
{
    return Vector3{NEON_SIGNS[sign].color[0], NEON_SIGNS[sign].color[1], NEON_SIGNS[sign].color[2]};
}

// The halos' billboards stand this far towards the camera from their lights (out of the lamp's shade, off the wall),
// so the depth test hides them only behind what is really in front.
constexpr float LAMP_HALO_LIFT = 0.5f;
constexpr float SIGN_HALO_LIFT = 0.8f;

Vector3 HaloPlace(Vector3 light, const Camera &camera, float lift)
{
    return light + xodk::math::Normalize(camera.position - light) * lift;
}

// Where a sign's halo is: a little in front of its middle.
Vector3 SignHaloCenter(const SignPlacement &placement)
{
    return placement.center + Cross(placement.right, placement.up) * 0.12f;
}

// --- Vertex arrays

// Points the arrays at a BumpVertex buffer: position, normal, texture coordinates 0, and with tangents the tangent and
// binormal as texture coordinates 1 and 2.
void UseBumpArrays(const StripMesh &mesh, bool tangents)
{
    glBindBuffer(GL_ARRAY_BUFFER, mesh.buffer);
    constexpr GLsizei STRIDE = sizeof(BumpVertex);
    glEnableClientState(GL_VERTEX_ARRAY);
    glVertexPointer(3, GL_FLOAT, STRIDE, reinterpret_cast<const void *>(offsetof(BumpVertex, position)));
    glEnableClientState(GL_NORMAL_ARRAY);
    glNormalPointer(GL_FLOAT, STRIDE, reinterpret_cast<const void *>(offsetof(BumpVertex, normal)));
    glClientActiveTexture(GL_TEXTURE0);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glTexCoordPointer(2, GL_FLOAT, STRIDE, reinterpret_cast<const void *>(offsetof(BumpVertex, textureCoordinates)));
    if (!tangents)
        return;
    glClientActiveTexture(GL_TEXTURE1);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glTexCoordPointer(3, GL_FLOAT, STRIDE, reinterpret_cast<const void *>(offsetof(BumpVertex, tangent)));
    glClientActiveTexture(GL_TEXTURE2);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glTexCoordPointer(3, GL_FLOAT, STRIDE, reinterpret_cast<const void *>(offsetof(BumpVertex, binormal)));
    glClientActiveTexture(GL_TEXTURE0);
}

void UseBannerArrays(const StripMesh &mesh)
{
    glBindBuffer(GL_ARRAY_BUFFER, mesh.buffer);
    glEnableClientState(GL_VERTEX_ARRAY);
    glVertexPointer(3, GL_FLOAT, sizeof(BannerVertex), reinterpret_cast<const void *>(offsetof(BannerVertex, position)));
    glClientActiveTexture(GL_TEXTURE0);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glTexCoordPointer(2, GL_FLOAT, sizeof(BannerVertex), reinterpret_cast<const void *>(offsetof(BannerVertex, textureCoordinates)));
}

void StopArrays()
{
    for (GLenum unit : {GL_TEXTURE2, GL_TEXTURE1, GL_TEXTURE0}) {
        glClientActiveTexture(unit);
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    }
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

// --- The camera, lights and parameters

void SetCamera(const FrameState &frame)
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    double top = NEAR_PLANE * std::tan(VERTICAL_FIELD_OF_VIEW / 2.0f);
    double right = top * frame.aspectRatio;
    glFrustum(-right, right, -top, top, NEAR_PLANE, FAR_PLANE);
    glMatrixMode(GL_MODELVIEW);
    glLoadMatrixf(MakeViewMatrix(frame.camera).Data());
}

// The fixed-function lights, given in world space (the view matrix is on the modelview stack): the lamp and the two
// neon fills.
void PlaceFixedFunctionLights(const Lamp &lamp)
{
    const GLfloat lampPosition[4] = {lamp.bulb.x, lamp.bulb.y, lamp.bulb.z, 1.0f};
    glLightfv(GL_LIGHT0, GL_POSITION, lampPosition);
    for (int fill = 0; fill < 2; fill++) {
        GLenum light = static_cast<GLenum>(GL_LIGHT1 + fill);
        const GLfloat position[4] = {NEON_FILL_POSITIONS[fill].x, NEON_FILL_POSITIONS[fill].y, NEON_FILL_POSITIONS[fill].z, 1.0f};
        glLightfv(light, GL_POSITION, position);
    }
}

// The way the lamp's shade points (down along the swing) and its cone's edge, for VP_BUMP_SHADOW and the fixed-function
// spot light.
void SetLampCone(const Lamp &lamp)
{
    Vector3 down = xodk::math::Normalize(lamp.bulb - LAMP_PIVOT);
    SetEnvironment(environment::LAMP_DIRECTION, down, 0.0f);
    float inner = std::cos(LAMP_CONE_INNER * std::numbers::pi_v<float> / 180.0f);
    float outer = std::cos(LAMP_CONE_OUTER * std::numbers::pi_v<float> / 180.0f);
    float scale = 1.0f / (inner - outer);
    SetEnvironment(environment::LAMP_CONE, scale, -outer * scale, 0.0f, 0.0f);
    const GLfloat direction[3] = {down.x, down.y, down.z};
    glLightfv(GL_LIGHT0, GL_SPOT_DIRECTION, direction);
}

// The fog of a frame: its colour (before the lightning's) and density.
struct Haze {
    const GLfloat *color;
    float density;
};

Haze HazeOf(const FrameState &frame)
{
    if (!frame.mist || !HasFeature(frame.mode, BreakdownMode::ATMOSPHERE))
        return Haze{THIN_FOG_COLOR, THIN_FOG_DENSITY};
    return Haze{THICK_FOG_COLOR, THIN_FOG_DENSITY + FOG_THICKENING * frame.fog};
}

// The environment parameters every program reads, for this frame.
void SetFrameParameters(const FrameState &frame, const Lamp &lamp, const Haze &haze)
{
    SetEnvironment(environment::LIGHT_POSITION, lamp.bulb, 1.0f);
    SetEnvironment(environment::LIGHT_COLOR, LAMP_COLOR);
    SetEnvironment(environment::LIGHT_FACTORS, LAMP_ATTENUATION, 1.0f, haze.density * std::numbers::log2e_v<float>, 0.0f);
    GLfloat ambient[4];
    AddColor(AMBIENT, FLASH_AMBIENT, frame.flash, ambient);
    SetEnvironment(environment::AMBIENT, ambient);
    SetEnvironment(environment::NEON_POSITION, NEON_FILL_POSITIONS[0], 1.0f);
    SetEnvironment(environment::BUMP_FACTORS, 1.0f / (LAMP_RANGE * LAMP_RANGE), 1.0f, 0.5f, FILL_ATTENUATION);
    SetLampCone(lamp);
    SetEnvironment(environment::EYE_POSITION, frame.camera.position, 1.0f);
    GLfloat fog[4];
    AddColor(haze.color, FLASH_HAZE, frame.flash, fog);
    SetEnvironment(environment::FOG_COLOR, fog);

    // The rain: a 14 x 11 x 14 m volume around the camera, falling 9 m a second, its streaks 0.45 m long.
    constexpr float RAIN_WIDTH = 14.0f;
    constexpr float RAIN_HEIGHT = 11.0f;
    constexpr float RAIN_SPEED = 9.0f;
    Vector3 eye = frame.camera.position;
    float fall = std::fmod(frame.animationSeconds * RAIN_SPEED / RAIN_HEIGHT, 1.0f);
    SetEnvironment(environment::RAIN_OFFSET, 0.5f - eye.x / RAIN_WIDTH, -fall, 0.5f - eye.z / RAIN_WIDTH, 0.0f);
    SetEnvironment(environment::RAIN_SIZE, RAIN_WIDTH, RAIN_HEIGHT, RAIN_WIDTH, 0.0f);
    SetEnvironment(environment::RAIN_ORIGIN, eye.x - RAIN_WIDTH / 2.0f, 0.0f, eye.z - RAIN_WIDTH / 2.0f, 1.0f);
    SetEnvironment(environment::RAIN_TAIL, 0.06f, 0.45f, 0.0f, 0.0f);
    // The streaks catch the lightning.
    float glint = 1.0f + 3.0f * frame.flash;
    SetEnvironment(environment::RAIN_COLOR, 0.32f * glint, 0.36f * glint, 0.45f * glint, 1.0f);
}

// The fog's density and the colours lightning changes: the sky (clear colour), GL's fog and the fixed-function ambient
// light.
void SetFlashColors(const Haze &haze, float flash)
{
    glFogf(GL_FOG_DENSITY, haze.density);
    GLfloat sky[4];
    AddColor(haze.color, FLASH_SKY, flash, sky);
    glClearColor(sky[0], sky[1], sky[2], 1.0f);
    GLfloat fog[4];
    AddColor(haze.color, FLASH_HAZE, flash, fog);
    glFogfv(GL_FOG_COLOR, fog);
    GLfloat ambient[4];
    AddColor(AMBIENT, FLASH_AMBIENT, flash, ambient);
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, ambient);
}

// --- The street, walls and props

// The surfaces and their textures, in the order they are drawn.
enum class SurfaceTextures : uint8_t { COBBLES, BRICKS, GRIME, PAINT };

void BindSurfaceTextures(const Textures &textures, SurfaceTextures which, bool normalMap)
{
    GLuint diffuse = textures.grimeDiffuse;
    GLuint normal = textures.grimeNormal;
    if (which == SurfaceTextures::COBBLES) {
        diffuse = textures.cobbleDiffuse;
        normal = textures.cobbleNormal;
    } else if (which == SurfaceTextures::BRICKS) {
        diffuse = textures.wallDiffuse;
        normal = textures.wallNormal;
    } else if (which == SurfaceTextures::PAINT) {
        diffuse = textures.backingDiffuse;
    }
    BindTexture(GL_TEXTURE0, GL_TEXTURE_2D, diffuse);
    if (normalMap)
        BindTexture(GL_TEXTURE1, GL_TEXTURE_2D, normal);
}

// The street and walls from their vertex buffers and the props from their display lists, with the textures bound for
// each (the normal maps on unit 1 when normalMaps).
void DrawSurfaces(const Scene &scene, const Textures &textures, bool normalMaps, bool textured, bool street = true)
{
    if (textured && street)
        BindSurfaceTextures(textures, SurfaceTextures::COBBLES, normalMaps);
    if (street) {
        UseBumpArrays(scene.street, normalMaps);
        DrawStrip(scene.street);
    }
    if (textured)
        BindSurfaceTextures(textures, SurfaceTextures::BRICKS, normalMaps);
    UseBumpArrays(scene.walls, normalMaps);
    DrawStrip(scene.walls);
    StopArrays();
    CallList(scene.brickProps);
    if (textured)
        BindSurfaceTextures(textures, SurfaceTextures::GRIME, normalMaps);
    CallList(scene.grimeProps);
    if (textured)
        BindSurfaceTextures(textures, SurfaceTextures::PAINT, normalMaps);
    CallList(scene.signBackings);
}

// Gives VP_BUMP_SHADOW a shadow map's lookup (its rows in env[0..3]) and binds the map to unit 3.
void UseShadowMap(const ShadowMap &map)
{
    const xodk::math::Matrix4 &lookup = map.lookup;
    for (GLuint row = 0; row < 4; row++) {
        auto component = static_cast<size_t>(row);
        const float *columns = lookup.Data();
        SetEnvironment(environment::SHADOW_MATRIX + row, columns[component], columns[4 + component], columns[8 + component], columns[12 + component]);
    }
    auto size = static_cast<float>(map.size);
    SetEnvironment(environment::SHADOW_LIMITS, size, size, SHADOW_DEPTH_UNITS, 0.0f);
    BindTexture(GL_TEXTURE3, GL_TEXTURE_2D, map.texture);
}

// Per-pixel lighting: VP_BUMP_SHADOW and the bump combiners, all eight stages (with the lamp's shadows when shadowed)
// or the two-stage baseline. While lightning flashes, its light from the sky takes the lamp's place, with the sky's
// shadows. GL's fog gives the combiners' FOG register its factor, from the program's fog coordinate.
void DrawBumpedSurfaces(const Scene &scene, const Textures &textures, const Programs &programs, const Passes &passes, const Lamp &lamp,
                        bool shadowed, float flash, float shadowStrength)
{
    glEnable(GL_VERTEX_PROGRAM_ARB);
    glBindProgramARB(GL_VERTEX_PROGRAM_ARB, programs.bump);
    BindTexture(GL_TEXTURE2, GL_TEXTURE_CUBE_MAP, textures.normalizationCubeMap);
    // Lightning flares the walls and puddles through the stages' constants.
    BumpLighting lighting = BUMP_LIGHTING;
    lighting.shadowStrength = shadowStrength;
    bool skyLight = flash > FLASH_SHADOWS && passes.sky.drawn;
    AddColor(BUMP_LIGHTING.ambient, FLASH_AMBIENT, skyLight ? flash * 0.35f : flash, lighting.ambient);
    AddColor(BUMP_LIGHTING.specularColor, FLASH_SPECULAR, flash, lighting.specularColor);
    if (skyLight) {
        // The flash as a light far up the sky direction, with no falloff, shadowed by the sky's map.
        SetEnvironment(environment::LIGHT_POSITION, SKY_DIRECTION * -1000.0f, 1.0f);
        SetEnvironment(environment::BUMP_FACTORS, 0.0f, 1.0f, 0.5f, FILL_ATTENUATION);
        SetEnvironment(environment::LAMP_CONE, 0.0f, 1.0f, 0.0f, 0.0f);
        const GLfloat none[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        AddColor(none, FLASH_LIGHT, std::min(1.0f, flash * 1.4f), lighting.lampColor);
        UseShadowMap(passes.sky);
    } else if (shadowed) {
        UseShadowMap(passes.lamp);
    }
    SetUpBumpCombiners(lighting, skyLight || shadowed);
    glEnable(GL_REGISTER_COMBINERS_NV);
    glEnable(GL_FOG);
    DrawSurfaces(scene, textures, true, true);
    glDisable(GL_FOG);
    ResetShaderState();
    SetEnvironment(environment::LIGHT_POSITION, lamp.bulb, 1.0f);
    SetEnvironment(environment::BUMP_FACTORS, 1.0f / (LAMP_RANGE * LAMP_RANGE), 1.0f, 0.5f, FILL_ATTENUATION);
    SetLampCone(lamp);
}

void SetFixedFunctionLighting(bool enabled)
{
    for (GLenum capability : {GL_LIGHTING, GL_LIGHT0, GL_LIGHT1, GL_LIGHT2, GL_FOG}) {
        if (enabled)
            glEnable(capability);
        else
            glDisable(capability);
    }
}

// The baseline: unit 0's albedo modulated by fixed-function lighting, and GL's fog.
void DrawLitSurfaces(const Scene &scene, const Textures &textures)
{
    SetFixedFunctionLighting(true);
    glActiveTexture(GL_TEXTURE0);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    DrawSurfaces(scene, textures, false, true);
    SetFixedFunctionLighting(false);
    ResetShaderState();
}

// --- The lamp, banners and signs

void DrawLampFixture(const Scene &scene, const Textures &textures, const Lamp &lamp, bool textured)
{
    if (textured) {
        BindTexture(GL_TEXTURE0, GL_TEXTURE_2D, textures.grimeDiffuse);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        glColor3f(0.35f, 0.33f, 0.3f);
        glEnable(GL_FOG);
    }
    glPushMatrix();
    glTranslatef(LAMP_PIVOT.x, LAMP_PIVOT.y, LAMP_PIVOT.z);
    glRotatef(lamp.angle * 180.0f / std::numbers::pi_v<float>, 0.0f, 0.0f, 1.0f);
    CallList(scene.lampFixture);
    glPopMatrix();
    glDisable(GL_FOG);
    ResetShaderState();
}

// The banner's two waves at animation time seconds: their phases (and the quarter turn later for the cosines).
void SetBannerParameters(const BannerPlacement &banner, float seconds)
{
    constexpr float QUARTER_TURN = std::numbers::pi_v<float> / 2.0f;
    constexpr float AMPLITUDE = 0.22f;
    float waveA = seconds * 2.3f + banner.phase;
    float waveB = seconds * 3.1f + banner.phase * 1.7f;
    float acrossSquared = xodk::math::Dot(banner.across, banner.across);
    float downSquared = xodk::math::Dot(banner.down, banner.down);
    SetEnvironment(environment::BANNER_TOP_LEFT, banner.topLeft, 1.0f);
    SetEnvironment(environment::BANNER_ACROSS, banner.across, 0.0f);
    SetEnvironment(environment::BANNER_DOWN, banner.down, 0.0f);
    SetEnvironment(environment::BANNER_FACING, banner.normal, 0.0f);
    SetEnvironment(environment::BANNER_WAVES, waveA, waveA + QUARTER_TURN, waveB, waveB + QUARTER_TURN);
    SetEnvironment(environment::BANNER_ACROSS_SLOPE, banner.across / acrossSquared, AMPLITUDE);
    SetEnvironment(environment::BANNER_DOWN_SLOPE, banner.down / downSquared, 0.0f);
    SetEnvironment(environment::BANNER_VINYL, banner.vinyl, 1.0f);
}

// The light the printed side reflects (its ink is in the print); the back is the vinyl's colour.
constexpr Vector3 PRINT_WHITE = {0.95f, 0.95f, 0.95f};

// Each banner's two sides: the printed one (facing banner.normal) shows its print, the back the vinyl's plain colour,
// so the print never shows mirrored; both lose what is torn away (the print's alpha, by the alpha test). The grid
// turns clockwise seen from the printed side.
void BeginBannerSide(bool printed, GLuint print)
{
    glFrontFace(GL_CW);
    glCullFace(printed ? GL_BACK : GL_FRONT);
    BindTexture(GL_TEXTURE0, GL_TEXTURE_2D, print);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.5f);
    if (printed) {
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        return;
    }
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE);
    glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_REPLACE);
    glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_RGB, GL_PRIMARY_COLOR);
    glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_ALPHA, GL_REPLACE);
    glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_ALPHA, GL_TEXTURE);
}

void EndBannerSides()
{
    glFrontFace(GL_CCW);
    glCullFace(GL_BACK);
    glDisable(GL_ALPHA_TEST);
}

// The banners waving: VP_BANNER, the sign's text printed on the vinyl (GL_DECAL), the fog added by the color sum.
// Untextured (the wireframe), they are bright magenta lines, both sides at once.
void DrawWavingBanners(const Scene &scene, const Textures &textures, const Programs &programs, float seconds, bool textured)
{
    if (!textured)
        SetEnvironment(environment::AMBIENT, 1.0f, 1.0f, 1.0f, 1.0f);
    glEnable(GL_VERTEX_PROGRAM_ARB);
    glBindProgramARB(GL_VERTEX_PROGRAM_ARB, programs.banner);
    glEnable(GL_COLOR_SUM);
    UseBannerArrays(scene.banner);
    for (const BannerPlacement &banner : BANNER_PLACEMENTS) {
        SetBannerParameters(banner, seconds);
        if (!textured) {
            SetEnvironment(environment::BANNER_VINYL, 1.0f, 0.2f, 0.9f, 1.0f);
            glDisable(GL_CULL_FACE);
            DrawStrip(scene.banner);
            glEnable(GL_CULL_FACE);
            continue;
        }
        for (bool printed : {true, false}) {
            BeginBannerSide(printed, textures.bannerPrints[banner.print]);
            SetEnvironment(environment::BANNER_VINYL, printed ? PRINT_WHITE : banner.vinyl, 1.0f);
            DrawStrip(scene.banner);
        }
    }
    StopArrays();
    EndBannerSides();
    glDisable(GL_COLOR_SUM);
    ResetShaderState();
    SetEnvironment(environment::AMBIENT, AMBIENT);
}

// A camera-facing or placed quad of GL_QUADS: centre, its half extents along right and up, t = 0 at the top.
void EmitSprite(Vector3 center, Vector3 halfRight, Vector3 halfUp)
{
    const Vector3 corners[4] = {center - halfRight - halfUp, center + halfRight - halfUp, center + halfRight + halfUp, center - halfRight + halfUp};
    constexpr float COORDINATES[4][2] = {{0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f}};
    for (int corner = 0; corner < 4; corner++) {
        glTexCoord2f(COORDINATES[corner][0], COORDINATES[corner][1]);
        glVertex3f(corners[corner].x, corners[corner].y, corners[corner].z);
    }
}

void BeginAdditive()
{
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glDepthMask(GL_FALSE);
}

void EndBlending()
{
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

// An element of a fixture: its part of the atlas on a quad at its place on the fixture.
void EmitElement(const SignPlacement &placement, const SignElement &element)
{
    Vector3 center = placement.center + placement.right * element.x + placement.up * element.y;
    Vector3 halfRight = placement.right * (element.width * 0.5f);
    Vector3 halfUp = placement.up * (element.height * 0.5f);
    const Vector3 corners[4] = {center - halfRight - halfUp, center + halfRight - halfUp, center + halfRight + halfUp, center - halfRight + halfUp};
    float left = static_cast<float>(element.rect.x) / ATLAS_WIDTH;
    float right = static_cast<float>(element.rect.x + element.rect.width) / ATLAS_WIDTH;
    float top = static_cast<float>(element.rect.y) / ATLAS_HEIGHT;
    float bottom = static_cast<float>(element.rect.y + element.rect.height) / ATLAS_HEIGHT;
    const float coordinates[4][2] = {{left, bottom}, {right, bottom}, {right, top}, {left, top}};
    for (int corner = 0; corner < 4; corner++) {
        glTexCoord2f(coordinates[corner][0], coordinates[corner][1]);
        glVertex3f(corners[corner].x, corners[corner].y, corners[corner].z);
    }
}

// The fixtures (signs.hpp): a wash of each one's colour around it, then every element in its colour (a little
// whitened, as hot tubes are) at its animation's brightness, all from the atlas in one draw.
void DrawFixtures(const Textures &textures, float seconds)
{
    glBindTexture(GL_TEXTURE_2D, textures.haloFlare);
    glBegin(GL_QUADS);
    for (const NeonFixture &fixture : NEON_FIXTURES) {
        const SignPlacement &placement = fixture.placement;
        Vector3 wash = fixture.glow * 0.22f;
        glColor3f(wash.x, wash.y, wash.z);
        EmitSprite(placement.center, placement.right * (placement.width * 0.7f + 0.25f), placement.up * (placement.height * 0.7f + 0.25f));
    }
    glEnd();
    drawCount++;
    glBindTexture(GL_TEXTURE_2D, textures.neonAtlas);
    glBegin(GL_QUADS);
    for (const NeonFixture &fixture : NEON_FIXTURES) {
        for (int index = fixture.firstElement; index < fixture.firstElement + fixture.elementCount; index++) {
            const SignElement &element = SIGN_ELEMENTS[index];
            float brightness = ElementBrightness(element, seconds);
            if (brightness <= 0.0f)
                continue;
            Vector3 color = (element.color * 0.8f + Vector3{0.2f, 0.2f, 0.2f}) * brightness;
            glColor3f(color.x, color.y, color.z);
            EmitElement(fixture.placement, element);
        }
    }
    glEnd();
    drawCount++;
}

// The signs' tubes (their textures, added to the frame), each with a soft wash of its colour on the wall around it,
// and the hero sign's halo facing the camera at visibility (its occlusion query's share), depth-tested: what stands in
// front of the sign covers its glow.
void DrawNeonSigns(const Textures &textures, float seconds, const Camera &camera, float visibility)
{
    BeginAdditive();
    glActiveTexture(GL_TEXTURE0);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    for (int sign = 0; sign < NEON_SIGN_COUNT; sign++) {
        const SignPlacement &placement = SIGN_PLACEMENTS[sign];
        Vector3 color = SignColor(sign) * 0.35f;
        glBindTexture(GL_TEXTURE_2D, textures.haloFlare);
        glColor3f(color.x, color.y, color.z);
        glBegin(GL_QUADS);
        EmitSprite(placement.center, placement.right * (placement.width * 0.75f), placement.up * (placement.height * 1.1f));
        glEnd();
        drawCount++;
        glBindTexture(GL_TEXTURE_2D, textures.neonSigns[sign]);
        glColor3f(1.0f, 1.0f, 1.0f);
        glBegin(GL_QUADS);
        EmitSprite(placement.center, placement.right * (placement.width / 2.0f), placement.up * (placement.height / 2.0f));
        glEnd();
        drawCount++;
        Vector3 halo = SignColor(sign) * (0.4f * visibility);
        if (visibility > 0.0f) {
            glBindTexture(GL_TEXTURE_2D, textures.haloFlare);
            glColor3f(halo.x, halo.y, halo.z);
            glBegin(GL_QUADS);
            EmitSprite(HaloPlace(SignHaloCenter(placement), camera, SIGN_HALO_LIFT), CameraRight(camera) * 1.7f, CameraUp(camera) * 0.95f);
            glEnd();
            drawCount++;
        }
    }
    DrawFixtures(textures, seconds);
    EndBlending();
    ResetShaderState();
}

// The lamp's halo, facing the camera, at visibility, depth-tested: a banner or wall in front of the lamp covers it.
void DrawLampHalo(const Textures &textures, const Lamp &lamp, const Camera &camera, float visibility)
{
    if (visibility <= 0.0f)
        return;
    BeginAdditive();
    BindTexture(GL_TEXTURE0, GL_TEXTURE_2D, textures.haloFlare);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glColor3f(LAMP_COLOR[0] * visibility, LAMP_COLOR[1] * visibility, LAMP_COLOR[2] * visibility);
    glBegin(GL_QUADS);
    EmitSprite(HaloPlace(lamp.bulb, camera, LAMP_HALO_LIFT), CameraRight(camera) * 1.25f, CameraUp(camera) * 1.25f);
    glEnd();
    drawCount++;
    EndBlending();
    ResetShaderState();
}

// --- Steam, mist, the finale sign and rain

// The fill the puffs may take: none is drawn nearer than PUFF_NEAREST metres or behind the camera, those within
// PUFF_FADE metres fade out as the camera nears, and none is larger on screen than PUFF_LARGEST times its distance
// (about a twelfth of the screen's height), so a puff the camera flies into does not cover the screen many times over.
constexpr float PUFF_NEAREST = 2.0f;
constexpr float PUFF_FADE = 5.0f;
constexpr float PUFF_FAINTEST = 0.03f;  // a puff fainter than this is not drawn
constexpr float PUFF_LARGEST = 0.15f;

// The steam's puffs, camera-facing, each turning slowly and growing as it rises, in the light where it is,
// alpha-blended without depth writes, with GL's fog.
void DrawSteam(const Textures &textures, const std::array<Puff, STEAM_PUFFS> &puffs, const Camera &camera)
{
    Vector3 forward = CameraForward(camera);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glEnable(GL_FOG);
    BindTexture(GL_TEXTURE0, GL_TEXTURE_2D, textures.steamPuff);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    Vector3 right = CameraRight(camera);
    Vector3 up = CameraUp(camera);
    glBegin(GL_QUADS);
    for (const Puff &puff : puffs) {
        if (puff.age >= puff.life)
            continue;
        float distance = xodk::math::Dot(puff.position - camera.position, forward);
        if (distance < PUFF_NEAREST)
            continue;
        float nearFade = std::min(1.0f, (distance - PUFF_NEAREST) / (PUFF_FADE - PUFF_NEAREST));
        if (puff.alpha * nearFade < PUFF_FAINTEST)
            continue;
        glColor4f(puff.color.x, puff.color.y, puff.color.z, puff.alpha * nearFade);
        float progress = puff.age / puff.life;
        float size = std::min((0.35f + 1.9f * progress) * puff.size, PUFF_LARGEST * distance);
        float angle = puff.spin + puff.age * 0.3f * puff.spin;
        Vector3 halfRight = (right * std::cos(angle) + up * std::sin(angle)) * size;
        Vector3 halfUp = (up * std::cos(angle) - right * std::sin(angle)) * size;
        EmitSprite(puff.position, halfRight, halfUp);
    }
    glEnd();
    drawCount++;
    glDisable(GL_FOG);
    EndBlending();
    ResetShaderState();
}

// The ground mist (atmosphere.hpp): its sheets' cells, each corner in its light and as opaque as the mist is there,
// faded out near the camera (clear within MIST_CLEAR metres, full from MIST_FULL; cells clear at all four corners are
// not drawn, which saves most of a sheet's fill), textured with two layers of the mist's noise drifting different ways,
// alpha-blended without depth writes, with GL's fog.
constexpr float MIST_CLEAR = 8.0f;
constexpr float MIST_FULL = 15.0f;
constexpr float MIST_SCALE_ACROSS[2] = {0.08f, 0.13f};  // noise repeats a metre, each layer across and along the alley
constexpr float MIST_SCALE_ALONG[2] = {0.08f, 0.05f};
constexpr Vector2 MIST_DRIFT[2] = {{0.015f, 0.025f}, {-0.011f, 0.018f}};  // texture units a second

void EmitMistCorner(const MistCorner &corner, float alpha, const std::array<Vector2, 2> &offsets)
{
    glColor4f(corner.color.x, corner.color.y, corner.color.z, alpha);
    for (int layer = 0; layer < 2; layer++) {
        glMultiTexCoord2f(static_cast<GLenum>(GL_TEXTURE0 + layer), corner.position.x * MIST_SCALE_ACROSS[layer] + offsets[layer].x,
                          corner.position.z * MIST_SCALE_ALONG[layer] + offsets[layer].y);
    }
    glVertex3f(corner.position.x, corner.position.y, corner.position.z);
}

void DrawGroundMist(const Textures &textures, const std::array<MistSheet, MIST_SHEETS> &sheets, const FrameState &frame)
{
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glEnable(GL_FOG);
    for (GLenum unit : {GL_TEXTURE1, GL_TEXTURE0}) {
        BindTexture(unit, GL_TEXTURE_2D, textures.mistNoise);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    }
    Vector3 eye = frame.camera.position;
    for (int sheet = 0; sheet < MIST_SHEETS; sheet++) {
        const MistSheet &corners = sheets[sheet];
        std::array<float, MIST_CORNERS> alphas;
        for (int index = 0; index < MIST_CORNERS; index++) {
            float distance = std::hypot(corners[index].position.x - eye.x, corners[index].position.z - eye.z);
            alphas[index] = corners[index].alpha * SmoothStep(MIST_CLEAR, MIST_FULL, distance);
        }
        // Each sheet's layers start elsewhere in the noise, so the two sheets differ.
        std::array<Vector2, 2> offsets;
        for (int layer = 0; layer < 2; layer++) {
            offsets[layer] = Vector2{MIST_DRIFT[layer].x * frame.animationSeconds + 0.37f * static_cast<float>(sheet),
                                     MIST_DRIFT[layer].y * frame.animationSeconds + 0.61f * static_cast<float>(sheet)};
        }
        glBegin(GL_QUADS);
        for (int row = 0; row < MIST_ROWS; row++) {
            for (int column = 0; column < MIST_COLUMNS; column++) {
                int first = row * (MIST_COLUMNS + 1) + column;
                const int cell[4] = {first, first + 1, first + MIST_COLUMNS + 2, first + MIST_COLUMNS + 1};
                if (std::max({alphas[cell[0]], alphas[cell[1]], alphas[cell[2]], alphas[cell[3]]}) < 0.004f)
                    continue;
                for (int index : cell)
                    EmitMistCorner(corners[index], alphas[index], offsets);
            }
        }
        glEnd();
        drawCount++;
    }
    glEnable(GL_CULL_FACE);
    glDisable(GL_FOG);
    EndBlending();
    ResetShaderState();
}

// The finale sign, added to the frame: a halo that follows its brightness, each letter's part of the texture at that
// letter's brightness (the parts meet halfway between letters), and the sparks as short falling streaks.
void DrawFinaleSign(const Textures &textures, const FinaleSign &finale, float visibility)
{
    if (finale.state == SignState::DARK)
        return;
    BeginAdditive();
    glActiveTexture(GL_TEXTURE0);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    const SignPlacement &placement = FINALE_PLACEMENT;
    Vector3 color{FINALE_COLOR[0], FINALE_COLOR[1], FINALE_COLOR[2]};
    Vector3 halo = color * ((0.45f * finale.average + 0.3f * finale.settle) * visibility);
    glBindTexture(GL_TEXTURE_2D, textures.haloFlare);
    glColor3f(halo.x, halo.y, halo.z);
    glBegin(GL_QUADS);
    EmitSprite(placement.center, placement.right * (placement.width * 0.6f), placement.up * (placement.height * 1.1f));
    glEnd();
    drawCount++;

    glBindTexture(GL_TEXTURE_2D, textures.finaleSign);
    Vector3 left = placement.center - placement.right * (placement.width * 0.5f);
    Vector3 halfUp = placement.up * (placement.height * 0.5f);
    glBegin(GL_QUADS);
    for (int letter = 0; letter < FINALE_LETTERS; letter++) {
        const LetterSpan &span = finale.letters[static_cast<size_t>(letter)];
        if (span.end <= span.start)
            continue;
        float start = letter == 0 ? 0.0f : (finale.letters[static_cast<size_t>(letter - 1)].end + span.start) * 0.5f;
        float end = letter == FINALE_LETTERS - 1 ? 1.0f : (span.end + finale.letters[static_cast<size_t>(letter + 1)].start) * 0.5f;
        float brightness = std::min(finale.brightness[static_cast<size_t>(letter)], 1.0f);
        glColor3f(brightness, brightness, brightness);
        Vector3 from = left + placement.right * (start * placement.width);
        Vector3 to = left + placement.right * (end * placement.width);
        glTexCoord2f(start, 1.0f);
        glVertex3f(from.x - halfUp.x, from.y - halfUp.y, from.z - halfUp.z);
        glTexCoord2f(end, 1.0f);
        glVertex3f(to.x - halfUp.x, to.y - halfUp.y, to.z - halfUp.z);
        glTexCoord2f(end, 0.0f);
        glVertex3f(to.x + halfUp.x, to.y + halfUp.y, to.z + halfUp.z);
        glTexCoord2f(start, 0.0f);
        glVertex3f(from.x + halfUp.x, from.y + halfUp.y, from.z + halfUp.z);
    }
    glEnd();
    drawCount++;

    glDisable(GL_TEXTURE_2D);
    glBegin(GL_LINES);
    for (const Spark &spark : finale.sparks) {
        if (spark.age >= spark.life)
            continue;
        float heat = 1.0f - spark.age / spark.life;
        Vector3 tail = spark.position - spark.velocity * 0.035f;
        glColor3f(heat, 0.75f * heat, 0.4f * heat * heat);
        glVertex3f(spark.position.x, spark.position.y, spark.position.z);
        glColor3f(0.0f, 0.0f, 0.0f);
        glVertex3f(tail.x, tail.y, tail.z);
    }
    glEnd();
    drawCount++;
    EndBlending();
    ResetShaderState();
}

// The rain on the water, added to the frame: each drop's ring lying on the street, growing and fading, and for a moment
// a crown of droplets thrown up; the drips falling as short streaks. Brighter in lightning, fading with distance.
void DrawRainImpacts(const Textures &textures, const Atmosphere &atmosphere, const FrameState &frame)
{
    BeginAdditive();
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    BindTexture(GL_TEXTURE0, GL_TEXTURE_2D, textures.rippleRing);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    float glow = 1.0f + 2.0f * frame.flash;
    glBegin(GL_QUADS);
    for (const Impact &impact : atmosphere.impacts) {
        if (impact.age >= impact.life)
            continue;
        float progress = impact.age / impact.life;
        float distance = xodk::math::Length(impact.position - frame.camera.position);
        float fade = (1.0f - progress) * (1.0f - progress) * std::clamp(1.4f - distance / 14.0f, 0.0f, 1.0f);
        float radius = impact.size * 0.5f * (0.15f + 0.85f * std::sqrt(progress));
        glColor4f(0.75f * glow, 0.8f * glow, 0.9f * glow, (impact.drip ? 0.95f : 0.8f) * fade);
        EmitSprite(impact.position, Vector3{radius, 0.0f, 0.0f}, Vector3{0.0f, 0.0f, -radius});
    }
    glEnd();
    drawCount++;
    glActiveTexture(GL_TEXTURE0);
    glDisable(GL_TEXTURE_2D);
    glBegin(GL_LINES);
    for (const Impact &impact : atmosphere.impacts) {
        float crownSeconds = impact.drip ? 0.22f : 0.14f;
        if (impact.age >= crownSeconds)
            continue;
        float progress = impact.age / crownSeconds;
        float height = (impact.drip ? 0.12f : 0.06f) * std::sin(std::numbers::pi_v<float> * progress);
        float spread = (impact.drip ? 0.09f : 0.05f) * progress;
        float alpha = 0.6f * (1.0f - progress);
        for (int droplet = 0; droplet < 6; droplet++) {
            float angle = static_cast<float>(droplet) * std::numbers::pi_v<float> / 3.0f + impact.size * 7.0f;
            Vector3 base = impact.position + Vector3{std::cos(angle) * spread, 0.0f, std::sin(angle) * spread};
            glColor4f(0.7f * glow, 0.75f * glow, 0.85f * glow, alpha);
            glVertex3f(base.x, base.y + height, base.z);
            glColor4f(0.7f * glow, 0.75f * glow, 0.85f * glow, 0.0f);
            glVertex3f(base.x, base.y + height * 0.4f, base.z);
        }
    }
    for (int place = 0; place < DRIP_PLACES_COUNT; place++) {
        const Drip &drip = atmosphere.drips[static_cast<size_t>(place)];
        if (drip.height <= 0.0f)
            continue;
        Vector3 at = DripPlace(place);
        glColor4f(0.7f * glow, 0.75f * glow, 0.85f * glow, 0.8f);
        glVertex3f(at.x, drip.height, at.z);
        glColor4f(0.7f * glow, 0.75f * glow, 0.85f * glow, 0.0f);
        glVertex3f(at.x, drip.height + 0.25f, at.z);
    }
    glEnd();
    drawCount++;
    EndBlending();
    ResetShaderState();
}

// The rain: VP_RAIN's streaks added to the frame, one draw.
void DrawRain(const Scene &scene, const Programs &programs, float rain)
{
    BeginAdditive();
    glEnable(GL_VERTEX_PROGRAM_ARB);
    glBindProgramARB(GL_VERTEX_PROGRAM_ARB, programs.rain);
    glBindBuffer(GL_ARRAY_BUFFER, scene.rainBuffer);
    glEnableClientState(GL_VERTEX_ARRAY);
    glVertexPointer(3, GL_FLOAT, sizeof(RainVertex), reinterpret_cast<const void *>(offsetof(RainVertex, position)));
    glClientActiveTexture(GL_TEXTURE0);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glTexCoordPointer(1, GL_FLOAT, sizeof(RainVertex), reinterpret_cast<const void *>(offsetof(RainVertex, tail)));
    constexpr float STREAK_SHARE = 0.7f;
    auto streaks = static_cast<GLsizei>(static_cast<float>(scene.rainVertexCount / 2) * STREAK_SHARE * std::clamp(rain, 0.0f, 1.0f));
    glDrawArrays(GL_LINES, 0, streaks * 2);
    drawCount++;
    StopArrays();
    EndBlending();
    ResetShaderState();
}

// --- The passes on framebuffer objects, depth textures and queries

// The matrix that takes world positions to a shadow map's texels (s, t) and depth units (r, for a 24-bit map), for
// the view and the projection the GL has loaded now: VP_BUMP_SHADOW writes these as they are (a program's r is not
// scaled by the GL, and a linear depth texture is read at texel coordinates).
xodk::math::Matrix4 MakeShadowLookup(const xodk::math::Matrix4 &view, int size)
{
    xodk::math::Matrix4 projection{};
    glGetFloatv(GL_PROJECTION_MATRIX, projection.Data());
    float halfSize = static_cast<float>(size) * 0.5f;
    constexpr float HALF_DEPTH = SHADOW_DEPTH_UNITS * 0.5f;
    // t runs up the map, as GL has it (a framebuffer object's first line is its bottom): with t flipped, shadows of
    // casters near the walls landed far from them (checked in xemu 2026-11-27 against a pipe and a door frame).
    xodk::math::Matrix4 scale = xodk::math::MakeScaling(Vector3{halfSize, halfSize, HALF_DEPTH});
    xodk::math::Matrix4 offset = xodk::math::MakeTranslation(Vector3{halfSize, halfSize, HALF_DEPTH});
    return offset * scale * projection * view;
}

// The depths of what casts shadows (walls, props, backings, banners; the street only receives them) seen from a light:
// the lamp's cone (perspective) or the sky's box (orthographic), pushed back by a polygon offset against acne.
void RenderShadowMap(ShadowMap &map, const xodk::math::Matrix4 &view, bool perspective, const Scene &scene, const Textures &textures,
                     const Programs &programs, const FrameState &frame)
{
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, map.framebuffer);
    glViewport(0, 0, map.size, map.size);
    glClear(GL_DEPTH_BUFFER_BIT);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    if (perspective) {
        double side = LAMP_SHADOW_NEAR * std::tan(LAMP_SHADOW_HALF_ANGLE);
        glFrustum(-side, side, -side, side, LAMP_SHADOW_NEAR, LAMP_SHADOW_FAR);
    } else {
        glOrtho(-15.0, 15.0, -30.0, 30.0, 1.0, 150.0);
    }
    map.lookup = MakeShadowLookup(view, map.size);
    glMatrixMode(GL_MODELVIEW);
    glLoadMatrixf(view.Data());
    glDisable(GL_CULL_FACE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.1f, 4.0f);
    // The walls shade only for the sky: the lamp hangs inside the alley, with nothing behind a wall to shade.
    if (!perspective) {
        UseBumpArrays(scene.walls, false);
        DrawStrip(scene.walls);
        StopArrays();
    }
    CallList(scene.brickProps);
    CallList(scene.grimeProps);
    CallList(scene.signBackings);
    DrawWavingBanners(scene, textures, programs, frame.animationSeconds, false);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glEnable(GL_CULL_FACE);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
    glViewport(0, 0, frame.width, frame.height);
    map.drawn = true;
}

constexpr float LAMP_SHADOW_STEP = 0.012f;

// The lamp's view: from the bulb along the lamp's swing (down, tilted with the shade).
xodk::math::Matrix4 MakeLampView(const Lamp &lamp)
{
    Vector3 down = xodk::math::Normalize(lamp.bulb - LAMP_PIVOT);
    return xodk::math::MakeLookAt(lamp.bulb, lamp.bulb + down, Vector3{0.0f, 0.0f, -1.0f});
}

// The sky's view: down the sky direction onto the middle of the alley, from far above.
xodk::math::Matrix4 MakeSkyView()
{
    Vector3 middle{0.0f, 4.0f, -22.0f};
    return xodk::math::MakeLookAt(middle - SKY_DIRECTION * 70.0f, middle, Vector3{0.0f, 0.0f, -1.0f});
}

// Pass 2: the walls, the lamp and the signs mirrored in the street (y = 0) into the reflection's texture, from the
// camera, simply lit (fixed function), user clip plane 0 keeping what is above the street.
constexpr Vector3 REFLECTED_SKY_GLOW = {0.035f, 0.015f, 0.055f};

void RenderReflection(Passes &passes, const Scene &scene, const Textures &textures, const FinaleSign &finale, const FrameState &frame,
                      const Lamp &lamp)
{
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, passes.reflectionFramebuffer);
    glViewport(0, 0, REFLECTION_WIDTH, REFLECTION_HEIGHT);
    // The sky in the water: the frame's sky (the clear colour) brightened and lit by the neon, so open water shows a
    // faint violet sheen rather than nothing.
    GLfloat sky[4];
    glGetFloatv(GL_COLOR_CLEAR_VALUE, sky);
    glClearColor(std::min(sky[0] * 1.6f + REFLECTED_SKY_GLOW.x, 1.0f), std::min(sky[1] * 1.6f + REFLECTED_SKY_GLOW.y, 1.0f),
                 std::min(sky[2] * 1.6f + REFLECTED_SKY_GLOW.z, 1.0f), 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glClearColor(sky[0], sky[1], sky[2], sky[3]);
    SetCamera(frame);
    glMultMatrixf(xodk::math::MakeScaling(Vector3{1.0f, -1.0f, 1.0f}).Data());
    glFrontFace(GL_CW);
    static const GLdouble ABOVE_STREET[4] = {0.0, 1.0, 0.0, 0.0};
    glClipPlane(GL_CLIP_PLANE0, ABOVE_STREET);
    glEnable(GL_CLIP_PLANE0);
    PlaceFixedFunctionLights(lamp);
    SetFixedFunctionLighting(true);
    glActiveTexture(GL_TEXTURE0);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    // The walls and the archway (the brick props): the other props are small in a puddle, and every draw here costs on
    // the console.
    BindSurfaceTextures(textures, SurfaceTextures::BRICKS, false);
    UseBumpArrays(scene.walls, false);
    DrawStrip(scene.walls);
    StopArrays();
    CallList(scene.brickProps);
    SetFixedFunctionLighting(false);
    ResetShaderState();
    DrawLampFixture(scene, textures, lamp, true);
    DrawNeonSigns(textures, frame.animationSeconds, frame.camera, 1.0f);
    DrawFinaleSign(textures, finale, 1.0f);
    glDisable(GL_CLIP_PLANE0);
    glFrontFace(GL_CCW);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
    glViewport(0, 0, frame.width, frame.height);
    passes.reflectionDrawn = true;
}

// Pass 4: the street again, its puddles showing the reflection bent by the ripples, added to the lit street weighted by
// the puddle mask and the Fresnel term (VP_STREET_PUDDLE and the puddle shaders), the stone under deep water darkened
// by under half that weight. Added, not blended over: where the reflection is dark (the night sky, an edge) the wet
// stone still shows, never darkened into black patches.
constexpr float PUDDLE_REACH = 18.0f;

void DrawPuddles(const Scene &scene, const Textures &textures, const Programs &programs, const Passes &passes, const FrameState &frame)
{
    glEnable(GL_VERTEX_PROGRAM_ARB);
    glBindProgramARB(GL_VERTEX_PROGRAM_ARB, programs.puddle);
    float seconds = frame.animationSeconds;
    // The wind pushes the ripples down the alley and sways them; they grow with the rain.
    float driftX = std::fmod(seconds * 0.03f + 0.04f * std::sin(seconds * 0.7f), 1.0f);
    float driftY = std::fmod(seconds * 0.11f, 1.0f);
    SetEnvironment(environment::RIPPLE_SCROLL, driftX, driftY, RIPPLE_SCALE, 0.0f);
    float strength = RIPPLE_STRENGTH * (0.35f + 0.9f * frame.rain) * (1.0f + 0.15f * std::sin(seconds * 9.0f));
    SetUpPuddleShaders(textures.puddleMask, textures.rippleOffsets, passes.reflectionTexture, strength);
    glEnable(GL_FOG);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    // Only the street within PUDDLE_REACH of the camera (VP_STREET_PUDDLE fades it out before).
    UseBumpArrays(scene.street, false);
    StripRange rows = StreetRows(frame.camera.position.z + PUDDLE_REACH, frame.camera.position.z - PUDDLE_REACH);
    glDrawArrays(GL_TRIANGLE_STRIP, rows.first, rows.count);
    drawCount++;
    StopArrays();
    EndBlending();
    glDisable(GL_FOG);
    ResetShaderState();
}

// Pass 5's occlusion queries: reads the counts of the set issued three frames ago (a count not there yet keeps the
// last share), then issues the set again for this frame: each light's proxy disc, drawn with nothing written, with the
// depth test and without; the share is the first count over the second (both in the same units, samples or pixels),
// eased. The disc stands HALO_PROXY_LIFT towards the camera, out of the lamp's shade and the signs' backings, which
// would hide it from most angles though the light itself shows.
constexpr float HALO_PROXY_LIFT = 0.45f;

void RunHaloQueries(Passes &passes, const FrameState &frame, const Lamp &lamp)
{
    int set = static_cast<int>(frame.frameNumber % QUERY_SETS);
    for (int light = 0; light < HALO_LIGHTS && passes.queried[set]; light++) {
        GLuint hiddenReady = 0;
        GLuint openReady = 0;
        glGetQueryObjectuiv(passes.queries[set][light][0], GL_QUERY_RESULT_AVAILABLE, &hiddenReady);
        glGetQueryObjectuiv(passes.queries[set][light][1], GL_QUERY_RESULT_AVAILABLE, &openReady);
        if (hiddenReady == 0 || openReady == 0)
            continue;
        glGetQueryObjectuiv(passes.queries[set][light][0], GL_QUERY_RESULT, &passes.seen[light]);
        glGetQueryObjectuiv(passes.queries[set][light][1], GL_QUERY_RESULT, &passes.open[light]);
        GLuint seen = passes.seen[light];
        GLuint open = passes.open[light];
        float share = open > 0 ? std::min(1.0f, static_cast<float>(seen) / static_cast<float>(open)) : 0.0f;
        passes.visibility[light] += (share - passes.visibility[light]) * 0.3f;
    }
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_FALSE);
    Vector3 right = CameraRight(frame.camera);
    Vector3 up = CameraUp(frame.camera);
    for (int light = 0; light < HALO_LIGHTS; light++) {
        Vector3 center = lamp.bulb;
        if (light > 0)
            center = SignHaloCenter(light == 1 ? SIGN_PLACEMENTS[0] : FINALE_PLACEMENT);
        center += xodk::math::Normalize(frame.camera.position - center) * HALO_PROXY_LIFT;
        float radius = HALO_PROXY_RADII[light];
        for (int depthTest = 0; depthTest < 2; depthTest++) {
            if (depthTest == 0)
                glEnable(GL_DEPTH_TEST);
            else
                glDisable(GL_DEPTH_TEST);
            glBeginQuery(GL_SAMPLES_PASSED, passes.queries[set][light][depthTest]);
            glBegin(GL_QUADS);
            EmitSprite(center, right * radius, up * radius);
            glEnd();
            glEndQuery(GL_SAMPLES_PASSED);
            drawCount++;
        }
    }
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    passes.queried[set] = true;
}

// --- The modes

void DrawWireframe(const Scene &scene, const Textures &textures, const Programs &programs, const Lamp &lamp, const FrameState &frame)
{
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    glColor3f(0.2f, 1.0f, 0.4f);
    UseBumpArrays(scene.street, false);
    DrawStrip(scene.street);
    UseBumpArrays(scene.walls, false);
    DrawStrip(scene.walls);
    StopArrays();
    glColor3f(1.0f, 0.55f, 0.1f);
    CallList(scene.brickProps);
    CallList(scene.grimeProps);
    CallList(scene.signBackings);
    DrawLampFixture(scene, textures, lamp, false);
    DrawWavingBanners(scene, textures, programs, frame.animationSeconds, false);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    DrawRain(scene, programs, frame.rain);
}

}  // namespace

const char *DescribeBreakdownMode(BreakdownMode mode)
{
    switch (mode) {
    case BreakdownMode::WIREFRAME:
        return "Wireframe: vertex buffers green, display lists orange";
    case BreakdownMode::TEXTURED:
        return "Plain textures, fixed-function lighting";
    case BreakdownMode::BUMP:
        return "+ per-pixel bump and lighting, 8 combiner stages";
    case BreakdownMode::SHADOWS:
        return "+ shadows (FBO + ARB_shadow)";
    case BreakdownMode::WET:
        return "+ wet ground and puddle reflections";
    case BreakdownMode::HALOS:
        return "+ halos (occlusion queries)";
    case BreakdownMode::ATMOSPHERE:
        return "+ mist and steam";
    case BreakdownMode::WEATHER:
        return "+ lightning and rain";
    case BreakdownMode::BEAUTY:
        return "Full beauty: everything on";
    }
    return "?";
}

const char *NameBreakdownMode(BreakdownMode mode)
{
    switch (mode) {
    case BreakdownMode::WIREFRAME:
        return "0: wireframe";
    case BreakdownMode::TEXTURED:
        return "1: plain textures";
    case BreakdownMode::BUMP:
        return "2: + bump, 8 stages";
    case BreakdownMode::SHADOWS:
        return "3: + shadows";
    case BreakdownMode::WET:
        return "4: + puddles";
    case BreakdownMode::HALOS:
        return "5: + halos";
    case BreakdownMode::ATMOSPHERE:
        return "6: + mist, steam";
    case BreakdownMode::WEATHER:
        return "7: + lightning, rain";
    case BreakdownMode::BEAUTY:
        return "8: full beauty";
    }
    return "?";
}

bool HasFeature(BreakdownMode mode, BreakdownMode step)
{
    return static_cast<int>(mode) >= static_cast<int>(step);
}

int CombinerStagesOf(BreakdownMode mode)
{
    return HasFeature(mode, BreakdownMode::BUMP) ? 8 : 0;
}

void SetUpRenderer()
{
    glClearColor(THIN_FOG_COLOR[0], THIN_FOG_COLOR[1], THIN_FOG_COLOR[2], 1.0f);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);

    glFogi(GL_FOG_MODE, GL_EXP);
    glFogf(GL_FOG_DENSITY, THIN_FOG_DENSITY);
    glFogfv(GL_FOG_COLOR, THIN_FOG_COLOR);

    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, AMBIENT);
    const GLfloat white[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    const GLfloat black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE, white);
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, black);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, LAMP_COLOR);
    glLightfv(GL_LIGHT0, GL_AMBIENT, black);
    glLightfv(GL_LIGHT0, GL_SPECULAR, black);
    glLightf(GL_LIGHT0, GL_QUADRATIC_ATTENUATION, LAMP_ATTENUATION);
    glLightf(GL_LIGHT0, GL_SPOT_CUTOFF, LAMP_CONE_OUTER);
    glLightf(GL_LIGHT0, GL_SPOT_EXPONENT, 2.0f);
    for (int fill = 0; fill < 2; fill++) {
        GLenum light = static_cast<GLenum>(GL_LIGHT1 + fill);
        Vector3 color = NEON_FILL_COLORS[fill] * FILL_STRENGTH;
        const GLfloat diffuse[4] = {color.x, color.y, color.z, 1.0f};
        glLightfv(light, GL_DIFFUSE, diffuse);
        glLightfv(light, GL_SPECULAR, black);
        glLightf(light, GL_QUADRATIC_ATTENUATION, FILL_ATTENUATION);
    }
}

void DrawShadowMapView(const Passes &passes, int width, int height)
{
    if (!passes.lamp.drawn)
        return;
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0.0, width, 0.0, height, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    glDisable(GL_DEPTH_TEST);
    BindTexture(GL_TEXTURE0, GL_TEXTURE_2D, passes.lamp.texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    float size = static_cast<float>(height) * 0.35f;
    float margin = static_cast<float>(height) * 0.04f;
    glBegin(GL_QUADS);
    glTexCoord2f(0.0f, 0.0f);
    glVertex2f(margin, margin);
    glTexCoord2f(1.0f, 0.0f);
    glVertex2f(margin + size, margin);
    glTexCoord2f(1.0f, 1.0f);
    glVertex2f(margin + size, margin + size);
    glTexCoord2f(0.0f, 1.0f);
    glVertex2f(margin, margin + size);
    glEnd();
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_R_TO_TEXTURE);
    glEnable(GL_DEPTH_TEST);
    ResetShaderState();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
}

bool IsFinaleSignInView(const Camera &camera, float aspectRatio)
{
    Vector3 toSign = FINALE_PLACEMENT.center - camera.position;
    float distance = xodk::math::Length(toSign);
    if (distance > FINALE_IGNITION_DISTANCE)
        return false;
    // Inside the view's cone: the angle off the view direction against the half field of view (the wider one, across).
    float halfHeight = std::tan(VERTICAL_FIELD_OF_VIEW / 2.0f);
    float halfAcross = std::atan(halfHeight * std::max(aspectRatio, 1.0f));
    return xodk::math::Dot(toSign / distance, CameraForward(camera)) > std::cos(halfAcross * 0.85f);
}

namespace {

// The clock of FrameState::timePasses: times null when it is off.
struct PassClock {
    PassTimes *times;
    uint64_t last;
};

PassClock StartPassClock(PassTimes &times, bool timing)
{
    if (!timing)
        return PassClock{nullptr, 0};
    glFinish();
    return PassClock{&times, SDL_GetTicksNS()};
}

// Waits for the GPU to finish what was drawn since the last pass ended and adds that time to pass.
void EndPass(PassClock &clock, FramePass pass)
{
    if (clock.times == nullptr)
        return;
    glFinish();
    uint64_t now = SDL_GetTicksNS();
    (*clock.times)[static_cast<size_t>(pass)] += now - clock.last;
    clock.last = now;
}

// Sets every mipmapped texture's minification to blend two mipmap levels (trilinear) or read the nearest one (as they
// are made), when it changes.
void SetMipmapBlending(const Textures &textures, bool trilinear)
{
    static int applied = 0;
    if (applied == static_cast<int>(trilinear))
        return;
    applied = static_cast<int>(trilinear);
    const GLuint names[] = {textures.cobbleDiffuse, textures.cobbleNormal, textures.rippleOffsets, textures.wallDiffuse, textures.wallNormal,
                            textures.grimeDiffuse,  textures.grimeNormal,  textures.backingDiffuse, textures.neonSigns[0], textures.haloFlare,
                            textures.steamPuff,     textures.finaleSign,   textures.neonAtlas,     textures.bannerPrints[0],
                            textures.bannerPrints[1], textures.bannerPrints[2], textures.rippleRing, textures.mistNoise, textures.puddleMask};
    glActiveTexture(GL_TEXTURE0);
    for (GLuint name : names) {
        glBindTexture(GL_TEXTURE_2D, name);
        GLint filter = GL_LINEAR;
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, &filter);
        if (filter == GL_LINEAR_MIPMAP_LINEAR || filter == GL_LINEAR_MIPMAP_NEAREST)
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, trilinear ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR_MIPMAP_NEAREST);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
}

}  // namespace

const char *NameFramePass(FramePass pass)
{
    constexpr const char *NAMES[FRAME_PASSES] = {"shadow maps", "reflection", "surfaces", "puddles", "fixtures", "halo queries",
                                                 "haze",        "signs",      "mist",     "steam",   "rain"};
    return NAMES[static_cast<size_t>(pass)];
}

int RenderFrame(const Scene &scene, const Textures &textures, const Programs &programs, Passes &passes, const Atmosphere &air,
                const FinaleSign &finale, const FrameState &frame, PassTimes &times)
{
    drawCount = 0;
    SetMipmapBlending(textures, frame.trilinear);
    PassClock clock = StartPassClock(times, frame.timePasses);
    Lamp lamp = ComputeLamp(frame.animationSeconds);
    Haze haze = HazeOf(frame);
    SetFlashColors(haze, frame.flash);
    SetFrameParameters(frame, lamp, haze);
    // What the mode has, and the options leave on.
    bool shadows = frame.shadows && HasFeature(frame.mode, BreakdownMode::SHADOWS);
    bool reflection = frame.reflection && passes.reflectionFramebuffer != 0 && HasFeature(frame.mode, BreakdownMode::WET);
    bool halos = frame.halos && HasFeature(frame.mode, BreakdownMode::HALOS);
    bool atmosphere = HasFeature(frame.mode, BreakdownMode::ATMOSPHERE);
    bool weather = HasFeature(frame.mode, BreakdownMode::WEATHER);

    // Passes 1 and 2 into their framebuffer objects: the sky's shadow map once, the lamp's every frame (with the lamp
    // where this frame has it, so shadows move smoothly), the reflection every third frame.
    if (frame.mode != BreakdownMode::WIREFRAME) {
        if (!passes.sky.drawn)
            RenderShadowMap(passes.sky, MakeSkyView(), false, scene, textures, programs, frame);
        // The lamp's map again once its bulb has moved LAMP_SHADOW_STEP: every other frame or so at the bottom of its
        // swing, less often near the ends, where it slows.
        if (shadows && (!passes.lamp.drawn || xodk::math::Length(lamp.bulb - passes.lamp.light) >= LAMP_SHADOW_STEP)) {
            RenderShadowMap(passes.lamp, MakeLampView(lamp), true, scene, textures, programs, frame);
            passes.lamp.light = lamp.bulb;
        }
        EndPass(clock, FramePass::SHADOW_MAPS);
        if (reflection && (frame.frameNumber % 3 == 1 || !passes.reflectionDrawn))
            RenderReflection(passes, scene, textures, finale, frame, lamp);
        EndPass(clock, FramePass::REFLECTION);
    }

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    SetCamera(frame);
    PlaceFixedFunctionLights(lamp);
    if (frame.mode == BreakdownMode::WIREFRAME) {
        DrawWireframe(scene, textures, programs, lamp, frame);
        EndPass(clock, FramePass::SURFACES);
        return drawCount;
    }
    if (frame.mode == BreakdownMode::TEXTURED)
        DrawLitSurfaces(scene, textures);
    else
        DrawBumpedSurfaces(scene, textures, programs, passes, lamp, shadows, frame.flash, frame.shadowStrength);
    EndPass(clock, FramePass::SURFACES);
    if (reflection)
        DrawPuddles(scene, textures, programs, passes, frame);
    EndPass(clock, FramePass::PUDDLES);
    DrawLampFixture(scene, textures, lamp, true);
    // The banners wave in every mode: the steps add rendering, never motion.
    DrawWavingBanners(scene, textures, programs, frame.animationSeconds, true);
    EndPass(clock, FramePass::FIXTURES);
    bool occlusion = halos && frame.haloOcclusion;
    if (occlusion)
        RunHaloQueries(passes, frame, lamp);
    EndPass(clock, FramePass::HALO_QUERIES);
    // Halos off: none at all; occlusion off: at full strength.
    const float *visibility = passes.visibility;
    constexpr float FULL[HALO_LIGHTS] = {1.0f, 1.0f, 1.0f};
    constexpr float NONE[HALO_LIGHTS] = {0.0f, 0.0f, 0.0f};
    if (!halos)
        visibility = NONE;
    else if (!occlusion)
        visibility = FULL;
    // The hazy light of the mist and steam step: the lamp's cone and the signs' shafts.
    if (atmosphere && frame.mist) {
        drawCount += DrawLampCone(lamp, frame.camera);
        drawCount += DrawNeonShafts(finale, frame.camera, frame.animationSeconds);
    }
    EndPass(clock, FramePass::HAZE);
    DrawNeonSigns(textures, frame.animationSeconds, frame.camera, visibility[1]);
    DrawFinaleSign(textures, finale, visibility[2]);
    DrawLampHalo(textures, lamp, frame.camera, visibility[0]);
    EndPass(clock, FramePass::SIGNS);
    if (atmosphere && frame.mist)
        DrawGroundMist(textures, air.mist, frame);
    EndPass(clock, FramePass::MIST);
    if (atmosphere && frame.steam)
        DrawSteam(textures, air.steam, frame.camera);
    EndPass(clock, FramePass::STEAM);
    if (weather) {
        DrawRainImpacts(textures, air, frame);
        DrawRain(scene, programs, frame.rain);
    }
    EndPass(clock, FramePass::RAIN);
    return drawCount;
}

}  // namespace neon_alley
