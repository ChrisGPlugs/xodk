// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// glGet of the fixed-function state (GL 1.5 tables 6.5 to 6.13 and 6.32 on): the current secondary colour
// and fog coordinate, the light model and colour material, fog, points, lines, polygons, the stencil faces, blending,
// the alpha test, the logic operation, their arrays and their limits.

#include "engines/opengl/api/api.h"

namespace xodk::graphics::gl {

namespace {

using Kind = StateValue::Kind;

double Number(GLenum value)
{
    return static_cast<double>(value);
}

bool QueryLighting(const FixedFunctionState &fixed, GLenum name, StateValue &value)
{
    const LightingState &lighting = fixed.lighting;
    const GLfloat *ambient = lighting.modelAmbient;
    switch (name) {
    case GL_LIGHT_MODEL_AMBIENT:
        value.Set(Kind::NORMALIZED, {ambient[0], ambient[1], ambient[2], ambient[3]});
        return true;
    case GL_LIGHT_MODEL_LOCAL_VIEWER:
        value.Set(Kind::BOOLEAN, {lighting.localViewer ? 1.0 : 0.0});
        return true;
    case GL_LIGHT_MODEL_TWO_SIDE:
        value.Set(Kind::BOOLEAN, {lighting.twoSide ? 1.0 : 0.0});
        return true;
    case GL_LIGHT_MODEL_COLOR_CONTROL:
        value.Set(Kind::INTEGER, {Number(lighting.colorControl)});
        return true;
    case GL_COLOR_MATERIAL_FACE:
        value.Set(Kind::INTEGER, {Number(lighting.colorMaterialFace)});
        return true;
    case GL_COLOR_MATERIAL_PARAMETER:
        value.Set(Kind::INTEGER, {Number(lighting.colorMaterialParameter)});
        return true;
    default:
        return false;
    }
}

bool QueryFog(const FogState &fog, GLenum name, StateValue &value)
{
    switch (name) {
    case GL_FOG_MODE:
        value.Set(Kind::INTEGER, {Number(fog.mode)});
        return true;
    case GL_FOG_DENSITY:
        value.Set(Kind::FLOAT, {fog.density});
        return true;
    case GL_FOG_START:
        value.Set(Kind::FLOAT, {fog.start});
        return true;
    case GL_FOG_END:
        value.Set(Kind::FLOAT, {fog.end});
        return true;
    case GL_FOG_INDEX:
        value.Set(Kind::FLOAT, {fog.index});
        return true;
    case GL_FOG_COLOR:
        value.Set(Kind::NORMALIZED, {fog.color[0], fog.color[1], fog.color[2], fog.color[3]});
        return true;
    case GL_FOG_COORDINATE_SOURCE:
        value.Set(Kind::INTEGER, {Number(fog.coordinateSource)});
        return true;
    case GL_FOG_DISTANCE_MODE_NV:
        value.Set(Kind::INTEGER, {Number(fog.distanceMode)});
        return true;
    default:
        return false;
    }
}

bool QueryRasterization(const FixedFunctionState &fixed, GLenum name, StateValue &value)
{
    const PointState &points = fixed.points;
    const LineState &lines = fixed.lines;
    const PolygonRasterState &polygons = fixed.polygons;
    switch (name) {
    case GL_POINT_SIZE:
        value.Set(Kind::FLOAT, {points.size});
        return true;
    case GL_POINT_SIZE_MIN:
        value.Set(Kind::FLOAT, {points.minimumSize});
        return true;
    case GL_POINT_SIZE_MAX:
        value.Set(Kind::FLOAT, {points.maximumSize});
        return true;
    case GL_POINT_FADE_THRESHOLD_SIZE:
        value.Set(Kind::FLOAT, {points.fadeThreshold});
        return true;
    case GL_POINT_DISTANCE_ATTENUATION:
        value.Set(Kind::FLOAT, {points.distanceAttenuation[0], points.distanceAttenuation[1], points.distanceAttenuation[2]});
        return true;
    case GL_POINT_SIZE_RANGE:
    case GL_ALIASED_POINT_SIZE_RANGE:
        value.Set(Kind::FLOAT, {1.0, MAXIMUM_POINT_SIZE});
        return true;
    case GL_POINT_SIZE_GRANULARITY:
    case GL_LINE_WIDTH_GRANULARITY:
        value.Set(Kind::FLOAT, {0.125});
        return true;
    case GL_LINE_WIDTH:
        value.Set(Kind::FLOAT, {lines.width});
        return true;
    case GL_LINE_WIDTH_RANGE:
    case GL_ALIASED_LINE_WIDTH_RANGE:
        value.Set(Kind::FLOAT, {1.0, MAXIMUM_LINE_WIDTH});
        return true;
    case GL_LINE_STIPPLE_PATTERN:
        value.Set(Kind::INTEGER, {static_cast<double>(lines.stipplePattern)});
        return true;
    case GL_LINE_STIPPLE_REPEAT:
        value.Set(Kind::INTEGER, {static_cast<double>(lines.stippleRepeat)});
        return true;
    case GL_POLYGON_MODE:
        value.Set(Kind::INTEGER, {Number(polygons.frontMode), Number(polygons.backMode)});
        return true;
    case GL_POLYGON_OFFSET_FACTOR:
        value.Set(Kind::FLOAT, {polygons.offsetFactor});
        return true;
    case GL_POLYGON_OFFSET_UNITS:
        value.Set(Kind::FLOAT, {polygons.offsetUnits});
        return true;
    default:
        return false;
    }
}

// The front face's (slot STENCIL_FRONT) or GL 2.0's back face's (STENCIL_BACK) state.
bool QueryStencilFace(const Context &context, int slot, GLenum name, StateValue &value)
{
    const StencilFace &face = context.state.fixedFunction.stencil.faces[slot];
    bool back = slot == STENCIL_BACK;
    if (name == (back ? GL_STENCIL_BACK_FUNC : GL_STENCIL_FUNC))
        value.Set(Kind::INTEGER, {Number(face.function)});
    else if (name == (back ? GL_STENCIL_BACK_REF : GL_STENCIL_REF))
        value.Set(Kind::INTEGER, {static_cast<double>(face.reference)});
    else if (name == (back ? GL_STENCIL_BACK_VALUE_MASK : GL_STENCIL_VALUE_MASK))
        value.Set(Kind::INTEGER, {static_cast<double>(static_cast<GLint>(face.valueMask))});
    else if (name == (back ? GL_STENCIL_BACK_FAIL : GL_STENCIL_FAIL))
        value.Set(Kind::INTEGER, {Number(face.fail)});
    else if (name == (back ? GL_STENCIL_BACK_PASS_DEPTH_FAIL : GL_STENCIL_PASS_DEPTH_FAIL))
        value.Set(Kind::INTEGER, {Number(face.depthFail)});
    else if (name == (back ? GL_STENCIL_BACK_PASS_DEPTH_PASS : GL_STENCIL_PASS_DEPTH_PASS))
        value.Set(Kind::INTEGER, {Number(face.depthPass)});
    else if (back && name == GL_STENCIL_BACK_WRITEMASK)
        value.Set(Kind::INTEGER, {static_cast<double>(static_cast<GLint>(face.writeMask))});
    else
        return false;
    return true;
}

bool QueryFragmentOperations(const Context &context, GLenum name, StateValue &value)
{
    const FixedFunctionState &fixed = context.state.fixedFunction;
    const BlendState &blend = fixed.blend;
    if (QueryStencilFace(context, STENCIL_FRONT, name, value) || QueryStencilFace(context, STENCIL_BACK, name, value))
        return true;
    switch (name) {
    case GL_ACTIVE_STENCIL_FACE_EXT:
        value.Set(Kind::INTEGER, {Number(fixed.stencil.activeFace)});
        return true;
    case GL_BLEND_SRC:
    case GL_BLEND_SRC_RGB:
        value.Set(Kind::INTEGER, {Number(blend.sourceRgb)});
        return true;
    case GL_BLEND_DST:
    case GL_BLEND_DST_RGB:
        value.Set(Kind::INTEGER, {Number(blend.destinationRgb)});
        return true;
    case GL_BLEND_SRC_ALPHA:
        value.Set(Kind::INTEGER, {Number(blend.sourceAlpha)});
        return true;
    case GL_BLEND_DST_ALPHA:
        value.Set(Kind::INTEGER, {Number(blend.destinationAlpha)});
        return true;
    case GL_BLEND_EQUATION:
        value.Set(Kind::INTEGER, {Number(blend.equationRgb)});
        return true;
    case GL_BLEND_EQUATION_ALPHA:
        value.Set(Kind::INTEGER, {Number(blend.equationAlpha)});
        return true;
    case GL_BLEND_COLOR:
        value.Set(Kind::NORMALIZED, {blend.color[0], blend.color[1], blend.color[2], blend.color[3]});
        return true;
    case GL_ALPHA_TEST_FUNC:
        value.Set(Kind::INTEGER, {Number(fixed.alphaTest.function)});
        return true;
    case GL_ALPHA_TEST_REF:
        value.Set(Kind::NORMALIZED, {fixed.alphaTest.reference});
        return true;
    case GL_LOGIC_OP_MODE:
        value.Set(Kind::INTEGER, {Number(fixed.logicOperation.operation)});
        return true;
    case GL_MAX_CLIP_PLANES:
        value.Set(Kind::INTEGER, {static_cast<double>(CLIP_PLANE_COUNT)});
        return true;
    default:
        return false;
    }
}

// The state of a client array: its size, type and stride.
bool QueryArray(const ClientArray &array, GLenum name, GLenum sizeName, GLenum typeName, GLenum strideName, StateValue &value)
{
    if (name == sizeName && sizeName != 0)
        value.Set(Kind::INTEGER, {static_cast<double>(array.size)});
    else if (name == typeName)
        value.Set(Kind::INTEGER, {static_cast<double>(array.type)});
    else if (name == strideName)
        value.Set(Kind::INTEGER, {static_cast<double>(array.stride)});
    else
        return false;
    return true;
}

}  // namespace

bool QueryFixedFunction(const Context &context, GLenum name, StateValue &value)
{
    const FixedFunctionState &fixed = context.state.fixedFunction;
    const VertexArrayState &arrays = context.state.arrays;
    return QueryLighting(fixed, name, value) || QueryFog(fixed.fog, name, value) || QueryRasterization(fixed, name, value)
           || QueryFragmentOperations(context, name, value)
           || QueryArray(arrays.secondaryColor, name, GL_SECONDARY_COLOR_ARRAY_SIZE, GL_SECONDARY_COLOR_ARRAY_TYPE, GL_SECONDARY_COLOR_ARRAY_STRIDE, value)
           || QueryArray(arrays.fogCoordinate, name, 0, GL_FOG_COORD_ARRAY_TYPE, GL_FOG_COORD_ARRAY_STRIDE, value);
}

}  // namespace xodk::graphics::gl
