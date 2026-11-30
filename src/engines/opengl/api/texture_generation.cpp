// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Texture coordinate generation (GL 1.5 §2.11.4) and user clip planes (§2.12): glTexGen of the active texture unit and
// glClipPlane, and their queries. Eye planes are taken into eye coordinates by the inverse of the model-view matrix
// when they are given, as GL says; the NV2A generates the coordinates (emit/fixed_function.cpp), and clips with texture
// stages in CLIP_PLANE mode on coordinates generated from the clip planes.

#include "engines/opengl/api/api.h"

#include <algorithm>
#include <cmath>

namespace xodk::graphics::gl {

namespace {

// A plane given in object coordinates, in eye coordinates: the plane times the inverse model-view matrix.
void PlaneToEyeCoordinates(const Context &context, const GLfloat plane[4], GLfloat eye[4])
{
    mat4 inverse;
    glm_mat4_inv(const_cast<vec4 *>(context.state.transform.modelView.Top()), inverse);
    // A row vector times the matrix: the transposed matrix times the column vector.
    mat4 transposed;
    glm_mat4_transpose_to(inverse, transposed);
    vec4 source = {plane[0], plane[1], plane[2], plane[3]};
    vec4 result;
    glm_mat4_mulv(transposed, source, result);
    std::copy(result, result + 4, eye);
}

// The coordinate's generation of the active unit, or null (GL_INVALID_ENUM recorded).
CoordinateGeneration *FindCoordinate(Context &context, GLenum coordinate)
{
    if (coordinate < GL_S || coordinate > GL_Q) {
        RecordError(context, GL_INVALID_ENUM);
        return nullptr;
    }
    TextureGenerationUnit &unit = context.state.fixedFunction.textureGeneration[context.state.transform.activeTextureUnit];
    return &unit.coordinates[coordinate - GL_S];
}

// Whether mode can generate coordinate: the sphere map s and t only, the reflection and normal maps s, t and r.
bool ModeAllowed(GLenum coordinate, GLenum mode)
{
    switch (mode) {
    case GL_OBJECT_LINEAR:
    case GL_EYE_LINEAR:
        return true;
    case GL_SPHERE_MAP:
        return coordinate == GL_S || coordinate == GL_T;
    case GL_REFLECTION_MAP:
    case GL_NORMAL_MAP:
        return coordinate != GL_Q;
    default:
        return false;
    }
}

void SetTextureGeneration(GLenum coordinate, GLenum pname, const GLfloat *params)
{
    Context *context = CurrentContext();
    if (context == nullptr || IsInsideBeginEnd(*context))
        return;
    CoordinateGeneration *generation = FindCoordinate(*context, coordinate);
    if (generation == nullptr)
        return;
    switch (pname) {
    case GL_TEXTURE_GEN_MODE: {
        auto mode = static_cast<GLenum>(params[0]);
        if (!ModeAllowed(coordinate, mode)) {
            RecordError(*context, GL_INVALID_ENUM);
            return;
        }
        generation->mode = mode;
        break;
    }
    case GL_OBJECT_PLANE:
        std::copy(params, params + 4, generation->objectPlane);
        break;
    case GL_EYE_PLANE:
        PlaneToEyeCoordinates(*context, params, generation->eyePlane);
        break;
    default:
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    context->MarkDirty(Dirty::TEXTURE_GENERATION);
}

// The coordinate's parameter in values; its count, 0 on an error.
int GetTextureGeneration(GLenum coordinate, GLenum pname, GLfloat values[4])
{
    Context *context = CurrentContext();
    if (context == nullptr || IsInsideBeginEnd(*context))
        return 0;
    CoordinateGeneration *generation = FindCoordinate(*context, coordinate);
    if (generation == nullptr)
        return 0;
    switch (pname) {
    case GL_TEXTURE_GEN_MODE:
        values[0] = static_cast<GLfloat>(generation->mode);
        return 1;
    case GL_OBJECT_PLANE:
        std::copy(generation->objectPlane, generation->objectPlane + 4, values);
        return 4;
    case GL_EYE_PLANE:
        std::copy(generation->eyePlane, generation->eyePlane + 4, values);
        return 4;
    default:
        RecordError(*context, GL_INVALID_ENUM);
        return 0;
    }
}

}  // namespace

// --- glTexGen

extern "C" void APIENTRY glTexGenf(GLenum coordinate, GLenum pname, GLfloat param)
{
    if (pname != GL_TEXTURE_GEN_MODE) {
        if (Context *context = CurrentContext())
            RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    SetTextureGeneration(coordinate, pname, &param);
}

extern "C" void APIENTRY glTexGeni(GLenum coordinate, GLenum pname, GLint param)
{
    glTexGenf(coordinate, pname, static_cast<GLfloat>(param));
}

extern "C" void APIENTRY glTexGend(GLenum coordinate, GLenum pname, GLdouble param)
{
    glTexGenf(coordinate, pname, static_cast<GLfloat>(param));
}

extern "C" void APIENTRY glTexGenfv(GLenum coordinate, GLenum pname, const GLfloat *params)
{
    SetTextureGeneration(coordinate, pname, params);
}

extern "C" void APIENTRY glTexGeniv(GLenum coordinate, GLenum pname, const GLint *params)
{
    int count = pname == GL_TEXTURE_GEN_MODE ? 1 : 4;
    GLfloat values[4] = {};
    for (int index = 0; index < count; index++)
        values[index] = static_cast<GLfloat>(params[index]);
    SetTextureGeneration(coordinate, pname, values);
}

extern "C" void APIENTRY glTexGendv(GLenum coordinate, GLenum pname, const GLdouble *params)
{
    int count = pname == GL_TEXTURE_GEN_MODE ? 1 : 4;
    GLfloat values[4] = {};
    for (int index = 0; index < count; index++)
        values[index] = static_cast<GLfloat>(params[index]);
    SetTextureGeneration(coordinate, pname, values);
}

extern "C" void APIENTRY glGetTexGenfv(GLenum coordinate, GLenum pname, GLfloat *params)
{
    GLfloat values[4];
    int count = GetTextureGeneration(coordinate, pname, values);
    std::copy(values, values + count, params);
}

extern "C" void APIENTRY glGetTexGeniv(GLenum coordinate, GLenum pname, GLint *params)
{
    GLfloat values[4];
    int count = GetTextureGeneration(coordinate, pname, values);
    for (int index = 0; index < count; index++)
        params[index] = static_cast<GLint>(std::lround(values[index]));
}

extern "C" void APIENTRY glGetTexGendv(GLenum coordinate, GLenum pname, GLdouble *params)
{
    GLfloat values[4];
    int count = GetTextureGeneration(coordinate, pname, values);
    std::copy(values, values + count, params);
}

// --- Clip planes

extern "C" void APIENTRY glClipPlane(GLenum plane, const GLdouble *equation)
{
    Context *context = CurrentContext();
    if (context == nullptr || IsInsideBeginEnd(*context))
        return;
    if (plane < GL_CLIP_PLANE0 || plane >= GL_CLIP_PLANE0 + static_cast<GLenum>(CLIP_PLANE_COUNT)) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    GLfloat values[4];
    for (int index = 0; index < 4; index++)
        values[index] = static_cast<GLfloat>(equation[index]);
    PlaneToEyeCoordinates(*context, values, context->state.fixedFunction.clipPlanes.planes[plane - GL_CLIP_PLANE0]);
    context->MarkDirty(Dirty::CLIP_PLANES);
}

extern "C" void APIENTRY glGetClipPlane(GLenum plane, GLdouble *equation)
{
    Context *context = CurrentContext();
    if (context == nullptr || IsInsideBeginEnd(*context))
        return;
    if (plane < GL_CLIP_PLANE0 || plane >= GL_CLIP_PLANE0 + static_cast<GLenum>(CLIP_PLANE_COUNT)) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    const GLfloat *stored = context->state.fixedFunction.clipPlanes.planes[plane - GL_CLIP_PLANE0];
    std::copy(stored, stored + 4, equation);
}

}  // namespace xodk::graphics::gl
