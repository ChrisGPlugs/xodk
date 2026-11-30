// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// OpenGL ES 1.1 on the GL core: its context functions (glContextInit, glFlipNV2A,
// glSwapInterval, glShowFPSNV2A) over the native context API, and the ES entry points GL 1.5 lacks: the single-precision
// glFrustumf and glOrthof, and the fixed-point (GL_FIXED, 16.16) forms, each converting its values and calling the GL
// function. The ES entry points with GL names (glClear, glTexImage2D, ...) are the core's own.

#include "engines/opengl/api/api.h"

#include <GLES/gl.h>
#include <array>
#include <chrono>
#include <xodk/debug/output.hpp>
#include <xodk/graphics/video.hpp>

namespace xodk::graphics::gl {

namespace {

using Clock = std::chrono::steady_clock;

// Whether glFlipNV2A shows the frame rate, and its count since the last update.
bool showFrameRate = false;
int framesCounted = 0;
float framesPerSecond = 0.0f;
Clock::time_point countStart;

float FromFixed(GLfixed value)
{
    return static_cast<float>(value) / 65536.0f;
}

GLfixed ToFixed(float value)
{
    return static_cast<GLfixed>(value * 65536.0f);
}

// A parameter given as fixed point: colours and other values convert alike; enumerants (filter modes, wrap modes,
// texture functions) are taken as they are, as ES 1.1 §2.1.2 says.
bool IsEnumParameter(GLenum name)
{
    switch (name) {
    case GL_TEXTURE_MIN_FILTER:
    case GL_TEXTURE_MAG_FILTER:
    case GL_TEXTURE_WRAP_S:
    case GL_TEXTURE_WRAP_T:
    case GL_GENERATE_MIPMAP:
    case GL_TEXTURE_ENV_MODE:
    case GL_FOG_MODE:
    case GL_COMBINE_RGB:
    case GL_COMBINE_ALPHA:
    case GL_SRC0_RGB:
    case GL_SRC1_RGB:
    case GL_SRC2_RGB:
    case GL_SRC0_ALPHA:
    case GL_SRC1_ALPHA:
    case GL_SRC2_ALPHA:
    case GL_OPERAND0_RGB:
    case GL_OPERAND1_RGB:
    case GL_OPERAND2_RGB:
    case GL_OPERAND0_ALPHA:
    case GL_OPERAND1_ALPHA:
    case GL_OPERAND2_ALPHA:
    case GL_COORD_REPLACE_OES:
        return true;
    default:
        return false;
    }
}

float ParameterFromFixed(GLenum name, GLfixed value)
{
    return IsEnumParameter(name) ? static_cast<float>(value) : FromFixed(value);
}

// How many values a lighting, material, light model, fog or point parameter has (ES 1.1 tables 6.10 to 6.12).
int ParameterCount(GLenum name)
{
    switch (name) {
    case GL_AMBIENT:
    case GL_DIFFUSE:
    case GL_SPECULAR:
    case GL_POSITION:
    case GL_EMISSION:
    case GL_AMBIENT_AND_DIFFUSE:
    case GL_LIGHT_MODEL_AMBIENT:
    case GL_FOG_COLOR:
        return 4;
    case GL_SPOT_DIRECTION:
    case GL_POINT_DISTANCE_ATTENUATION:
        return 3;
    default:
        return 1;
    }
}

// The parameter values of name as floats (four at most).
std::array<GLfloat, 4> ParametersFromFixed(GLenum name, const GLfixed *values)
{
    std::array<GLfloat, 4> converted = {0.0f, 0.0f, 0.0f, 0.0f};
    for (int index = 0; index < ParameterCount(name); index++)
        converted[static_cast<size_t>(index)] = ParameterFromFixed(name, values[index]);
    return converted;
}

void ParametersToFixed(GLenum name, const GLfloat *converted, GLfixed *values)
{
    for (int index = 0; index < ParameterCount(name); index++)
        values[index] = IsEnumParameter(name) ? static_cast<GLfixed>(converted[index]) : ToFixed(converted[index]);
}

// Draws the frame rate (counted over half a second) at the top left of the frame.
void DrawFrameRate()
{
    framesCounted++;
    Clock::time_point now = Clock::now();
    float elapsed = std::chrono::duration<float>(now - countStart).count();
    if (elapsed >= 0.5f) {
        framesPerSecond = static_cast<float>(framesCounted) / elapsed;
        framesCounted = 0;
        countStart = now;
    }
    if (framesPerSecond <= 0.0f)
        return;
    gpu::ClearOverlay();
    gpu::PrintOverlay("FPS: %.02f (%.02f ms)", static_cast<double>(framesPerSecond), static_cast<double>(1000.0f / framesPerSecond));
    gpu::DrawOverlay();
    // The overlay draws with its own methods: the context sends its state again.
    gpu::InvalidateState();
}

}  // namespace

// --- The ES context (glContextInit and friends)

// Makes a context for the GPU's framebuffers at the video mode and makes it current; the window size is the video
// mode's.
extern "C" void glContextInit(GLint windowWidth, GLint windowHeight)
{
    static_cast<void>(windowWidth);
    static_cast<void>(windowHeight);
    if (GetCurrentContext() != nullptr)
        return;
    ContextResult result = ContextResult::SUCCESS;
    Context *context = CreateContext(ContextAttributes{}, &result);
    if (context == nullptr || !MakeCurrent(context)) {
        debug::output::Print("OpenGL ES: no context: %s\n", DescribeContextResult(result));
        return;
    }
    countStart = Clock::now();
}

extern "C" void glFlipNV2A()
{
    if (showFrameRate)
        DrawFrameRate();
    SwapBuffers();
}

extern "C" void glSwapInterval(int interval)
{
    static_cast<void>(SetSwapInterval(interval));
}

extern "C" void glShowFPSNV2A(GLboolean enable)
{
    showFrameRate = enable != GL_FALSE;
    framesCounted = 0;
    framesPerSecond = 0.0f;
    countStart = Clock::now();
    if (!showFrameRate)
        gpu::ClearOverlay();
}

// --- Single-precision transforms

extern "C" void APIENTRY glFrustumf(GLfloat left, GLfloat right, GLfloat bottom, GLfloat top, GLfloat zNear, GLfloat zFar)
{
    glFrustum(left, right, bottom, top, zNear, zFar);
}

extern "C" void APIENTRY glOrthof(GLfloat left, GLfloat right, GLfloat bottom, GLfloat top, GLfloat zNear, GLfloat zFar)
{
    glOrtho(left, right, bottom, top, zNear, zFar);
}

// --- Fixed point

extern "C" void APIENTRY glClearColorx(GLfixed red, GLfixed green, GLfixed blue, GLfixed alpha)
{
    glClearColor(FromFixed(red), FromFixed(green), FromFixed(blue), FromFixed(alpha));
}

extern "C" void APIENTRY glClearDepthx(GLfixed depth)
{
    glClearDepthf(FromFixed(depth));
}

extern "C" void APIENTRY glColor4x(GLfixed red, GLfixed green, GLfixed blue, GLfixed alpha)
{
    glColor4f(FromFixed(red), FromFixed(green), FromFixed(blue), FromFixed(alpha));
}

extern "C" void APIENTRY glDepthRangex(GLfixed zNear, GLfixed zFar)
{
    glDepthRangef(FromFixed(zNear), FromFixed(zFar));
}

extern "C" void APIENTRY glFrustumx(GLfixed left, GLfixed right, GLfixed bottom, GLfixed top, GLfixed zNear, GLfixed zFar)
{
    glFrustum(FromFixed(left), FromFixed(right), FromFixed(bottom), FromFixed(top), FromFixed(zNear), FromFixed(zFar));
}

extern "C" void APIENTRY glOrthox(GLfixed left, GLfixed right, GLfixed bottom, GLfixed top, GLfixed zNear, GLfixed zFar)
{
    glOrtho(FromFixed(left), FromFixed(right), FromFixed(bottom), FromFixed(top), FromFixed(zNear), FromFixed(zFar));
}

extern "C" void APIENTRY glLoadMatrixx(const GLfixed *matrix)
{
    std::array<GLfloat, 16> values;
    for (size_t index = 0; index < values.size(); index++)
        values[index] = FromFixed(matrix[index]);
    glLoadMatrixf(values.data());
}

extern "C" void APIENTRY glMultMatrixx(const GLfixed *matrix)
{
    std::array<GLfloat, 16> values;
    for (size_t index = 0; index < values.size(); index++)
        values[index] = FromFixed(matrix[index]);
    glMultMatrixf(values.data());
}

extern "C" void APIENTRY glMultiTexCoord4x(GLenum target, GLfixed s, GLfixed t, GLfixed r, GLfixed q)
{
    glMultiTexCoord4f(target, FromFixed(s), FromFixed(t), FromFixed(r), FromFixed(q));
}

extern "C" void APIENTRY glNormal3x(GLfixed x, GLfixed y, GLfixed z)
{
    glNormal3f(FromFixed(x), FromFixed(y), FromFixed(z));
}

extern "C" void APIENTRY glRotatex(GLfixed angle, GLfixed x, GLfixed y, GLfixed z)
{
    glRotatef(FromFixed(angle), FromFixed(x), FromFixed(y), FromFixed(z));
}

extern "C" void APIENTRY glScalex(GLfixed x, GLfixed y, GLfixed z)
{
    glScalef(FromFixed(x), FromFixed(y), FromFixed(z));
}

extern "C" void APIENTRY glTranslatex(GLfixed x, GLfixed y, GLfixed z)
{
    glTranslatef(FromFixed(x), FromFixed(y), FromFixed(z));
}

extern "C" void APIENTRY glTexEnvx(GLenum target, GLenum name, GLfixed value)
{
    glTexEnvf(target, name, ParameterFromFixed(name, value));
}

extern "C" void APIENTRY glTexEnvxv(GLenum target, GLenum name, const GLfixed *values)
{
    std::array<GLfloat, 4> converted = {ParameterFromFixed(name, values[0]), 0.0f, 0.0f, 0.0f};
    if (name == GL_TEXTURE_ENV_COLOR) {
        for (size_t index = 0; index < converted.size(); index++)
            converted[index] = FromFixed(values[index]);
    }
    glTexEnvfv(target, name, converted.data());
}

extern "C" void APIENTRY glTexParameterx(GLenum target, GLenum name, GLfixed value)
{
    glTexParameterf(target, name, ParameterFromFixed(name, value));
}

extern "C" void APIENTRY glTexParameterxv(GLenum target, GLenum name, const GLfixed *values)
{
    glTexParameterf(target, name, ParameterFromFixed(name, values[0]));
}

extern "C" void APIENTRY glGetTexEnvxv(GLenum target, GLenum name, GLfixed *values)
{
    GLfloat converted[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    glGetTexEnvfv(target, name, converted);
    int count = name == GL_TEXTURE_ENV_COLOR ? 4 : 1;
    for (int index = 0; index < count; index++)
        values[index] = IsEnumParameter(name) ? static_cast<GLfixed>(converted[index]) : ToFixed(converted[index]);
}

extern "C" void APIENTRY glGetTexParameterxv(GLenum target, GLenum name, GLfixed *values)
{
    GLfloat converted[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    glGetTexParameterfv(target, name, converted);
    values[0] = IsEnumParameter(name) ? static_cast<GLfixed>(converted[0]) : ToFixed(converted[0]);
}

// --- Fixed point: lighting, materials, fog, points, lines, polygons, clip planes and the alpha test

extern "C" void APIENTRY glLightx(GLenum light, GLenum name, GLfixed value)
{
    glLightf(light, name, ParameterFromFixed(name, value));
}

extern "C" void APIENTRY glLightxv(GLenum light, GLenum name, const GLfixed *values)
{
    std::array<GLfloat, 4> converted = ParametersFromFixed(name, values);
    glLightfv(light, name, converted.data());
}

extern "C" void APIENTRY glGetLightxv(GLenum light, GLenum name, GLfixed *values)
{
    GLfloat converted[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    glGetLightfv(light, name, converted);
    ParametersToFixed(name, converted, values);
}

extern "C" void APIENTRY glMaterialx(GLenum face, GLenum name, GLfixed value)
{
    glMaterialf(face, name, ParameterFromFixed(name, value));
}

extern "C" void APIENTRY glMaterialxv(GLenum face, GLenum name, const GLfixed *values)
{
    std::array<GLfloat, 4> converted = ParametersFromFixed(name, values);
    glMaterialfv(face, name, converted.data());
}

extern "C" void APIENTRY glGetMaterialxv(GLenum face, GLenum name, GLfixed *values)
{
    GLfloat converted[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    glGetMaterialfv(face, name, converted);
    ParametersToFixed(name, converted, values);
}

extern "C" void APIENTRY glLightModelx(GLenum name, GLfixed value)
{
    glLightModelf(name, ParameterFromFixed(name, value));
}

extern "C" void APIENTRY glLightModelxv(GLenum name, const GLfixed *values)
{
    std::array<GLfloat, 4> converted = ParametersFromFixed(name, values);
    glLightModelfv(name, converted.data());
}

extern "C" void APIENTRY glFogx(GLenum name, GLfixed value)
{
    glFogf(name, ParameterFromFixed(name, value));
}

extern "C" void APIENTRY glFogxv(GLenum name, const GLfixed *values)
{
    std::array<GLfloat, 4> converted = ParametersFromFixed(name, values);
    glFogfv(name, converted.data());
}

extern "C" void APIENTRY glPointSizex(GLfixed size)
{
    glPointSize(FromFixed(size));
}

extern "C" void APIENTRY glPointParameterx(GLenum name, GLfixed value)
{
    glPointParameterf(name, FromFixed(value));
}

extern "C" void APIENTRY glPointParameterxv(GLenum name, const GLfixed *values)
{
    std::array<GLfloat, 4> converted = ParametersFromFixed(name, values);
    glPointParameterfv(name, converted.data());
}

extern "C" void APIENTRY glLineWidthx(GLfixed width)
{
    glLineWidth(FromFixed(width));
}

extern "C" void APIENTRY glPolygonOffsetx(GLfixed factor, GLfixed units)
{
    glPolygonOffset(FromFixed(factor), FromFixed(units));
}

extern "C" void APIENTRY glAlphaFuncx(GLenum function, GLfixed reference)
{
    glAlphaFunc(function, FromFixed(reference));
}

extern "C" void APIENTRY glClipPlanef(GLenum plane, const GLfloat *equation)
{
    const GLdouble converted[4] = {equation[0], equation[1], equation[2], equation[3]};
    glClipPlane(plane, converted);
}

extern "C" void APIENTRY glClipPlanex(GLenum plane, const GLfixed *equation)
{
    const GLdouble converted[4] = {FromFixed(equation[0]), FromFixed(equation[1]), FromFixed(equation[2]), FromFixed(equation[3])};
    glClipPlane(plane, converted);
}

extern "C" void APIENTRY glGetClipPlanef(GLenum plane, GLfloat *equation)
{
    GLdouble converted[4] = {0.0, 0.0, 0.0, 0.0};
    glGetClipPlane(plane, converted);
    for (int index = 0; index < 4; index++)
        equation[index] = static_cast<GLfloat>(converted[index]);
}

extern "C" void APIENTRY glGetClipPlanex(GLenum plane, GLfixed *equation)
{
    GLdouble converted[4] = {0.0, 0.0, 0.0, 0.0};
    glGetClipPlane(plane, converted);
    for (int index = 0; index < 4; index++)
        equation[index] = ToFixed(static_cast<float>(converted[index]));
}

// glGet as fixed point: through glGetFloatv, whose largest answer is the 16 floats of a matrix.
extern "C" void APIENTRY glGetFixedv(GLenum name, GLfixed *values)
{
    GLfloat converted[16];
    for (GLfloat &value : converted)
        value = -1.0e30f;
    glGetFloatv(name, converted);
    for (int index = 0; index < 16 && converted[index] != -1.0e30f; index++)
        values[index] = ToFixed(converted[index]);
}

}  // namespace xodk::graphics::gl
