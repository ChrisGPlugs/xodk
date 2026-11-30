// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Fog (GL 1.5 §3.10; EXT_fog_coord, NV_fog_distance): glFog's mode, density, start and end, colour, the coordinate's
// source and the distance mode. The emitter (emit/fixed_function.cpp) derives the NV2A's fog parameters from them.

#include "engines/opengl/api/api.h"


namespace xodk::graphics::gl {

namespace {

// Sets pname from params (four values for GL_FOG_COLOR, one for the rest).
void SetFog(GLenum pname, const GLfloat *params)
{
    Context *context = CurrentContext();
    if (context == nullptr || IsInsideBeginEnd(*context))
        return;
    FogState &fog = context->state.fixedFunction.fog;
    FogState before = fog;
    auto value = static_cast<GLenum>(params[0]);
    switch (pname) {
    case GL_FOG_MODE:
        if (value != GL_LINEAR && value != GL_EXP && value != GL_EXP2) {
            RecordError(*context, GL_INVALID_ENUM);
            return;
        }
        fog.mode = value;
        break;
    case GL_FOG_DENSITY:
        if (params[0] < 0.0f) {
            RecordError(*context, GL_INVALID_VALUE);
            return;
        }
        fog.density = params[0];
        break;
    case GL_FOG_START:
        fog.start = params[0];
        break;
    case GL_FOG_END:
        fog.end = params[0];
        break;
    case GL_FOG_INDEX:
        fog.index = params[0];
        break;
    case GL_FOG_COLOR:
        for (int channel = 0; channel < 4; channel++)
            fog.color[channel] = params[channel];
        break;
    case GL_FOG_COORDINATE_SOURCE:
        if (value != GL_FOG_COORDINATE && value != GL_FRAGMENT_DEPTH) {
            RecordError(*context, GL_INVALID_ENUM);
            return;
        }
        fog.coordinateSource = value;
        break;
    case GL_FOG_DISTANCE_MODE_NV:
        if (value != GL_EYE_RADIAL_NV && value != GL_EYE_PLANE && value != GL_EYE_PLANE_ABSOLUTE_NV) {
            RecordError(*context, GL_INVALID_ENUM);
            return;
        }
        fog.distanceMode = value;
        break;
    default:
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    // A value fog has already changes nothing a draw sends.
    if (fog != before)
        context->MarkDirty(Dirty::FOG);
}

}  // namespace

// --- The entry points

extern "C" void APIENTRY glFogf(GLenum pname, GLfloat param)
{
    if (pname == GL_FOG_COLOR) {
        if (Context *context = CurrentContext())
            RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    SetFog(pname, &param);
}

extern "C" void APIENTRY glFogi(GLenum pname, GLint param)
{
    glFogf(pname, static_cast<GLfloat>(param));
}

extern "C" void APIENTRY glFogfv(GLenum pname, const GLfloat *params)
{
    SetFog(pname, params);
}

extern "C" void APIENTRY glFogiv(GLenum pname, const GLint *params)
{
    GLfloat values[4] = {static_cast<GLfloat>(params[0]), 0.0f, 0.0f, 0.0f};
    if (pname == GL_FOG_COLOR) {
        for (int channel = 0; channel < 4; channel++)
            values[channel] = IntegerToColor(params[channel]);
    }
    SetFog(pname, values);
}

}  // namespace xodk::graphics::gl
