// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The frame: the bump-mapped (or fixed-function) street, walls and props, the lamp, the banners, the neon signs and
// their glow, the finale sign, the lamp's halo, the steam, the mist and the rain, lit up by lightning, drawn as the
// breakdown mode asks; with the passes on framebuffer objects and queries (passes.hpp): the lamp's moving shadows and the lightning's from
// the sky, the puddles' rippled reflections, and halos dimmed by occlusion queries.

#pragma once

#include <array>
#include <cstdint>

#include "atmosphere.hpp"
#include "finale_sign.hpp"
#include "passes.hpp"
#include "procedural_textures.hpp"
#include "scene.hpp"
#include "shaders.hpp"

namespace neon_alley {

// What A steps through, one feature added at each step (the start is WIREFRAME): each mode has every feature of the
// ones before it.
enum class BreakdownMode : uint8_t {
    WIREFRAME,   // the meshes as lines: vertex buffers green, display lists orange
    TEXTURED,    // plain textures under fixed-function lighting
    BUMP,        // per-pixel bump mapping and lighting in all eight combiner stages
    SHADOWS,     // the lamp's shadow map
    WET,         // the wet street's puddle reflections
    HALOS,       // the lights' halos
    ATMOSPHERE,  // mist and steam
    WEATHER,     // lightning and rain
    BEAUTY,      // everything
};

constexpr int BREAKDOWN_MODE_COUNT = 9;

// The toast for a mode: "+ shadows (FBO + ARB_shadow)".
[[nodiscard]] const char *DescribeBreakdownMode(BreakdownMode mode);
// The short name for the menu's list: "3: + shadows".
[[nodiscard]] const char *NameBreakdownMode(BreakdownMode mode);
// Whether mode has the feature that step adds.
[[nodiscard]] bool HasFeature(BreakdownMode mode, BreakdownMode step);

// The general combiner stages the mode's bump-mapped surfaces use (0: none, fixed function).
[[nodiscard]] int CombinerStagesOf(BreakdownMode mode);

struct FrameState {
    BreakdownMode mode;
    Camera camera;
    float animationSeconds;  // stops while paused
    float aspectRatio;       // the framebuffer's width / height
    float flash;             // the lightning, 0 to 1
    bool mist;               // the mist and steam step's thick fog, ground mist and hazy light (their cost can be measured off)
    float fog;               // how much thicker that fog is, 0 to 1
    bool steam;              // draw the steam
    bool shadows;            // the shadow maps
    bool reflection;         // the puddles' reflections
    bool halos;              // the halos around the lamp and the signs (off: none)
    bool haloOcclusion;      // the halos dim as things pass in front of their lights (occlusion queries; off: full)
    float rain;              // how hard it rains, 0 to 1 (the ripples follow it)
    float shadowStrength;    // how much of the lamp's light a shadow takes, 0 to 1
    int width;               // the framebuffer's size in pixels
    int height;
    unsigned frameNumber;    // counts frames: the reflection is drawn on every third one
    bool trilinear;          // mipmapped textures blend two mipmap levels (off, as made: the nearest level, half the reads)
    bool timePasses;         // wait for the GPU after each pass and add its time to RenderFrame's PassTimes
};

// The frame's passes, as FrameState::timePasses times them.
enum class FramePass : uint8_t {
    SHADOW_MAPS,   // the lamp's (and once the sky's) shadow map
    REFLECTION,    // the puddles' reflection (every third frame)
    SURFACES,      // the clear, the street, walls and props (the bump-mapped combiners, or fixed function)
    PUDDLES,       // the street again, its puddles' reflection blended over it
    FIXTURES,      // the lamp and the banners
    HALO_QUERIES,  // the halos' occlusion queries
    HAZE,          // the lamp's cone and the signs' shafts
    SIGNS,         // the neon signs, the finale sign and the halos
    MIST,          // the ground mist
    STEAM,
    RAIN,          // the rain and its rings
};

constexpr int FRAME_PASSES = 11;

[[nodiscard]] const char *NameFramePass(FramePass pass);

// Each pass's time summed over frames, in nanoseconds. With FrameState::timePasses the frame waits for the GPU at
// the start and after each pass (glFinish), so a pass's time is the GPU's for it; the frame is slower for the waits.
using PassTimes = std::array<uint64_t, FRAME_PASSES>;

// The GL state that stays for every frame (call once after the context is made).
void SetUpRenderer();

// Draws the frame into the back buffer and returns the number of draws (glDrawArrays, glCallList, glBegin) it made.
[[nodiscard]] int RenderFrame(const Scene &scene, const Textures &textures, const Programs &programs, Passes &passes, const Atmosphere &atmosphere,
                              const FinaleSign &finale, const FrameState &frame, PassTimes &times);

// The lamp's shadow map in the bottom left corner, its depths as grey (near dark), as GL's texture coordinates have it
// (t up), for the HUD.
void DrawShadowMapView(const Passes &passes, int width, int height);

// Whether the finale sign is on screen and near enough to read (it ignites the first time it is).
[[nodiscard]] bool IsFinaleSignInView(const Camera &camera, float aspectRatio);

}  // namespace neon_alley
