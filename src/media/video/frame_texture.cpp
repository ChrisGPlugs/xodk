// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// A decoded picture drawn into a title's OpenGL texture (DrawFrameToTexture, <xodk/media/video.hpp>), with the same
// conversion DrawFrame uses (picture_renderer.cpp), through the OpenGL engine's DrawIntoTexture
// (engines/opengl/framebuffer/framebuffers.h). It is a file of its own, its C function with it, so that only a title
// calling it links OpenGL; media's other C functions are in c_api.cpp.

#include <xodk/media/video.h>
#include <xodk/media/video.hpp>

#include "engines/opengl/framebuffer/framebuffers.h"
#include "media/video/picture_renderer.h"

namespace xodk::media::video {

bool DrawFrameToTexture(Video &video, const Frame &frame, unsigned int texture)
{
    PictureRenderer &renderer = GetRenderer(video);
    if (!renderer.Upload(frame, -1))
        return false;
    const PictureArea source{0.0f, 0.0f, static_cast<float>(frame.width), static_cast<float>(frame.height)};
    return graphics::gl::DrawIntoTexture(texture, [&renderer, &source](uint32_t width, uint32_t height) {
        renderer.Draw(source, Rectangle{0, 0, static_cast<int>(width), static_cast<int>(height)}, width, height);
    });
}

}  // namespace xodk::media::video

// The C API's forward (c_api.cpp checks the structures' layouts).
extern "C" bool xodk_media_draw_frame_to_texture(xodk_media_video *video, const xodk_media_frame *frame, unsigned int texture)
{
    return xodk::media::video::DrawFrameToTexture(*reinterpret_cast<xodk::media::video::Video *>(video),
                                                  *reinterpret_cast<const xodk::media::video::Frame *>(frame), texture);
}
