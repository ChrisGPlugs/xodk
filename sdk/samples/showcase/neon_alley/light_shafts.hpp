// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The light in the haze of the mist and steam step: a soft cone under the swinging lamp and faint shafts in front of
// the neon signs. Each is plain geometry added to the frame (no texture, additive, depth-tested without depth writes),
// most opaque where it leaves its light and fading out away from it and where it is seen edge on, so it reads as lit
// air rather than as a surface.

#pragma once

#include "finale_sign.hpp"
#include "scene.hpp"

namespace neon_alley {

// The lamp's cone of hazy light, along its swing. Returns the draws it made.
[[nodiscard]] int DrawLampCone(const Lamp &lamp, const Camera &camera);

// The shafts in front of the "NV2A" sign, the fixtures (as bright as their tubes are at animation time seconds) and the
// finale sign once it is lit. Returns the draws it made.
[[nodiscard]] int DrawNeonShafts(const FinaleSign &finale, const Camera &camera, float seconds);

}  // namespace neon_alley
