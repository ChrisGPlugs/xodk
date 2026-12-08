// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The passes' targets and queries (passes.hpp), as sdk/samples/graphics_opengl/gl_shadow makes its shadow map.

#include "passes.hpp"

#include <GL/glext.h>
#include <cstdio>

namespace neon_alley {

namespace {

bool IsComplete(const char *what)
{
    GLenum status = glCheckFramebufferStatusEXT(GL_FRAMEBUFFER_EXT);
    if (status == GL_FRAMEBUFFER_COMPLETE_EXT)
        return true;
    std::printf("neon_alley: the %s's framebuffer object is not complete (0x%04X)\n", what, status);
    return false;
}

// A 24-bit depth texture that compares (GL_LEQUAL: 1 where the light reaches), drawn into by a depth-only framebuffer
// object.
bool CreateShadowMap(ShadowMap &map, int size, const char *what)
{
    map = {};
    map.size = size;
    glGenTextures(1, &map.texture);
    glBindTexture(GL_TEXTURE_2D, map.texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_R_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glTexParameteri(GL_TEXTURE_2D, GL_DEPTH_TEXTURE_MODE, GL_LUMINANCE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, size, size, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glGenFramebuffersEXT(1, &map.framebuffer);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, map.framebuffer);
    glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_TEXTURE_2D, map.texture, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    bool complete = IsComplete(what);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
    return complete;
}

bool CreateReflection(Passes &passes)
{
    glGenTextures(1, &passes.reflectionTexture);
    glBindTexture(GL_TEXTURE_2D, passes.reflectionTexture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    // BGRA, the GPU's own order: given as RGBA, the first draw into it would convert it on the CPU.
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, REFLECTION_WIDTH, REFLECTION_HEIGHT, 0, GL_BGRA, GL_UNSIGNED_BYTE, nullptr);
    glGenRenderbuffersEXT(1, &passes.reflectionDepth);
    glBindRenderbufferEXT(GL_RENDERBUFFER_EXT, passes.reflectionDepth);
    glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, GL_DEPTH24_STENCIL8_EXT, REFLECTION_WIDTH, REFLECTION_HEIGHT);
    glGenFramebuffersEXT(1, &passes.reflectionFramebuffer);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, passes.reflectionFramebuffer);
    glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_2D, passes.reflectionTexture, 0);
    glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_RENDERBUFFER_EXT, passes.reflectionDepth);
    glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_STENCIL_ATTACHMENT_EXT, GL_RENDERBUFFER_EXT, passes.reflectionDepth);
    bool complete = IsComplete("reflection");
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
    return complete;
}

void DestroyShadowMap(ShadowMap &map)
{
    glDeleteFramebuffersEXT(1, &map.framebuffer);
    glDeleteTextures(1, &map.texture);
    map = {};
}

}  // namespace

bool CreatePasses(Passes &passes, bool reduced)
{
    passes = {};
    int size = reduced ? REDUCED_SHADOW_MAP_SIZE : SHADOW_MAP_SIZE;
    bool complete = CreateShadowMap(passes.lamp, size, "lamp's shadow map");
    complete = CreateShadowMap(passes.sky, size, "sky's shadow map") && complete;
    if (!reduced)
        complete = CreateReflection(passes) && complete;
    glGenQueries(QUERY_SETS * HALO_LIGHTS * 2, &passes.queries[0][0][0]);
    for (float &visibility : passes.visibility)
        visibility = 1.0f;
    return complete;
}

size_t PassBytes(const Passes &passes)
{
    size_t bytes = static_cast<size_t>(passes.lamp.size * passes.lamp.size + passes.sky.size * passes.sky.size) * 4;
    if (passes.reflectionFramebuffer != 0)
        bytes += static_cast<size_t>(REFLECTION_WIDTH * REFLECTION_HEIGHT) * 8;
    return bytes;
}

void DestroyPasses(Passes &passes)
{
    glDeleteQueries(QUERY_SETS * HALO_LIGHTS * 2, &passes.queries[0][0][0]);
    DestroyShadowMap(passes.lamp);
    DestroyShadowMap(passes.sky);
    if (passes.reflectionFramebuffer != 0) {
        glDeleteFramebuffersEXT(1, &passes.reflectionFramebuffer);
        glDeleteRenderbuffersEXT(1, &passes.reflectionDepth);
        glDeleteTextures(1, &passes.reflectionTexture);
    }
    passes = {};
}

}  // namespace neon_alley
