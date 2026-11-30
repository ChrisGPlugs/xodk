// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Lighting (GL 1.5 §2.14): glLight, glLightModel, glMaterial and glColorMaterial, and their queries. A light's position
// and spot direction are taken into eye coordinates by the model-view matrix when they are given, as GL says; the
// emitter (emit/fixed_function.cpp) turns the state into the NV2A's light and material registers.

#include "engines/opengl/api/api.h"

#include <algorithm>
#include <climits>
#include <cmath>

namespace xodk::graphics::gl {

namespace {

// The context for a lighting command (GL allows glMaterial between glBegin and glEnd), or null.
Context *LightingContext(bool allowedInsidePair)
{
    Context *context = CurrentContext();
    if (context == nullptr)
        return nullptr;
    if (!allowedInsidePair && IsInsideBeginEnd(*context))
        return nullptr;
    return context;
}

// The light GL_LIGHT0 + n names, or null (GL_INVALID_ENUM recorded).
LightSource *FindLight(Context &context, GLenum light)
{
    if (light < GL_LIGHT0 || light >= GL_LIGHT0 + static_cast<GLenum>(LIGHT_COUNT)) {
        RecordError(context, GL_INVALID_ENUM);
        return nullptr;
    }
    return &context.state.fixedFunction.lighting.lights[light - GL_LIGHT0];
}

// How many values a light, material or light model parameter takes; 0 for an unknown name.
int LightValueCount(GLenum pname)
{
    switch (pname) {
    case GL_AMBIENT:
    case GL_DIFFUSE:
    case GL_SPECULAR:
    case GL_POSITION:
    case GL_EMISSION:
    case GL_AMBIENT_AND_DIFFUSE:
    case GL_LIGHT_MODEL_AMBIENT:
        return 4;
    case GL_SPOT_DIRECTION:
        return 3;
    case GL_SPOT_EXPONENT:
    case GL_SPOT_CUTOFF:
    case GL_CONSTANT_ATTENUATION:
    case GL_LINEAR_ATTENUATION:
    case GL_QUADRATIC_ATTENUATION:
    case GL_SHININESS:
    case GL_LIGHT_MODEL_LOCAL_VIEWER:
    case GL_LIGHT_MODEL_TWO_SIDE:
    case GL_LIGHT_MODEL_COLOR_CONTROL:
        return 1;
    default:
        return 0;
    }
}

bool IsColorParameter(GLenum pname)
{
    return pname == GL_AMBIENT || pname == GL_DIFFUSE || pname == GL_SPECULAR || pname == GL_EMISSION || pname == GL_AMBIENT_AND_DIFFUSE
           || pname == GL_LIGHT_MODEL_AMBIENT;
}

// Integer parameters as floats: colours mapped, the rest as they are.
void IntegersToFloats(GLenum pname, const GLint *params, GLfloat values[4])
{
    int count = LightValueCount(pname);
    for (int index = 0; index < count; index++)
        values[index] = IsColorParameter(pname) ? IntegerToColor(params[index]) : static_cast<float>(params[index]);
}

void Copy4(GLfloat destination[4], const GLfloat source[4])
{
    std::copy(source, source + 4, destination);
}

// --- Lights

void SetLight(GLenum light, GLenum pname, const GLfloat *params)
{
    Context *context = LightingContext(false);
    if (context == nullptr)
        return;
    LightSource *source = FindLight(*context, light);
    if (source == nullptr)
        return;
    const mat4 &modelView = context->state.transform.modelView.Top();
    switch (pname) {
    case GL_AMBIENT:
        Copy4(source->ambient, params);
        break;
    case GL_DIFFUSE:
        Copy4(source->diffuse, params);
        break;
    case GL_SPECULAR:
        Copy4(source->specular, params);
        break;
    case GL_POSITION: {
        vec4 position = {params[0], params[1], params[2], params[3]};
        vec4 eye;
        glm_mat4_mulv(const_cast<vec4 *>(modelView), position, eye);
        Copy4(source->position, eye);
        break;
    }
    case GL_SPOT_DIRECTION: {
        vec3 direction = {params[0], params[1], params[2]};
        vec3 eye;
        glm_mat4_mulv3(const_cast<vec4 *>(modelView), direction, 0.0f, eye);
        std::copy(eye, eye + 3, source->spotDirection);
        break;
    }
    case GL_SPOT_EXPONENT:
        if (params[0] < 0.0f || params[0] > 128.0f) {
            RecordError(*context, GL_INVALID_VALUE);
            return;
        }
        source->spotExponent = params[0];
        break;
    case GL_SPOT_CUTOFF:
        if ((params[0] < 0.0f || params[0] > 90.0f) && params[0] != 180.0f) {
            RecordError(*context, GL_INVALID_VALUE);
            return;
        }
        source->spotCutoff = params[0];
        break;
    case GL_CONSTANT_ATTENUATION:
    case GL_LINEAR_ATTENUATION:
    case GL_QUADRATIC_ATTENUATION: {
        if (params[0] < 0.0f) {
            RecordError(*context, GL_INVALID_VALUE);
            return;
        }
        GLfloat *attenuation = pname == GL_CONSTANT_ATTENUATION ? &source->constantAttenuation
                               : pname == GL_LINEAR_ATTENUATION ? &source->linearAttenuation
                                                                : &source->quadraticAttenuation;
        *attenuation = params[0];
        break;
    }
    default:
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    context->MarkDirty(Dirty::LIGHTS);
}

// glLightf takes the parameters of one value only.
void SetLightValue(GLenum light, GLenum pname, GLfloat param)
{
    bool single = pname == GL_SPOT_EXPONENT || pname == GL_SPOT_CUTOFF || pname == GL_CONSTANT_ATTENUATION || pname == GL_LINEAR_ATTENUATION
                  || pname == GL_QUADRATIC_ATTENUATION;
    if (!single) {
        if (Context *context = LightingContext(false))
            RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    SetLight(light, pname, &param);
}

// --- The light model

void SetLightModel(GLenum pname, const GLfloat *params)
{
    Context *context = LightingContext(false);
    if (context == nullptr)
        return;
    LightingState &lighting = context->state.fixedFunction.lighting;
    switch (pname) {
    case GL_LIGHT_MODEL_AMBIENT:
        Copy4(lighting.modelAmbient, params);
        break;
    case GL_LIGHT_MODEL_LOCAL_VIEWER:
        lighting.localViewer = params[0] != 0.0f;
        break;
    case GL_LIGHT_MODEL_TWO_SIDE:
        lighting.twoSide = params[0] != 0.0f;
        break;
    case GL_LIGHT_MODEL_COLOR_CONTROL: {
        auto control = static_cast<GLenum>(params[0]);
        if (control != GL_SINGLE_COLOR && control != GL_SEPARATE_SPECULAR_COLOR) {
            RecordError(*context, GL_INVALID_ENUM);
            return;
        }
        lighting.colorControl = control;
        break;
    }
    default:
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    context->MarkDirty(Dirty::LIGHTS);
}

// --- Materials

void SetMaterial(GLenum face, GLenum pname, const GLfloat *params)
{
    Context *context = LightingContext(true);
    if (context == nullptr)
        return;
    if (face != GL_FRONT && face != GL_BACK && face != GL_FRONT_AND_BACK) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    if (pname == GL_SHININESS && (params[0] < 0.0f || params[0] > 128.0f)) {
        RecordError(*context, GL_INVALID_VALUE);
        return;
    }
    bool known = pname == GL_AMBIENT || pname == GL_DIFFUSE || pname == GL_SPECULAR || pname == GL_EMISSION || pname == GL_AMBIENT_AND_DIFFUSE
                 || pname == GL_SHININESS;
    if (!known) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    for (int side = 0; side < 2; side++) {
        if (face != GL_FRONT_AND_BACK && face != (side == 0 ? GL_FRONT : GL_BACK))
            continue;
        Material &material = context->state.fixedFunction.lighting.materials[side];
        if (pname == GL_AMBIENT || pname == GL_AMBIENT_AND_DIFFUSE)
            Copy4(material.ambient, params);
        if (pname == GL_DIFFUSE || pname == GL_AMBIENT_AND_DIFFUSE)
            Copy4(material.diffuse, params);
        if (pname == GL_SPECULAR)
            Copy4(material.specular, params);
        if (pname == GL_EMISSION)
            Copy4(material.emission, params);
        if (pname == GL_SHININESS)
            material.shininess = params[0];
    }
    context->MarkDirty(Dirty::LIGHTS);
}

// --- Queries

// The material of face (GL_FRONT or GL_BACK), or null (GL_INVALID_ENUM recorded).
const Material *FindMaterial(Context &context, GLenum face)
{
    if (face != GL_FRONT && face != GL_BACK) {
        RecordError(context, GL_INVALID_ENUM);
        return nullptr;
    }
    return &context.state.fixedFunction.lighting.materials[face == GL_FRONT ? 0 : 1];
}

// The light's parameter in values; its count, 0 for an unknown name (GL_INVALID_ENUM recorded).
int GetLight(Context &context, const LightSource &light, GLenum pname, GLfloat values[4])
{
    switch (pname) {
    case GL_AMBIENT:
        Copy4(values, light.ambient);
        return 4;
    case GL_DIFFUSE:
        Copy4(values, light.diffuse);
        return 4;
    case GL_SPECULAR:
        Copy4(values, light.specular);
        return 4;
    case GL_POSITION:
        Copy4(values, light.position);
        return 4;
    case GL_SPOT_DIRECTION:
        std::copy(light.spotDirection, light.spotDirection + 3, values);
        return 3;
    case GL_SPOT_EXPONENT:
        values[0] = light.spotExponent;
        return 1;
    case GL_SPOT_CUTOFF:
        values[0] = light.spotCutoff;
        return 1;
    case GL_CONSTANT_ATTENUATION:
        values[0] = light.constantAttenuation;
        return 1;
    case GL_LINEAR_ATTENUATION:
        values[0] = light.linearAttenuation;
        return 1;
    case GL_QUADRATIC_ATTENUATION:
        values[0] = light.quadraticAttenuation;
        return 1;
    default:
        RecordError(context, GL_INVALID_ENUM);
        return 0;
    }
}

int GetMaterial(Context &context, const Material &material, GLenum pname, GLfloat values[4])
{
    switch (pname) {
    case GL_AMBIENT:
        Copy4(values, material.ambient);
        return 4;
    case GL_DIFFUSE:
        Copy4(values, material.diffuse);
        return 4;
    case GL_SPECULAR:
        Copy4(values, material.specular);
        return 4;
    case GL_EMISSION:
        Copy4(values, material.emission);
        return 4;
    case GL_SHININESS:
        values[0] = material.shininess;
        return 1;
    default:
        RecordError(context, GL_INVALID_ENUM);
        return 0;
    }
}

// A queried colour read as integers: -1 to 1 onto the integer range (§6.1.2); other values rounded.
GLint ToQueriedInteger(GLenum pname, GLfloat value)
{
    if (!IsColorParameter(pname))
        return static_cast<GLint>(std::lround(value));
    double scaled = std::clamp(static_cast<double>(value), -1.0, 1.0) * (static_cast<double>(INT_MAX) + 0.5) - 0.5;
    return static_cast<GLint>(std::llround(scaled));
}

}  // namespace

float IntegerToColor(GLint value)
{
    return static_cast<float>((2.0 * value + 1.0) / 4294967295.0);
}

// --- The entry points

extern "C" void APIENTRY glLightf(GLenum light, GLenum pname, GLfloat param)
{
    SetLightValue(light, pname, param);
}

extern "C" void APIENTRY glLighti(GLenum light, GLenum pname, GLint param)
{
    SetLightValue(light, pname, static_cast<GLfloat>(param));
}

extern "C" void APIENTRY glLightfv(GLenum light, GLenum pname, const GLfloat *params)
{
    SetLight(light, pname, params);
}

extern "C" void APIENTRY glLightiv(GLenum light, GLenum pname, const GLint *params)
{
    GLfloat values[4] = {};
    IntegersToFloats(pname, params, values);
    SetLight(light, pname, values);
}

extern "C" void APIENTRY glLightModelf(GLenum pname, GLfloat param)
{
    if (pname == GL_LIGHT_MODEL_AMBIENT) {
        if (Context *context = LightingContext(false))
            RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    SetLightModel(pname, &param);
}

extern "C" void APIENTRY glLightModeli(GLenum pname, GLint param)
{
    glLightModelf(pname, static_cast<GLfloat>(param));
}

extern "C" void APIENTRY glLightModelfv(GLenum pname, const GLfloat *params)
{
    SetLightModel(pname, params);
}

extern "C" void APIENTRY glLightModeliv(GLenum pname, const GLint *params)
{
    GLfloat values[4] = {};
    IntegersToFloats(pname, params, values);
    SetLightModel(pname, values);
}

extern "C" void APIENTRY glMaterialf(GLenum face, GLenum pname, GLfloat param)
{
    if (pname != GL_SHININESS) {
        if (Context *context = LightingContext(true))
            RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    SetMaterial(face, pname, &param);
}

extern "C" void APIENTRY glMateriali(GLenum face, GLenum pname, GLint param)
{
    glMaterialf(face, pname, static_cast<GLfloat>(param));
}

extern "C" void APIENTRY glMaterialfv(GLenum face, GLenum pname, const GLfloat *params)
{
    SetMaterial(face, pname, params);
}

extern "C" void APIENTRY glMaterialiv(GLenum face, GLenum pname, const GLint *params)
{
    GLfloat values[4] = {};
    IntegersToFloats(pname, params, values);
    SetMaterial(face, pname, values);
}

extern "C" void APIENTRY glColorMaterial(GLenum face, GLenum mode)
{
    Context *context = LightingContext(false);
    if (context == nullptr)
        return;
    bool validFace = face == GL_FRONT || face == GL_BACK || face == GL_FRONT_AND_BACK;
    bool validMode = mode == GL_EMISSION || mode == GL_AMBIENT || mode == GL_DIFFUSE || mode == GL_SPECULAR || mode == GL_AMBIENT_AND_DIFFUSE;
    if (!validFace || !validMode) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    LightingState &lighting = context->state.fixedFunction.lighting;
    lighting.colorMaterialFace = face;
    lighting.colorMaterialParameter = mode;
    context->MarkDirty(Dirty::LIGHTS);
}

extern "C" void APIENTRY glGetLightfv(GLenum light, GLenum pname, GLfloat *params)
{
    Context *context = LightingContext(false);
    if (context == nullptr)
        return;
    const LightSource *source = FindLight(*context, light);
    GLfloat values[4];
    int count = source != nullptr ? GetLight(*context, *source, pname, values) : 0;
    std::copy(values, values + count, params);
}

extern "C" void APIENTRY glGetLightiv(GLenum light, GLenum pname, GLint *params)
{
    Context *context = LightingContext(false);
    if (context == nullptr)
        return;
    const LightSource *source = FindLight(*context, light);
    GLfloat values[4];
    int count = source != nullptr ? GetLight(*context, *source, pname, values) : 0;
    for (int index = 0; index < count; index++)
        params[index] = ToQueriedInteger(pname, values[index]);
}

extern "C" void APIENTRY glGetMaterialfv(GLenum face, GLenum pname, GLfloat *params)
{
    Context *context = LightingContext(false);
    if (context == nullptr)
        return;
    const Material *material = FindMaterial(*context, face);
    GLfloat values[4];
    int count = material != nullptr ? GetMaterial(*context, *material, pname, values) : 0;
    std::copy(values, values + count, params);
}

extern "C" void APIENTRY glGetMaterialiv(GLenum face, GLenum pname, GLint *params)
{
    Context *context = LightingContext(false);
    if (context == nullptr)
        return;
    const Material *material = FindMaterial(*context, face);
    GLfloat values[4];
    int count = material != nullptr ? GetMaterial(*context, *material, pname, values) : 0;
    for (int index = 0; index < count; index++)
        params[index] = ToQueriedInteger(pname, values[index]);
}

}  // namespace xodk::graphics::gl
