// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The capabilities of the fixed function that glEnable, glDisable and glIsEnabled take (GL 1.5 chapter 6's
// enables; EXT_stencil_two_side, ARB_point_sprite): the bool state behind each and the group it is in.

#include "engines/opengl/api/api.h"

namespace xodk::graphics::gl {

namespace {

// A capability numbered from first (GL_LIGHT0 + n, ...): n, or -1 outside first to first + count - 1.
int IndexFrom(GLenum capability, GLenum first, int count)
{
    if (capability < first || capability >= first + static_cast<GLenum>(count))
        return -1;
    return static_cast<int>(capability - first);
}

bool *Found(bool *state, Dirty found, Dirty *group)
{
    *group = found;
    return state;
}

}  // namespace

bool *FixedFunctionCapability(Context &context, GLenum capability, Dirty *group)
{
    State &state = context.state;
    FixedFunctionState &fixed = state.fixedFunction;
    if (int light = IndexFrom(capability, GL_LIGHT0, LIGHT_COUNT); light >= 0)
        return Found(&fixed.lighting.lightEnabled[light], Dirty::LIGHTS, group);
    if (int plane = IndexFrom(capability, GL_CLIP_PLANE0, CLIP_PLANE_COUNT); plane >= 0)
        return Found(&fixed.clipPlanes.enabled[plane], Dirty::CLIP_PLANES, group);
    // GL_TEXTURE_GEN_S to _Q are consecutive; they belong to the active texture unit.
    if (int coordinate = IndexFrom(capability, GL_TEXTURE_GEN_S, GENERATED_COORDINATES); coordinate >= 0) {
        TextureGenerationUnit &unit = fixed.textureGeneration[state.transform.activeTextureUnit];
        return Found(&unit.coordinates[coordinate].enabled, Dirty::TEXTURE_GENERATION, group);
    }
    switch (capability) {
    case GL_LIGHTING:
        return Found(&fixed.lighting.enabled, Dirty::LIGHTS, group);
    case GL_COLOR_MATERIAL:
        return Found(&fixed.lighting.colorMaterial, Dirty::LIGHTS, group);
    case GL_COLOR_SUM:
        return Found(&fixed.lighting.colorSum, Dirty::LIGHTS, group);
    case GL_RESCALE_NORMAL:
        return Found(&fixed.rescaleNormal, Dirty::TRANSFORM, group);
    case GL_FOG:
        return Found(&fixed.fog.enabled, Dirty::FOG, group);
    case GL_POINT_SMOOTH:
        return Found(&fixed.points.smooth, Dirty::POINTS_AND_LINES, group);
    case GL_POINT_SPRITE:
        return Found(&fixed.points.sprite, Dirty::POINTS_AND_LINES, group);
    case GL_LINE_SMOOTH:
        return Found(&fixed.lines.smooth, Dirty::POINTS_AND_LINES, group);
    case GL_LINE_STIPPLE:
        return Found(&fixed.lines.stipple, Dirty::POINTS_AND_LINES, group);
    case GL_POLYGON_OFFSET_FILL:
        return Found(&fixed.polygons.offsetFill, Dirty::RASTER, group);
    case GL_POLYGON_OFFSET_LINE:
        return Found(&fixed.polygons.offsetLine, Dirty::RASTER, group);
    case GL_POLYGON_OFFSET_POINT:
        return Found(&fixed.polygons.offsetPoint, Dirty::RASTER, group);
    case GL_POLYGON_SMOOTH:
        return Found(&fixed.polygons.smooth, Dirty::RASTER, group);
    case GL_POLYGON_STIPPLE:
        return Found(&fixed.polygons.stipple, Dirty::STIPPLE, group);
    case GL_STENCIL_TEST:
        return Found(&state.stencil.test, Dirty::STENCIL, group);
    case GL_STENCIL_TEST_TWO_SIDE_EXT:
        return Found(&fixed.stencil.twoSide, Dirty::STENCIL, group);
    case GL_BLEND:
        return Found(&state.color.blend, Dirty::BLEND, group);
    case GL_DITHER:
        return Found(&state.color.dither, Dirty::BLEND, group);
    case GL_ALPHA_TEST:
        return Found(&fixed.alphaTest.enabled, Dirty::ALPHA_TEST, group);
    case GL_COLOR_LOGIC_OP:
        // The logic operation turns blending off: both groups (ResolveFixedFunctionDependencies).
        return Found(&fixed.logicOperation.enabled, Dirty::LOGIC_OPERATION, group);
    default:
        return nullptr;
    }
}

}  // namespace xodk::graphics::gl
