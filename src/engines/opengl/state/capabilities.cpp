// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The GL 1.5 capabilities (glEnable) recorded but not applied yet: glIsEnabled and glGet answer for them,
// and the draws do not change.

#include "engines/opengl/state/state.h"

#include <algorithm>
#include <iterator>

namespace xodk::graphics::gl {

namespace {

// Bit n of RecordedCapabilities is RECORDED_CAPABILITIES[n].
constexpr GLenum RECORDED_CAPABILITIES[] = {
    GL_ALPHA_TEST, GL_AUTO_NORMAL, GL_BLEND, GL_COLOR_LOGIC_OP, GL_COLOR_MATERIAL, GL_COLOR_SUM, GL_DITHER, GL_FOG,
    GL_CLIP_PLANE0, GL_CLIP_PLANE1, GL_CLIP_PLANE2, GL_CLIP_PLANE3, GL_CLIP_PLANE4, GL_CLIP_PLANE5,
    GL_LIGHTING, GL_LIGHT0, GL_LIGHT1, GL_LIGHT2, GL_LIGHT3, GL_LIGHT4, GL_LIGHT5, GL_LIGHT6, GL_LIGHT7,
    GL_LINE_SMOOTH, GL_LINE_STIPPLE, GL_POINT_SMOOTH, GL_POLYGON_SMOOTH, GL_POLYGON_STIPPLE,
    GL_POLYGON_OFFSET_FILL, GL_POLYGON_OFFSET_LINE, GL_POLYGON_OFFSET_POINT, GL_RESCALE_NORMAL,
    GL_MULTISAMPLE, GL_SAMPLE_ALPHA_TO_COVERAGE, GL_SAMPLE_ALPHA_TO_ONE, GL_SAMPLE_COVERAGE, GL_STENCIL_TEST,
    GL_TEXTURE_1D, GL_TEXTURE_2D, GL_TEXTURE_3D, GL_TEXTURE_CUBE_MAP,
    GL_TEXTURE_GEN_S, GL_TEXTURE_GEN_T, GL_TEXTURE_GEN_R, GL_TEXTURE_GEN_Q,
};

static_assert(std::size(RECORDED_CAPABILITIES) <= 64);

}  // namespace

RecordedCapabilities RecordedCapabilityBit(GLenum capability)
{
    const GLenum *found = std::find(std::begin(RECORDED_CAPABILITIES), std::end(RECORDED_CAPABILITIES), capability);
    if (found == std::end(RECORDED_CAPABILITIES))
        return 0;
    return RecordedCapabilities{1} << (found - std::begin(RECORDED_CAPABILITIES));
}

}  // namespace xodk::graphics::gl
