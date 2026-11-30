// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The render targets and queries of the passes that need framebuffer objects, depth textures and queries: the lamp's shadow map and the sky's (cast
// by the lightning), each a 512 x 512 24-bit depth texture (ARB_shadow) in a depth-only framebuffer object; the
// planar reflection, a 256 x 128 colour texture with its depth buffer (power-of-two sides keep it swizzled, so the
// offset texture stage reads it at 0-1 coordinates); and the occlusion queries of the halos. With reduced effects
// (1080i, whose framebuffers take 25 MB of the 64) the shadow maps are 256 x 256 and there is no reflection.

#pragma once

#include <GL/gl.h>
#include <xodk.hpp>

namespace neon_alley {

constexpr int SHADOW_MAP_SIZE = 256;
constexpr int REDUCED_SHADOW_MAP_SIZE = 256;
constexpr int REFLECTION_WIDTH = 256;
constexpr int REFLECTION_HEIGHT = 128;

// The lights whose halos the occlusion queries dim: the lamp's bulb, the "NV2A" sign and the finale sign.
constexpr int HALO_LIGHTS = 3;
constexpr int QUERY_SETS = 3;

struct ShadowMap {
    GLuint texture;
    GLuint framebuffer;
    xodk::math::Matrix4 lookup;  // world space to the map's texels (s, t) and depth units (r)
    int size;                    // texels across
    bool drawn;
    xodk::math::Vector3 light;   // where the light was when it was drawn (the lamp's bulb)
};

struct Passes {
    ShadowMap lamp;
    ShadowMap sky;
    GLuint reflectionTexture;
    GLuint reflectionDepth;  // a depth-stencil renderbuffer
    GLuint reflectionFramebuffer;  // 0 with reduced effects: no reflection
    bool reflectionDrawn;
    // Three sets of queries in a ring, each read three frames after it was issued (when the GPU has long counted it,
    // with the frames queued ahead), then issued again: per light, its proxy's pixels with the depth test, and without.
    GLuint queries[QUERY_SETS][HALO_LIGHTS][2];
    bool queried[QUERY_SETS];
    float visibility[HALO_LIGHTS];  // each light's visible share, eased
    GLuint seen[HALO_LIGHTS];       // the last counts read: the proxy's pixels that passed the depth test
    GLuint open[HALO_LIGHTS];       // and all its pixels
};

// Makes the targets and queries in the current GL context (smaller with reduced); false and the reason printed if a
// framebuffer object is not complete. The loading sequence calls it after the scene is made; the shadow maps are drawn
// in the first frames.
[[nodiscard]] bool CreatePasses(Passes &passes, bool reduced);

// The bytes the targets take (for the memory budget).
[[nodiscard]] size_t PassBytes(const Passes &passes);
void DestroyPasses(Passes &passes);

}  // namespace neon_alley
