// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The alley's textures, all made at start-up: the
// cobblestones and their puddle mask, the bricks, the metal and concrete of the props, their normal maps, the raindrop
// ripples, the normalization cube map, the neon signs (SDL_ttf's glyphs and stroked tube paths, with a glow), the
// banners' weathered prints, the lamp's halo and a steam puff.
// Every texture is RGBA8 with power-of-two sides.

#pragma once

#include <GL/gl.h>
#include <cstddef>
#include <span>

struct TTF_Font;

namespace neon_alley {

// A neon sign: its text and the colour of its tubes.
struct NeonSign {
    const char *text;
    float color[3];
};

// The hero sign; the other fixtures are in the neon atlas (signs.hpp).
constexpr int NEON_SIGN_COUNT = 1;
inline constexpr NeonSign NEON_SIGNS[NEON_SIGN_COUNT] = {
    {"NV2A", {1.0f, 0.1f, 0.6f}},
};

// The banners' prints: hazard stripes, faded poster art, a glitch print.
constexpr int BANNER_PRINTS = 3;

// The finale's sign at the archway, its tubes' colour and its characters.
inline constexpr const char *FINALE_TEXT = "Built with XODK";
constexpr int FINALE_LETTERS = 15;
inline constexpr float FINALE_COLOR[3] = {0.35f, 0.8f, 1.0f};

// Where a character of a sign lies across its texture (s from 0 to 1); a space's span is empty.
struct LetterSpan {
    float start;
    float end;
};

// The texture objects, and the bytes their images and mipmaps take.
struct Textures {
    GLuint cobbleDiffuse;         // stone colour, alpha the wetness (0.3 damp stone to 1 deep water)
    GLuint cobbleNormal;          // tangent-space normals, 0.5 + 0.5 * (x, y, z)
    GLuint puddleMask;            // the cobbles' alpha (their wetness) alone, at half size: GL_ALPHA8, for the puddle pass
    GLuint rippleOffsets;         // the raindrop rings' offsets (ds, dt), signed (GL_DSDT8_NV), tileable
    GLuint wallDiffuse;           // grimy bricks, alpha the gloss (wet streaks and mortar)
    GLuint wallNormal;
    GLuint grimeDiffuse;          // metal panels and concrete of the props, alpha the gloss
    GLuint grimeNormal;
    GLuint backingDiffuse;        // the metal under dark paint (the signs' backings), alpha the gloss
    GLuint neonSigns[NEON_SIGN_COUNT];
    GLuint normalizationCubeMap;  // each texel its direction, 0.5 + 0.5 * (x, y, z)
    GLuint haloFlare;             // a soft glow with a horizontal streak, white, alpha the same
    GLuint steamPuff;             // a soft grey puff, alpha its density
    GLuint rippleRing;            // a drop's ring on the water, white, alpha the same
    GLuint mistNoise;             // the ground mist: soft tileable noise, white, alpha its density (0.3 to 1)
    GLuint finaleSign;            // FINALE_TEXT as neon tubes, 1024 x 256
    GLuint neonAtlas;             // the fixtures' tubes and glow, white (signs.hpp)
    GLuint bannerPrints[BANNER_PRINTS];  // printed vinyl, alpha 0 where it is torn away
    LetterSpan finaleLetters[FINALE_LETTERS];
    size_t bytes;
};

// The font built into the XBE (Roboto, bold) at pointSize, or null; the caller closes it. SDL_ttf must be initialised.
[[nodiscard]] TTF_Font *OpenEmbeddedFont(float pointSize);

// The bytes of that font file, for loaders other than SDL_ttf (the options menu's, canvas::LoadFont).
[[nodiscard]] std::span<const unsigned char> GetEmbeddedFont();

// How much water stands on the street at (x, z): its pools (the cobbles' puddle mask) and its trough and gutters, 0 to 1.
[[nodiscard]] float StreetWetness(float x, float z);

// The generator's build (its date and time): a rebuilt generator makes the texture cache stale.
[[nodiscard]] const char *TextureGeneratorVersion();

// Makes every texture (the current GL context's) and returns false if the neon signs' font (built into the XBE) did
// not load. SDL_ttf must be initialised. It may run on a loading thread (loading.hpp): its GL calls go to the GL thread.
[[nodiscard]] bool CreateTextures(Textures &textures);

void DestroyTextures(Textures &textures);

}  // namespace neon_alley
