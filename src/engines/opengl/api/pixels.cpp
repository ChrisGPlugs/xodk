// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// glReadPixels (GL 1.5 §4.3.2) from the read surface (the window's colour buffer or a framebuffer object's), once the GPU
// has drawn everything before it, packed as the pack state says (GL_RGBA, GL_BGRA, GL_RGB, GL_BGR, single channels,
// GL_LUMINANCE and GL_LUMINANCE_ALPHA, in bytes or floats). Not compiled into display lists.

#include "engines/opengl/api/api.h"

#include "engines/opengl/framebuffer/framebuffers.h"

namespace xodk::graphics::gl {

extern "C" void APIENTRY glReadPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void *pixels)
{
    GuardAllocations([&] {
        Context *context = CurrentContext();
        if (context == nullptr || IsInsideBeginEnd(*context))
            return;
        if (width < 0 || height < 0) {
            RecordError(*context, GL_INVALID_VALUE);
            return;
        }
        if (!IsValidPixelFormat(format, type) || format == GL_COLOR_INDEX) {
            RecordError(*context, GL_INVALID_ENUM);
            return;
        }
        if (pixels == nullptr || width == 0 || height == 0)
            return;
        std::vector<uint8_t> rgba;
        if (!ReadFramebuffer(*context, x, y, width, height, rgba))
            return;
        PixelLayout layout = LayoutOf(context->state.pixelStore.pack, pixels, width, height, format, type);
        auto *destination = const_cast<uint8_t *>(layout.pixels);
        for (GLsizei row = 0; row < height; row++) {
            const uint8_t *from = rgba.data() + static_cast<size_t>(row) * static_cast<size_t>(width) * 4;
            if (!PackRow(from, static_cast<uint32_t>(width), format, type, destination + static_cast<size_t>(row) * layout.rowBytes)) {
                RecordError(*context, GL_INVALID_OPERATION);
                return;
            }
        }
    });
}

}  // namespace xodk::graphics::gl
