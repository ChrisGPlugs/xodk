// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The framebuffer and the fragment operations (GL 1.5 §4.1, §4.2): glClear and its clear values, the
// scissor box, the depth test's function, the write masks; glFlush and glFinish (§5.5).

#include "engines/opengl/api/api.h"

#include "engines/opengl/emit/emitter.h"
#include "engines/opengl/state/display_lists.h"
#include <algorithm>

namespace xodk::graphics::gl {

namespace {

constexpr GLbitfield CLEAR_BITS = GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT | GL_ACCUM_BUFFER_BIT;

bool IsCompareFunction(GLenum function)
{
    return function >= GL_NEVER && function <= GL_ALWAYS;
}

// The context for a command outside glBegin/glEnd, or null.
Context *ContextForCommand()
{
    Context *context = CurrentContext();
    if (context == nullptr || IsInsideBeginEnd(*context))
        return nullptr;
    return context;
}

void SetClearDepth(GLfloat depth)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    context->state.depth.clearValue = std::clamp(depth, 0.0f, 1.0f);
}

}  // namespace

// The accumulation buffer's bit is taken; the framebuffer has none to clear.
extern "C" void APIENTRY glClear(GLbitfield mask)
{
    GuardAllocations([&] {
        if (RecordInList([=] { glClear(mask); }))
            return;
        Context *context = ContextForCommand();
        if (context == nullptr)
            return;
        if ((mask & ~CLEAR_BITS) != 0) {
            RecordError(*context, GL_INVALID_VALUE);
            return;
        }
        Clear(*context, mask);
    });
}

extern "C" void APIENTRY glClearColor(GLclampf red, GLclampf green, GLclampf blue, GLclampf alpha)
{
    if (RecordInList([=] { glClearColor(red, green, blue, alpha); }))
        return;
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    GLfloat *color = context->state.color.clearColor;
    color[0] = std::clamp(red, 0.0f, 1.0f);
    color[1] = std::clamp(green, 0.0f, 1.0f);
    color[2] = std::clamp(blue, 0.0f, 1.0f);
    color[3] = std::clamp(alpha, 0.0f, 1.0f);
}

extern "C" void APIENTRY glClearDepth(GLclampd depth)
{
    if (RecordInList([=] { glClearDepth(depth); }))
        return;
    SetClearDepth(static_cast<GLfloat>(depth));
}

extern "C" void APIENTRY glClearDepthf(GLfloat depth)
{
    if (RecordInList([=] { glClearDepthf(depth); }))
        return;
    SetClearDepth(depth);
}

extern "C" void APIENTRY glClearStencil(GLint stencil)
{
    if (RecordInList([=] { glClearStencil(stencil); }))
        return;
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    context->state.stencil.clearValue = stencil;
}

extern "C" void APIENTRY glScissor(GLint x, GLint y, GLsizei width, GLsizei height)
{
    if (RecordInList([=] { glScissor(x, y, width, height); }))
        return;
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    if (width < 0 || height < 0) {
        RecordError(*context, GL_INVALID_VALUE);
        return;
    }
    GLint *box = context->state.scissor.box;
    box[0] = x;
    box[1] = y;
    box[2] = width;
    box[3] = height;
    context->MarkDirty(Dirty::SCISSOR);
}

extern "C" void APIENTRY glDepthFunc(GLenum function)
{
    if (RecordInList([=] { glDepthFunc(function); }))
        return;
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    if (!IsCompareFunction(function)) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    context->state.depth.function = function;
    context->MarkDirty(Dirty::DEPTH);
}

extern "C" void APIENTRY glDepthMask(GLboolean flag)
{
    if (RecordInList([=] { glDepthMask(flag); }))
        return;
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    context->state.depth.writeMask = flag != GL_FALSE;
    context->MarkDirty(Dirty::DEPTH);
}

extern "C" void APIENTRY glColorMask(GLboolean red, GLboolean green, GLboolean blue, GLboolean alpha)
{
    if (RecordInList([=] { glColorMask(red, green, blue, alpha); }))
        return;
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    bool *mask = context->state.color.colorMask;
    mask[0] = red != GL_FALSE;
    mask[1] = green != GL_FALSE;
    mask[2] = blue != GL_FALSE;
    mask[3] = alpha != GL_FALSE;
    context->MarkDirty(Dirty::COLOR_MASK);
}

// Every draw and clear has handed its block to the GPU already.
extern "C" void APIENTRY glFlush()
{
    static_cast<void>(ContextForCommand());
}

extern "C" void APIENTRY glFinish()
{
    if (ContextForCommand() != nullptr)
        gpu::WaitForIdle();
}

}  // namespace xodk::graphics::gl
