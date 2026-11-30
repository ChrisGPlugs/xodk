// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2009-2010 Francisco Jerez
// SPDX-FileCopyrightText: 2020 Lucas Eriksson
// SPDX-FileCopyrightText: 2026 XODK contributors

// OpenGL's specular shininess and spot lights as the NV2A's lighting coefficients, plain arithmetic with no hardware
// access (tests/lighting_host checks it on the build machine). The NV2A's lighting has no power function: it evaluates
// the specular power and the spot falloff as rational curves of a dot product, whose coefficients these compute.

#include "graphics/gpu/gpu.hpp"

#include <algorithm>
#include <cmath>

namespace xodk::graphics::gpu {

// --- The specular curve

namespace {

// The highest shininess the curve is fitted for (GL_SHININESS is 0 to 128; the C API takes up to 1024).
constexpr float MAX_SHININESS = 1024.0f;

// Where the curve meets pow(x, shininess) exactly, besides f(1) = 1. From shininess 1 up it meets the power where the
// power is 0.05 and 0.45, which keeps it within 0.027 of the power up to 1024; below 1, where the power climbs from 0
// to near 1 at once, at x = 0.1 and 0.4, within 0.01 of the power from x = 0.1 up. Both give the line x at 1.
constexpr float LOW_HEIGHT = 0.05f;
constexpr float HIGH_HEIGHT = 0.45f;
constexpr float LOW_POSITION = 0.1f;
constexpr float HIGH_POSITION = 0.4f;

// One (L, M, N) for pow(x, shininess). The hardware computes f(x) = (x + L) / (M x + N) for x = N.H, and 0 where
// x <= -L (US patent 6,417,851, the lighting logic unit; xemu's nv2a fixed-function vertex shader evaluates the same
// form). N = 1 + L - M makes f(1) = 1, so a highlight reaches the full specular colour, as the stock driver's
// values do (every captured set satisfies it; abaire/nxdk_pgraph_tests, src/tests/specular_tests.cpp). Shininess 0 is
// (1, 1, 1), f = 1 everywhere; any other passes through two points (x, q = x^s) of the power, two linear equations in
// L and M: q (M (x - 1) + 1 + L) = x + L.
void ComputeSpecularCurve(float shininess, float *curve)
{
    float power = std::clamp(shininess, 0.0f, MAX_SHININESS);
    if (power <= 0.0f) {
        curve[0] = 1.0f;
        curve[1] = 1.0f;
        curve[2] = 1.0f;
        return;
    }
    float positions[2];
    float heights[2];
    if (power >= 1.0f) {
        heights[0] = LOW_HEIGHT;
        heights[1] = HIGH_HEIGHT;
        for (int point = 0; point < 2; point++)
            positions[point] = std::pow(heights[point], 1.0f / power);
    } else {
        positions[0] = LOW_POSITION;
        positions[1] = HIGH_POSITION;
        for (int point = 0; point < 2; point++)
            heights[point] = std::pow(positions[point], power);
    }
    // Each point's equation: M * mCoefficient + L * lCoefficient = constant.
    float mCoefficient[2];
    float lCoefficient[2];
    float constant[2];
    for (int point = 0; point < 2; point++) {
        mCoefficient[point] = heights[point] * (positions[point] - 1.0f);
        lCoefficient[point] = heights[point] - 1.0f;
        constant[point] = positions[point] - heights[point];
    }
    float determinant = mCoefficient[0] * lCoefficient[1] - mCoefficient[1] * lCoefficient[0];
    float m = (constant[0] * lCoefficient[1] - constant[1] * lCoefficient[0]) / determinant;
    float l = (mCoefficient[0] * constant[1] - mCoefficient[1] * constant[0]) / determinant;
    curve[0] = l;
    curve[1] = m;
    curve[2] = 1.0f + l - m;
}

}  // namespace

// SET_SPECULAR_PARAMS's six words are two curves: the first for the shininess, the second for half of it, as in every
// set the stock driver sends (the second curve of a shininess is the first of half that shininess). With an infinite
// light and viewer the hardware applies the first: a console's highlight at N.H = 1 read f(1) of the first curve for
// shininess 1 and 20, 222 and 240 of 255, with curves whose f(1) was 0.869 and 0.941 (1.6, 2026-11-26).
void ComputeSpecularCoefficients(float shininess, float (&coefficients)[6])
{
    ComputeSpecularCurve(shininess, &coefficients[0]);
    ComputeSpecularCurve(shininess / 2.0f, &coefficients[3]);
}

// --- Spot lights

namespace {

constexpr int CURVE_POINTS = 15;

// The spot falloff tables, measured for the hardware (Mesa's nouveau driver, nv10_state_tnl.c): element 0 is the
// curve's compression constant, the rest the values at CURVE_POINTS points.
constexpr float SPOT_CURVES[2][16] = {
    {0.02f, -3.80e-05f, -1.77f, -2.41f, -2.71f, -2.88f, -2.98f, -3.06f, -3.11f, -3.17f, -3.23f, -3.28f, -3.37f, -3.47f, -3.83f, -5.11f},
    {0.02f, -0.01f, 1.77f, 2.39f, 2.70f, 2.87f, 2.98f, 3.06f, 3.10f, 3.16f, 3.23f, 3.27f, 3.37f, 3.47f, 3.83f, 5.11f},
};

// A curve's value at x (0 to 1024), interpolated linearly in its compressed space.
float CurveValue(const float (&curve)[16], float x)
{
    const float *values = &curve[1];
    float position = (CURVE_POINTS - 1) * (1 - 1 / (1 + curve[0] * x)) / (1 - 1 / (1 + curve[0] * 1024));
    auto index = static_cast<int>(position);
    if (x == 0)
        return values[0];
    if (index > CURVE_POINTS - 2)
        return values[CURVE_POINTS - 1];
    return values[index] + (values[index + 1] - values[index]) * (position - index);
}

}  // namespace

LightSpotCoefficients ComputeLightSpot(float exponent, float cutoff, float directionX, float directionY, float directionZ)
{
    float a0 = exponent > 0 ? -1 - 5.36e-3f / std::sqrt(exponent) : -1.0f;
    float b0 = 1 / (1 + 0.273f * exponent);
    float a1 = CurveValue(SPOT_CURVES[0], exponent);
    float a2 = CurveValue(SPOT_CURVES[1], exponent);
    float b2 = 1 / (1 + 0.273f * exponent);
    float a3 = 0.9f + 0.278f * exponent;
    LightSpotCoefficients spot;
    if (cutoff > 0) {
        float cosineCutoff = std::max(std::cos(cutoff), 0.0f);
        float scale = std::max(a3, 1 / (1 - cosineCutoff));
        spot.falloff[0] = std::max(0.0f, a0 + b0 * scale);
        spot.falloff[1] = a1;
        spot.falloff[2] = a2 + b2 * scale;
        spot.direction[0] = -scale * directionX;
        spot.direction[1] = -scale * directionY;
        spot.direction[2] = -scale * directionZ;
        spot.direction[3] = 1 - scale;
    } else {
        spot.falloff[0] = b0;
        spot.falloff[1] = a1;
        spot.falloff[2] = a2 + b2;
        spot.direction[0] = -directionX;
        spot.direction[1] = -directionY;
        spot.direction[2] = -directionZ;
        spot.direction[3] = -1;
    }
    return spot;
}

}  // namespace xodk::graphics::gpu
