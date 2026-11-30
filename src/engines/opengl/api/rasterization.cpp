// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Polygons (GL 1.5 §3.5) and the shade model (§2.14.7): which faces are culled, which winding is the front, flat or
// smooth colours.

#include "engines/opengl/api/api.h"

#include "engines/opengl/state/display_lists.h"

namespace xodk::graphics::gl {

extern "C" void APIENTRY glCullFace(GLenum mode)
{
    if (RecordInList([=] { glCullFace(mode); }))
        return;
    Context *context = CurrentContext();
    if (context == nullptr)
        return;
    if (IsInsideBeginEnd(*context))
        return;
    if (mode != GL_FRONT && mode != GL_BACK && mode != GL_FRONT_AND_BACK) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    context->state.polygon.cullFaceMode = mode;
    context->MarkDirty(Dirty::RASTER);
}

extern "C" void APIENTRY glFrontFace(GLenum mode)
{
    if (RecordInList([=] { glFrontFace(mode); }))
        return;
    Context *context = CurrentContext();
    if (context == nullptr)
        return;
    if (IsInsideBeginEnd(*context))
        return;
    if (mode != GL_CW && mode != GL_CCW) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    context->state.polygon.frontFace = mode;
    context->MarkDirty(Dirty::RASTER);
}

extern "C" void APIENTRY glShadeModel(GLenum mode)
{
    if (RecordInList([=] { glShadeModel(mode); }))
        return;
    Context *context = CurrentContext();
    if (context == nullptr)
        return;
    if (IsInsideBeginEnd(*context))
        return;
    if (mode != GL_FLAT && mode != GL_SMOOTH) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    context->state.polygon.shadeModel = mode;
    context->MarkDirty(Dirty::RASTER);
}

}  // namespace xodk::graphics::gl
