// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Points, lines and polygons (GL 1.5 §3.3-3.5; ARB_point_parameters, ARB_point_sprite): point size and parameters,
// line width and stipple, polygon modes, offset and stipple. The NV2A's smooth points are point sprites, which replace
// texture stage 3's coordinates; it has no line stipple (emit/fixed_function.cpp).

#include "engines/opengl/api/api.h"

#include <algorithm>
#include <cstring>

namespace xodk::graphics::gl {

namespace {

Context *ContextForCommand()
{
    Context *context = CurrentContext();
    if (context == nullptr || IsInsideBeginEnd(*context))
        return nullptr;
    return context;
}

// The values of one point parameter (three for the distance attenuation).
void SetPointParameter(GLenum pname, const GLfloat *params)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    PointState &points = context->state.fixedFunction.points;
    switch (pname) {
    case GL_POINT_SIZE_MIN:
    case GL_POINT_SIZE_MAX:
    case GL_POINT_FADE_THRESHOLD_SIZE:
        if (params[0] < 0.0f) {
            RecordError(*context, GL_INVALID_VALUE);
            return;
        }
        if (pname == GL_POINT_SIZE_MIN)
            points.minimumSize = params[0];
        else if (pname == GL_POINT_SIZE_MAX)
            points.maximumSize = params[0];
        else
            points.fadeThreshold = params[0];
        break;
    case GL_POINT_DISTANCE_ATTENUATION:
        std::copy(params, params + 3, points.distanceAttenuation);
        break;
    default:
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    context->MarkDirty(Dirty::POINTS_AND_LINES);
}

bool IsPolygonMode(GLenum mode)
{
    return mode == GL_POINT || mode == GL_LINE || mode == GL_FILL;
}

}  // namespace

// The point sprite's texture environment (glTexEnv with GL_POINT_SPRITE, GL_COORD_REPLACE): whether unit's coordinates
// are replaced. False for another parameter.
bool SetPointSpriteCoordinateReplace(Context &context, int unit, GLboolean replace)
{
    if (unit < 0 || unit >= static_cast<int>(gpu::TEXTURE_STAGES))
        return false;
    context.state.fixedFunction.points.coordinateReplace[unit] = replace != GL_FALSE;
    context.MarkDirty(Dirty::POINTS_AND_LINES);
    return true;
}

// --- Points

extern "C" void APIENTRY glPointSize(GLfloat size)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    if (size <= 0.0f) {
        RecordError(*context, GL_INVALID_VALUE);
        return;
    }
    context->state.fixedFunction.points.size = size;
    context->MarkDirty(Dirty::POINTS_AND_LINES);
}

extern "C" void APIENTRY glPointParameterf(GLenum pname, GLfloat param)
{
    if (pname == GL_POINT_DISTANCE_ATTENUATION) {
        if (Context *context = ContextForCommand())
            RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    SetPointParameter(pname, &param);
}

extern "C" void APIENTRY glPointParameterfv(GLenum pname, const GLfloat *params)
{
    SetPointParameter(pname, params);
}

extern "C" void APIENTRY glPointParameteri(GLenum pname, GLint param)
{
    glPointParameterf(pname, static_cast<GLfloat>(param));
}

extern "C" void APIENTRY glPointParameteriv(GLenum pname, const GLint *params)
{
    GLfloat values[3] = {static_cast<GLfloat>(params[0]), 0.0f, 0.0f};
    if (pname == GL_POINT_DISTANCE_ATTENUATION) {
        values[1] = static_cast<GLfloat>(params[1]);
        values[2] = static_cast<GLfloat>(params[2]);
    }
    SetPointParameter(pname, values);
}

// --- Lines

extern "C" void APIENTRY glLineWidth(GLfloat width)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    if (width <= 0.0f) {
        RecordError(*context, GL_INVALID_VALUE);
        return;
    }
    context->state.fixedFunction.lines.width = width;
    context->MarkDirty(Dirty::POINTS_AND_LINES);
}

extern "C" void APIENTRY glLineStipple(GLint factor, GLushort pattern)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    LineState &lines = context->state.fixedFunction.lines;
    lines.stippleRepeat = std::clamp(factor, 1, 256);
    lines.stipplePattern = pattern;
    context->MarkDirty(Dirty::POINTS_AND_LINES);
}

// --- Polygons

extern "C" void APIENTRY glPolygonMode(GLenum face, GLenum mode)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    bool validFace = face == GL_FRONT || face == GL_BACK || face == GL_FRONT_AND_BACK;
    if (!validFace || !IsPolygonMode(mode)) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    PolygonRasterState &polygons = context->state.fixedFunction.polygons;
    if (face != GL_BACK)
        polygons.frontMode = mode;
    if (face != GL_FRONT)
        polygons.backMode = mode;
    context->MarkDirty(Dirty::RASTER);
}

extern "C" void APIENTRY glPolygonOffset(GLfloat factor, GLfloat units)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    context->state.fixedFunction.polygons.offsetFactor = factor;
    context->state.fixedFunction.polygons.offsetUnits = units;
    context->MarkDirty(Dirty::RASTER);
}

// The pattern is read as the default unpacking reads it (rows of four bytes, the most significant bit first).
extern "C" void APIENTRY glPolygonStipple(const GLubyte *mask)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    std::memcpy(context->state.fixedFunction.polygons.stipplePattern, mask, sizeof(context->state.fixedFunction.polygons.stipplePattern));
    context->MarkDirty(Dirty::STIPPLE);
}

extern "C" void APIENTRY glGetPolygonStipple(GLubyte *mask)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    std::memcpy(mask, context->state.fixedFunction.polygons.stipplePattern, sizeof(context->state.fixedFunction.polygons.stipplePattern));
}

}  // namespace xodk::graphics::gl
