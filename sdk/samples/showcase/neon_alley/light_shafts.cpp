// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The lamp's cone and the signs' shafts (light_shafts.hpp). Each vertex's alpha is its share of the light times how
// squarely its surface faces the eye, |N.V|: a cone or shaft seen edge on fades away instead of showing a hard rim.
// Only the sides facing the eye are drawn (the far sides, from inside the cone), which halves their fill.

#include "light_shafts.hpp"

#include <array>
#include <cmath>
#include <numbers>

#include "signs.hpp"

namespace neon_alley {

namespace {

using xodk::math::Cross;
using xodk::math::Dot;
using xodk::math::Normalize;

// The lamp's cone: rings down its axis from the bulb (metres along it, radius, alpha), in the lamp's warm light.
struct ConeRing {
    float along;
    float radius;
    float alpha;
};

constexpr ConeRing CONE_RINGS[3] = {{0.15f, 0.2f, 0.32f}, {2.6f, 1.15f, 0.13f}, {6.6f, 2.5f, 0.0f}};
constexpr int CONE_SEGMENTS = 20;
constexpr Vector3 LAMP_HAZE = {1.0f, 0.78f, 0.5f};

// A sign's shaft: its face pushed SHAFT_REACH metres out from the wall and SHAFT_DROP down, SHAFT_SPREAD times wider
// there; SHAFT_ALPHA at the sign, none at the far end.
constexpr float SHAFT_REACH = 1.8f;
constexpr float SHAFT_DROP = 0.7f;
constexpr float SHAFT_SPREAD = 1.5f;
constexpr float SHAFT_ALPHA = 0.16f;

// How squarely a surface with normal faces the eye from point: |N.V|.
float Facing(Vector3 normal, Vector3 point, Vector3 eye)
{
    return std::fabs(Dot(normal, Normalize(eye - point)));
}

void EmitHaze(Vector3 point, Vector3 color, float alpha)
{
    glColor4f(color.x, color.y, color.z, alpha);
    glVertex3f(point.x, point.y, point.z);
}

void BeginHaze()
{
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glBegin(GL_QUADS);
}

void EndHaze()
{
    glEnd();
    glEnable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

// One shaft: the four sides between the sign's face and the far end.
void EmitShaft(const SignPlacement &placement, Vector3 color, float brightness, Vector3 eye)
{
    Vector3 out = Cross(placement.right, placement.up);
    Vector3 nearCenter = placement.center + out * 0.08f;
    Vector3 farCenter = placement.center + out * SHAFT_REACH + Vector3{0.0f, -SHAFT_DROP, 0.0f};
    Vector3 halfRight = placement.right * (placement.width * 0.5f);
    Vector3 halfUp = placement.up * (placement.height * 0.5f);
    const float corners[4][2] = {{-1.0f, -1.0f}, {1.0f, -1.0f}, {1.0f, 1.0f}, {-1.0f, 1.0f}};
    std::array<Vector3, 4> nearCorners;
    std::array<Vector3, 4> farCorners;
    for (int corner = 0; corner < 4; corner++) {
        Vector3 offset = halfRight * corners[corner][0] + halfUp * corners[corner][1];
        nearCorners[corner] = nearCenter + offset;
        farCorners[corner] = farCenter + offset * SHAFT_SPREAD;
    }
    float alpha = SHAFT_ALPHA * brightness;
    Vector3 middle = (nearCenter + farCenter) * 0.5f;
    for (int side = 0; side < 4; side++) {
        int next = (side + 1) % 4;
        Vector3 normal = Normalize(Cross(nearCorners[next] - nearCorners[side], farCorners[side] - nearCorners[side]));
        // The side's outward normal, and only a side facing the eye.
        Vector3 sideMiddle = (nearCorners[side] + nearCorners[next] + farCorners[side] + farCorners[next]) * 0.25f;
        if (Dot(normal, sideMiddle - middle) < 0.0f)
            normal = normal * -1.0f;
        if (Dot(normal, eye - sideMiddle) <= 0.0f)
            continue;
        EmitHaze(nearCorners[side], color, alpha * Facing(normal, nearCorners[side], eye));
        EmitHaze(nearCorners[next], color, alpha * Facing(normal, nearCorners[next], eye));
        EmitHaze(farCorners[next], color, 0.0f);
        EmitHaze(farCorners[side], color, 0.0f);
    }
}

// How bright a fixture's tubes are now: the mean of its elements'.
float FixtureBrightness(const NeonFixture &fixture, float seconds)
{
    float sum = 0.0f;
    for (int element = 0; element < fixture.elementCount; element++)
        sum += ElementBrightness(SIGN_ELEMENTS[fixture.firstElement + element], seconds);
    return fixture.elementCount > 0 ? sum / static_cast<float>(fixture.elementCount) : 0.0f;
}

}  // namespace

int DrawLampCone(const Lamp &lamp, const Camera &camera)
{
    // The axis along the swing, and two directions across it.
    Vector3 axis = Normalize(lamp.bulb - LAMP_PIVOT);
    Vector3 across = Normalize(Cross(axis, Vector3{0.0f, 0.0f, 1.0f}));
    Vector3 other = Cross(axis, across);
    // From inside the cone its far side is what shows.
    Vector3 toEye = camera.position - lamp.bulb;
    float along = Dot(toEye, axis);
    float last = CONE_RINGS[std::size(CONE_RINGS) - 1].along;
    float radius = CONE_RINGS[0].radius + (CONE_RINGS[2].radius - CONE_RINGS[0].radius) * along / last;
    bool inside = along > 0.0f && along < last && xodk::math::Length(toEye - axis * along) < radius;
    BeginHaze();
    for (size_t ring = 0; ring + 1 < std::size(CONE_RINGS); ring++) {
        const ConeRing &top = CONE_RINGS[ring];
        const ConeRing &bottom = CONE_RINGS[ring + 1];
        // The side's slope: its normal leans back up the axis as the cone widens.
        float slope = (bottom.radius - top.radius) / (bottom.along - top.along);
        for (int segment = 0; segment < CONE_SEGMENTS; segment++) {
            float middleAngle = 2.0f * std::numbers::pi_v<float> * (static_cast<float>(segment) + 0.5f) / CONE_SEGMENTS;
            Vector3 middleOutward = across * std::cos(middleAngle) + other * std::sin(middleAngle);
            float middleAlong = (top.along + bottom.along) * 0.5f;
            Vector3 middlePoint = lamp.bulb + axis * middleAlong + middleOutward * ((top.radius + bottom.radius) * 0.5f);
            bool facing = Dot(Normalize(middleOutward - axis * slope), camera.position - middlePoint) > 0.0f;
            if (facing == inside)
                continue;
            for (int corner : {0, 1, 3, 2}) {
                int step = segment + (corner & 1);
                const ConeRing &edge = (corner & 2) != 0 ? bottom : top;
                float angle = 2.0f * std::numbers::pi_v<float> * static_cast<float>(step) / CONE_SEGMENTS;
                Vector3 outward = across * std::cos(angle) + other * std::sin(angle);
                Vector3 point = lamp.bulb + axis * edge.along + outward * edge.radius;
                Vector3 normal = Normalize(outward - axis * slope);
                EmitHaze(point, LAMP_HAZE, edge.alpha * Facing(normal, point, camera.position));
            }
        }
    }
    EndHaze();
    return 1;
}

int DrawNeonShafts(const FinaleSign &finale, const Camera &camera, float seconds)
{
    BeginHaze();
    for (int sign = 0; sign < NEON_SIGN_COUNT; sign++) {
        const float *color = NEON_SIGNS[sign].color;
        EmitShaft(SIGN_PLACEMENTS[sign], Vector3{color[0], color[1], color[2]}, 1.0f, camera.position);
    }
    for (const NeonFixture &fixture : NEON_FIXTURES)
        EmitShaft(fixture.placement, fixture.glow, FixtureBrightness(fixture, seconds), camera.position);
    if (finale.state != SignState::DARK)
        EmitShaft(FINALE_PLACEMENT, Vector3{FINALE_COLOR[0], FINALE_COLOR[1], FINALE_COLOR[2]}, finale.average, camera.position);
    EndHaze();
    return 1;
}

}  // namespace neon_alley
