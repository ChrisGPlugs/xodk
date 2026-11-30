// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The fragment operations (GL 1.5 §4.1): the alpha test, the stencil test with both faces (EXT_stencil_two_side's
// glActiveStencilFaceEXT and GL 2.0's separate functions), blending (functions, separate functions, equations,
// constant colour; EXT_blend_color, EXT_blend_minmax, EXT_blend_subtract, EXT_blend_func_separate) and the logic
// operation. The NV2A has one stencil state and one pair of blend factors: the draws that need two take two passes
// (emit/fixed_function.cpp, PlanDraw).

#include "engines/opengl/api/api.h"

#include <algorithm>

namespace xodk::graphics::gl {

namespace {

Context *ContextForCommand()
{
    Context *context = CurrentContext();
    if (context == nullptr || IsInsideBeginEnd(*context))
        return nullptr;
    return context;
}

bool IsCompareFunction(GLenum function)
{
    return function >= GL_NEVER && function <= GL_ALWAYS;
}

bool IsStencilOperation(GLenum operation)
{
    return operation == GL_KEEP || operation == GL_ZERO || operation == GL_REPLACE || operation == GL_INCR || operation == GL_DECR
           || operation == GL_INVERT || operation == GL_INCR_WRAP || operation == GL_DECR_WRAP;
}

// Every factor, GL_SRC_ALPHA_SATURATE included, is a source and a destination factor (GL 1.4).
bool IsBlendFactor(GLenum factor)
{
    switch (factor) {
    case GL_ZERO:
    case GL_ONE:
    case GL_SRC_COLOR:
    case GL_ONE_MINUS_SRC_COLOR:
    case GL_DST_COLOR:
    case GL_ONE_MINUS_DST_COLOR:
    case GL_SRC_ALPHA:
    case GL_ONE_MINUS_SRC_ALPHA:
    case GL_DST_ALPHA:
    case GL_ONE_MINUS_DST_ALPHA:
    case GL_CONSTANT_COLOR:
    case GL_ONE_MINUS_CONSTANT_COLOR:
    case GL_CONSTANT_ALPHA:
    case GL_ONE_MINUS_CONSTANT_ALPHA:
    case GL_SRC_ALPHA_SATURATE:
        return true;
    default:
        return false;
    }
}

bool IsBlendEquation(GLenum equation)
{
    return equation == GL_FUNC_ADD || equation == GL_FUNC_SUBTRACT || equation == GL_FUNC_REVERSE_SUBTRACT || equation == GL_MIN || equation == GL_MAX;
}

// The stencil slots a command for face sets (bit n: slot n): GL_FRONT, GL_BACK, GL_FRONT_AND_BACK, or 0 for the faces
// glStencilFunc, glStencilOp and glStencilMask set (StencilSlot); 0 for another value.
uint32_t StencilSlots(const Context &context, GLenum face)
{
    switch (face) {
    case 0:
        if (context.state.fixedFunction.stencil.activeFace == GL_BACK)
            return 1u << STENCIL_TWO_SIDE_BACK;
        return (1u << STENCIL_FRONT) | (1u << STENCIL_BACK);
    case GL_FRONT:
        return 1u << STENCIL_FRONT;
    case GL_BACK:
        return 1u << STENCIL_BACK;
    case GL_FRONT_AND_BACK:
        return (1u << STENCIL_FRONT) | (1u << STENCIL_BACK);
    default:
        return 0;
    }
}

// Runs change on the stencil faces the command for face sets; GL_INVALID_ENUM for another face or when valid is false.
template <typename Change>
void ChangeStencilFaces(GLenum face, bool valid, Change change)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    uint32_t slots = StencilSlots(*context, face);
    if (slots == 0 || !valid) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    StencilFaceState &stencil = context->state.fixedFunction.stencil;
    for (int slot = 0; slot < 3; slot++) {
        if ((slots & (1u << slot)) != 0)
            change(stencil.faces[slot]);
    }
    context->state.stencil.writeMask = stencil.faces[STENCIL_FRONT].writeMask;
    context->MarkDirty(Dirty::STENCIL);
}

void StencilFunction(GLenum face, GLenum function, GLint reference, GLuint mask)
{
    ChangeStencilFaces(face, IsCompareFunction(function), [=](StencilFace &target) {
        target.function = function;
        target.reference = reference;
        target.valueMask = mask;
    });
}

void StencilOperation(GLenum face, GLenum fail, GLenum depthFail, GLenum depthPass)
{
    bool valid = IsStencilOperation(fail) && IsStencilOperation(depthFail) && IsStencilOperation(depthPass);
    ChangeStencilFaces(face, valid, [=](StencilFace &target) {
        target.fail = fail;
        target.depthFail = depthFail;
        target.depthPass = depthPass;
    });
}

void StencilMask(GLenum face, GLuint mask)
{
    ChangeStencilFaces(face, true, [=](StencilFace &target) {
        target.writeMask = mask;
    });
}

void BlendFunctions(GLenum sourceRgb, GLenum destinationRgb, GLenum sourceAlpha, GLenum destinationAlpha)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    if (!IsBlendFactor(sourceRgb) || !IsBlendFactor(destinationRgb) || !IsBlendFactor(sourceAlpha) || !IsBlendFactor(destinationAlpha)) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    BlendState &blend = context->state.fixedFunction.blend;
    blend.sourceRgb = sourceRgb;
    blend.destinationRgb = destinationRgb;
    blend.sourceAlpha = sourceAlpha;
    blend.destinationAlpha = destinationAlpha;
    context->MarkDirty(Dirty::BLEND);
}

void BlendEquations(GLenum rgb, GLenum alpha)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    if (!IsBlendEquation(rgb) || !IsBlendEquation(alpha)) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    context->state.fixedFunction.blend.equationRgb = rgb;
    context->state.fixedFunction.blend.equationAlpha = alpha;
    context->MarkDirty(Dirty::BLEND);
}

}  // namespace

// --- The alpha test

extern "C" void APIENTRY glAlphaFunc(GLenum function, GLclampf reference)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    if (!IsCompareFunction(function)) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    AlphaTestState &alpha = context->state.fixedFunction.alphaTest;
    alpha.function = function;
    alpha.reference = std::clamp(reference, 0.0f, 1.0f);
    context->MarkDirty(Dirty::ALPHA_TEST);
}

// --- The stencil test

extern "C" void APIENTRY glStencilFunc(GLenum function, GLint reference, GLuint mask)
{
    StencilFunction(0, function, reference, mask);
}

extern "C" void APIENTRY glStencilFuncSeparate(GLenum face, GLenum function, GLint reference, GLuint mask)
{
    StencilFunction(face, function, reference, mask);
}

extern "C" void APIENTRY glStencilOp(GLenum fail, GLenum depthFail, GLenum depthPass)
{
    StencilOperation(0, fail, depthFail, depthPass);
}

extern "C" void APIENTRY glStencilOpSeparate(GLenum face, GLenum fail, GLenum depthFail, GLenum depthPass)
{
    StencilOperation(face, fail, depthFail, depthPass);
}

extern "C" void APIENTRY glStencilMask(GLuint mask)
{
    StencilMask(0, mask);
}

extern "C" void APIENTRY glStencilMaskSeparate(GLenum face, GLuint mask)
{
    StencilMask(face, mask);
}

extern "C" void APIENTRY glActiveStencilFaceEXT(GLenum face)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    if (face != GL_FRONT && face != GL_BACK) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    context->state.fixedFunction.stencil.activeFace = face;
}

// --- Blending

extern "C" void APIENTRY glBlendFunc(GLenum source, GLenum destination)
{
    BlendFunctions(source, destination, source, destination);
}

extern "C" void APIENTRY glBlendFuncSeparate(GLenum sourceRgb, GLenum destinationRgb, GLenum sourceAlpha, GLenum destinationAlpha)
{
    BlendFunctions(sourceRgb, destinationRgb, sourceAlpha, destinationAlpha);
}

extern "C" void APIENTRY glBlendFuncSeparateEXT(GLenum sourceRgb, GLenum destinationRgb, GLenum sourceAlpha, GLenum destinationAlpha)
{
    BlendFunctions(sourceRgb, destinationRgb, sourceAlpha, destinationAlpha);
}

extern "C" void APIENTRY glBlendEquation(GLenum mode)
{
    BlendEquations(mode, mode);
}

extern "C" void APIENTRY glBlendEquationEXT(GLenum mode)
{
    BlendEquations(mode, mode);
}

extern "C" void APIENTRY glBlendEquationSeparate(GLenum rgb, GLenum alpha)
{
    BlendEquations(rgb, alpha);
}

extern "C" void APIENTRY glBlendEquationSeparateEXT(GLenum rgb, GLenum alpha)
{
    BlendEquations(rgb, alpha);
}

extern "C" void APIENTRY glBlendColor(GLclampf red, GLclampf green, GLclampf blue, GLclampf alpha)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    GLfloat *color = context->state.fixedFunction.blend.color;
    color[0] = std::clamp(red, 0.0f, 1.0f);
    color[1] = std::clamp(green, 0.0f, 1.0f);
    color[2] = std::clamp(blue, 0.0f, 1.0f);
    color[3] = std::clamp(alpha, 0.0f, 1.0f);
    context->MarkDirty(Dirty::BLEND);
}

extern "C" void APIENTRY glBlendColorEXT(GLclampf red, GLclampf green, GLclampf blue, GLclampf alpha)
{
    glBlendColor(red, green, blue, alpha);
}

// --- The logic operation

extern "C" void APIENTRY glLogicOp(GLenum operation)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    if (operation < GL_CLEAR || operation > GL_SET) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    context->state.fixedFunction.logicOperation.operation = operation;
    context->MarkDirty(Dirty::LOGIC_OPERATION);
}

}  // namespace xodk::graphics::gl
