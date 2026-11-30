// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The specular power curve and spot lights sent to the GPU; their coefficients are computed in lighting_curves.cpp.

#include "graphics/gpu/driver.h"

namespace xodk::graphics::gpu {

namespace {

void SetSpecular(bool back, float shininess)
{
    float coefficients[6];
    ComputeSpecularCoefficients(shininess, coefficients);
    PushBuffer push = BeginPush();
    if (back)
        push.SetBackSpecularParameters(coefficients);
    else
        push.SetSpecularParameters(coefficients);
    EndPush(push);
}

}  // namespace

void SetSpecularShininess(float shininess)
{
    SetSpecular(false, shininess);
}

void SetBackSpecularShininess(float shininess)
{
    SetSpecular(true, shininess);
}

void SetLightSpot(uint32_t light, float exponent, float cutoff, float directionX, float directionY, float directionZ)
{
    LightSpotCoefficients spot = ComputeLightSpot(exponent, cutoff, directionX, directionY, directionZ);
    PushBuffer push = BeginPush();
    push.SetLightSpotFalloff(light, spot.falloff[0], spot.falloff[1], spot.falloff[2])
        .SetLightSpotDirection(light, spot.direction[0], spot.direction[1], spot.direction[2], spot.direction[3]);
    EndPush(push);
}

}  // namespace xodk::graphics::gpu
