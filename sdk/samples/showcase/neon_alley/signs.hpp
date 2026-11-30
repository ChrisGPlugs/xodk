// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The alley's neon fixtures besides the "NV2A" hero sign and the finale: a vertical HOTEL blade with a dying letter, a
// ramen bowl with rising steam, a cocktail glass, a blinking OPEN arrow, a pharmacy cross, an eye that looks about and
// blinks, and two strips of tube-glyph script. Each fixture is one-sided, on a dark backing box, and is made of
// elements: parts of one neon atlas (white tubes and glow, tinted when drawn), each with a colour and an animation.

#pragma once

#include <cstdint>

#include "scene.hpp"

namespace neon_alley {

// A part of the neon atlas, in texels.
struct AtlasRect {
    int x;
    int y;
    int width;
    int height;
};

constexpr int ATLAS_WIDTH = 1024;
constexpr int ATLAS_HEIGHT = 512;

// The atlas's parts: the HOTEL letters, the bowl and three frames of its steam, the cocktail glass, OPEN and its arrow,
// the two crosses, the eye's outline, its iris in three places and its closed lid, and the two script strips (eight
// glyphs of 64 x 64 each, top to bottom).
namespace atlas {

inline constexpr AtlasRect HOTEL_LETTERS[5] = {{0, 0, 128, 128}, {128, 0, 128, 128}, {256, 0, 128, 128}, {384, 0, 128, 128}, {512, 0, 128, 128}};
inline constexpr AtlasRect BOWL = {640, 0, 128, 128};
inline constexpr AtlasRect STEAM_FRAMES[3] = {{768, 0, 128, 128}, {0, 128, 128, 128}, {128, 128, 128, 128}};
inline constexpr AtlasRect COCKTAIL = {256, 128, 128, 128};
inline constexpr AtlasRect OPEN_TEXT = {384, 128, 256, 128};
inline constexpr AtlasRect ARROW = {640, 128, 128, 128};
inline constexpr AtlasRect CROSS_OUTER = {768, 128, 128, 128};
inline constexpr AtlasRect CROSS_INNER = {0, 256, 128, 128};
inline constexpr AtlasRect EYE_OUTLINE = {128, 256, 128, 128};
inline constexpr AtlasRect IRISES[3] = {{256, 256, 128, 128}, {384, 256, 128, 128}, {512, 256, 128, 128}};
inline constexpr AtlasRect LID = {640, 256, 128, 128};
inline constexpr AtlasRect SCRIPT_STRIPS[2] = {{896, 0, 64, 512}, {960, 0, 64, 512}};
constexpr int SCRIPT_GLYPHS = 8;

}  // namespace atlas

// How an element's brightness moves.
enum class SignAnimation : uint8_t {
    STEADY,
    DYING,     // a failing tube: mostly dim, catching now and then
    FRAMES,    // one of three frames, parameter its number, the frames cycling
    BLINK,     // on and off
    PULSE,     // breathing, parameter its speed
    EYE_OPEN,  // lit except while the eye blinks
    IRIS,      // lit while the eye looks the way parameter says (0 left, 1 ahead, 2 right) and is open
    LID,       // lit only while the eye blinks
    CHASE,     // a glyph of a strip, parameter its place: a light runs down the strip
};

// One element: its part of the atlas, its centre and size on the fixture (metres, x along the fixture's right, y up),
// its tubes' colour and its animation.
struct SignElement {
    AtlasRect rect;
    float x;
    float y;
    float width;
    float height;
    Vector3 color;
    SignAnimation animation;
    int parameter;
};

// A fixture: where it is (its centre, the unit directions of its right and up, its size) and how deep its backing box
// reaches behind it, its elements, and the colour it throws on the air.
struct NeonFixture {
    SignPlacement placement;
    float backingDepth;
    int firstElement;
    int elementCount;
    Vector3 glow;
};

constexpr int NEON_FIXTURE_COUNT = 8;
constexpr int SIGN_ELEMENT_COUNT = 32;

extern const NeonFixture NEON_FIXTURES[NEON_FIXTURE_COUNT];
extern const SignElement SIGN_ELEMENTS[SIGN_ELEMENT_COUNT];

// How bright an element is at animation time seconds (0 to 1).
[[nodiscard]] float ElementBrightness(const SignElement &element, float seconds);

}  // namespace neon_alley
