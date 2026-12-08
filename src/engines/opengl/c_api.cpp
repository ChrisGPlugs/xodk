// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of OpenGL contexts (<xodk/graphics/gl.h>): each function is one call into its C++ twin
// (docs/cpp_style.md §8). The C structures carry the C++ ones' layouts, checked here.

#include "engines/opengl/texture/textures.h"

#include <cstddef>
#include <xodk/graphics/gl.h>
#include <xodk/graphics/gl.hpp>

using namespace xodk::graphics;

static_assert(sizeof(xodk_gl_context_attributes) == sizeof(gl::ContextAttributes));
static_assert(offsetof(xodk_gl_context_attributes, depth_bits) == offsetof(gl::ContextAttributes, depthBits));
static_assert(offsetof(xodk_gl_context_attributes, framebuffer_count) == offsetof(gl::ContextAttributes, framebufferCount));
static_assert(offsetof(xodk_gl_context_attributes, samples) == offsetof(gl::ContextAttributes, samples));
static_assert(offsetof(xodk_gl_context_attributes, staging_bytes) == offsetof(gl::ContextAttributes, stagingBytes));
static_assert(XODK_GL_CONTEXT_OUT_OF_MEMORY == static_cast<int>(gl::ContextResult::OUT_OF_MEMORY));

namespace {

gl::ContextAttributes ToAttributes(const xodk_gl_context_attributes &attributes)
{
    return gl::ContextAttributes{attributes.red_bits,   attributes.green_bits,   attributes.blue_bits,        attributes.alpha_bits,
                                 attributes.depth_bits, attributes.stencil_bits, attributes.framebuffer_count, attributes.samples,
                                 attributes.staging_bytes};
}

xodk_gl_context_attributes FromAttributes(const gl::ContextAttributes &attributes)
{
    return xodk_gl_context_attributes{attributes.redBits,   attributes.greenBits,   attributes.blueBits,        attributes.alphaBits,
                                      attributes.depthBits, attributes.stencilBits, attributes.framebufferCount, attributes.samples,
                                      attributes.stagingBytes};
}

}  // namespace

extern "C" xodk_gl_context_attributes xodk_gl_default_context_attributes(void)
{
    return FromAttributes(gl::ContextAttributes{});
}

extern "C" const char *xodk_gl_describe_context_result(xodk_gl_context_result result)
{
    return gl::DescribeContextResult(static_cast<gl::ContextResult>(result));
}

extern "C" xodk_gl_context *xodk_gl_create_context(const xodk_gl_context_attributes *attributes, xodk_gl_context_result *result)
{
    gl::ContextResult outcome = gl::ContextResult::SUCCESS;
    gl::Context *context = gl::CreateContext(attributes != nullptr ? ToAttributes(*attributes) : gl::ContextAttributes{}, &outcome);
    if (result != nullptr)
        *result = static_cast<xodk_gl_context_result>(outcome);
    return reinterpret_cast<xodk_gl_context *>(context);
}

extern "C" void xodk_gl_destroy_context(xodk_gl_context *context)
{
    gl::DestroyContext(reinterpret_cast<gl::Context *>(context));
}

extern "C" bool xodk_gl_make_current(xodk_gl_context *context)
{
    return gl::MakeCurrent(reinterpret_cast<gl::Context *>(context));
}

extern "C" xodk_gl_context *xodk_gl_get_current_context(void)
{
    return reinterpret_cast<xodk_gl_context *>(gl::GetCurrentContext());
}

extern "C" xodk_gl_context_attributes xodk_gl_get_attributes(const xodk_gl_context *context)
{
    return FromAttributes(gl::GetAttributes(reinterpret_cast<const gl::Context *>(context)));
}

extern "C" void xodk_gl_swap_buffers(void)
{
    gl::SwapBuffers();
}

extern "C" bool xodk_gl_set_swap_interval(int interval)
{
    return gl::SetSwapInterval(interval);
}

extern "C" int xodk_gl_get_swap_interval(void)
{
    return gl::GetSwapInterval();
}

extern "C" bool xodk_gl_set_depth_culling_enabled(bool enabled)
{
    return gl::SetDepthCullingEnabled(enabled);
}

extern "C" bool xodk_gl_upload_compressed_image(const xodk_compressed_image *image)
{
    return gl::UploadCompressedImage(image::CompressedImageView{image->width, image->height, static_cast<image::CompressedFormat>(image->format),
                                                                image->premultiplied_alpha, image->face_count, image->level_count, image->blocks,
                                                                image->bytes});
}

extern "C" xodk_gl_procedure xodk_gl_get_proc_address(const char *name)
{
    return gl::GetProcAddress(name);
}
