// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The initial fixed-function state (GL 1.5 tables 6.4 to 6.13): the values that differ from every light's, unit's and
// coordinate's own default.

#include "engines/opengl/state/fixed_function.h"

#include <algorithm>
#include <iterator>

namespace xodk::graphics::gl {

void InitializeFixedFunctionState(FixedFunctionState &state)
{
    state = FixedFunctionState{};
    // Light 0 is white; the others are black (§2.14.1).
    LightSource &light0 = state.lighting.lights[0];
    std::fill(std::begin(light0.diffuse), std::end(light0.diffuse), 1.0f);
    std::fill(std::begin(light0.specular), std::end(light0.specular), 1.0f);
    // s takes x and t takes y, in object and eye coordinates (§2.11.4).
    for (TextureGenerationUnit &unit : state.textureGeneration) {
        unit.coordinates[0].objectPlane[0] = 1.0f;
        unit.coordinates[0].eyePlane[0] = 1.0f;
        unit.coordinates[1].objectPlane[1] = 1.0f;
        unit.coordinates[1].eyePlane[1] = 1.0f;
    }
    std::fill(std::begin(state.polygons.stipplePattern), std::end(state.polygons.stipplePattern), uint8_t{0xFF});
}

}  // namespace xodk::graphics::gl
