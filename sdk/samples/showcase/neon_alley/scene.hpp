// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The alley: its street and walls in static vertex
// buffers, its props (sidewalks, doorways, AC units, pipes, fire escapes, the archway, the lamp) in display lists, the
// banners' and the rain's vertex buffers, where the signs, banners and steam vents are, the swinging lamp and the
// free-flying camera. Metres; y is up, the alley runs from z = 0 down to the archway at z = -40, its walls at x = -6 and
// x = 6.

#pragma once

#include <algorithm>

#include <GL/gl.h>
#include <SDL3/SDL.h>
#include <xodk.hpp>

namespace neon_alley {

// 0 below edge0, 1 above edge1, and a smooth S between (edge0 may be above edge1: the S then falls).
inline float SmoothStep(float edge0, float edge1, float value)
{
    float amount = std::clamp((value - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return amount * amount * (3.0f - 2.0f * amount);
}

using xodk::math::Vector2;
using xodk::math::Vector3;

// A vertex of the bump-mapped surfaces: the tangent (along s) and binormal (along t) go in as texture coordinates 1
// and 2, as VP_BUMP_SHADOW reads them.
struct BumpVertex {
    float position[3];
    float normal[3];
    float textureCoordinates[2];
    float tangent[3];
    float binormal[3];
};

// A banner's vertex: (u, v, 0), u across from its left edge, v down from its top edge, both 0 to 1, and the same as its
// texture coordinates.
struct BannerVertex {
    float position[3];
    float textureCoordinates[2];
};

// A rain streak's end: its place in the unit cube the rain volume repeats, and 0 at its head or 1 at its tail.
struct RainVertex {
    float position[3];
    float tail;
};

// One triangle strip in a vertex buffer.
struct StripMesh {
    GLuint buffer;
    GLsizei vertexCount;
};

// A neon sign's quad: its centre, the unit directions of its text's right and up, and its size.
struct SignPlacement {
    Vector3 center;
    Vector3 right;
    Vector3 up;
    float width;
    float height;
};

// The "NV2A" hero sign (the other fixtures are in signs.hpp).
inline constexpr SignPlacement SIGN_PLACEMENTS[1] = {
    {{-5.945f, 5.0f, -10.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f}, 4.0f, 2.0f},
};

// A banner hanging from a cable across the alley: its top left corner, its edges across and down, the side it faces,
// which print it carries (Textures::bannerPrints), its vinyl's colour (its back) and the phase of its waves.
struct BannerPlacement {
    Vector3 topLeft;
    Vector3 across;
    Vector3 down;
    Vector3 normal;
    int print;
    Vector3 vinyl;
    float phase;
};

constexpr int BANNER_COUNT = 3;
inline constexpr BannerPlacement BANNER_PLACEMENTS[BANNER_COUNT] = {
    {{-3.2f, 8.6f, -7.0f}, {6.4f, 0.0f, 0.0f}, {0.0f, -2.4f, 0.0f}, {0.0f, 0.0f, 1.0f}, 1, {0.62f, 0.1f, 0.14f}, 0.0f},
    {{-2.8f, 9.6f, -19.0f}, {5.6f, 0.0f, 0.0f}, {0.0f, -2.2f, 0.0f}, {0.0f, 0.0f, 1.0f}, 0, {0.12f, 0.15f, 0.55f}, 2.1f},
    {{-1.8f, 9.6f, -31.0f}, {3.6f, 0.0f, 0.0f}, {0.0f, -1.8f, 0.0f}, {0.0f, 0.0f, 1.0f}, 2, {0.08f, 0.4f, 0.34f}, 4.4f},
};

// The neon light that spills onto the alley from the "NV2A" sign and the HOTEL blade, and its colours.
inline constexpr Vector3 NEON_FILL_POSITIONS[2] = {{-4.6f, 5.0f, -10.0f}, {4.6f, 7.0f, -22.6f}};
inline constexpr Vector3 NEON_FILL_COLORS[2] = {{1.0f, 0.1f, 0.6f}, {1.0f, 0.18f, 0.25f}};

// The finale's "Built with XODK" sign, standing on the archway's beam.
inline constexpr SignPlacement FINALE_PLACEMENT = {{0.0f, 10.4f, -39.55f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 10.0f, 2.5f};

// A steam vent: where the steam leaves it, its first push (direction and speed), how many puffs a second, their size.
enum class VentKind : uint8_t { GRATE, MANHOLE, AIR_CONDITIONER };

struct SteamVentPlacement {
    VentKind kind;
    Vector3 position;
    Vector3 push;
    float puffsPerSecond;
    float size;
};

constexpr int STEAM_VENT_COUNT = 5;
inline constexpr SteamVentPlacement STEAM_VENTS[STEAM_VENT_COUNT] = {
    {VentKind::GRATE, {2.0f, 0.02f, -22.0f}, {0.0f, 1.2f, 0.0f}, 7.0f, 1.0f},
    {VentKind::GRATE, {-2.5f, 0.02f, -12.0f}, {0.0f, 1.0f, 0.0f}, 5.0f, 0.85f},
    {VentKind::MANHOLE, {-1.5f, 0.03f, -34.0f}, {0.0f, 1.4f, 0.0f}, 8.0f, 1.2f},
    {VentKind::AIR_CONDITIONER, {-5.25f, 5.3f, -6.0f}, {1.0f, 0.3f, 0.0f}, 4.0f, 0.6f},
    {VentKind::AIR_CONDITIONER, {5.25f, 6.5f, -11.0f}, {-1.0f, 0.3f, 0.0f}, 4.0f, 0.6f},
};

// A run of a strip's vertices for glDrawArrays.
struct StripRange {
    GLint first;
    GLsizei count;
};

// The street's whole rows (half a metre each, from z = 0 down the alley) between z nearZ and farZ (farZ < nearZ), as a
// run of its strip starting on an even vertex, so the triangles keep their winding.
[[nodiscard]] StripRange StreetRows(float nearZ, float farZ);

// The geometry's GL objects.
struct Scene {
    StripMesh street;
    StripMesh walls;
    GLuint brickProps;   // display list: the archway and the door frames (brick textures)
    GLuint grimeProps;   // display list: sidewalks, doors, AC units, pipes, fire escapes, cables (metal textures)
    GLuint signBackings;  // display list: the signs' backing boxes and brackets (dark paint, the metal's normals)
    GLuint lampFixture;  // display list: the lamp's cable and shade, its pivot at the origin, hanging down -y
    StripMesh banner;    // one banner's 16 x 16 grid of BannerVertex
    GLuint rainBuffer;
    GLsizei rainVertexCount;  // GL_LINES of RainVertex, for full rain (the rain level draws its share)
};

// Makes the scene's buffers and display lists in the current GL context.
void CreateScene(Scene &scene);
void DestroyScene(Scene &scene);

// --- The camera

struct Camera {
    Vector3 position;
    float yaw;    // radians, 0 looking down the alley (-z), positive turning left
    float pitch;  // radians, positive looking up
    float roll;   // radians about the view direction, positive tipping its up towards its right
};

[[nodiscard]] Camera MakeStartCamera();
[[nodiscard]] Vector3 CameraForward(const Camera &camera);
[[nodiscard]] Vector3 CameraRight(const Camera &camera);
[[nodiscard]] Vector3 CameraUp(const Camera &camera);
[[nodiscard]] xodk::math::Matrix4 MakeViewMatrix(const Camera &camera);
// Flies the camera with the pad: the left stick moves (forward where it looks), the right stick looks around (up and down
// swapped when invertVertical); the right trigger makes moving forward and back and looking around faster the further
// it is pressed, 4 times as fast fully down. The camera stays inside the alley.
void FlyCamera(Camera &camera, SDL_Gamepad *gamepad, float seconds, bool invertVertical);

// --- The swinging lamp

inline constexpr Vector3 LAMP_PIVOT = {0.0f, 9.5f, -14.0f};
constexpr float LAMP_LENGTH = 2.0f;

struct Lamp {
    float angle;  // radians about z, from hanging straight down
    Vector3 bulb;
};

// The lamp at animation time seconds: the bulb swings 0.8 m either side: (sin(t) * 0.8, 7.5, -14).
[[nodiscard]] Lamp ComputeLamp(float seconds);

}  // namespace neon_alley
