// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The alley's vertex programs (ARB_vertex_program text) and register combiner set-ups: VP_BUMP_SHADOW for the
// bump-mapped street, walls and props, the banners' wave deformation and the rain's wrap-around fall. Their inputs are
// environment parameters, numbered below, shared by every program.

#pragma once

#include <GL/gl.h>

namespace neon_alley {

// The environment parameters (glProgramEnvParameter4fvARB) the programs read.
namespace environment {

constexpr GLuint SHADOW_MATRIX = 0;      // 0-3: the shadow map's lookup: texel and depth scales x bias x projection x view
constexpr GLuint LIGHT_POSITION = 4;     // the lamp's bulb (x, y, z, 1), object space = world space
constexpr GLuint LIGHT_COLOR = 5;        // the lamp's colour (VP_BANNER)
constexpr GLuint LIGHT_FACTORS = 6;      // VP_BANNER: (lamp attenuation k in 1 / (1 + k d^2), 1, fog density x log2(e), 0)
constexpr GLuint AMBIENT = 7;            // the alley's ambient light (VP_BANNER)
constexpr GLuint NEON_POSITION = 8;      // the magenta neon light (x, y, z, 1)
constexpr GLuint BUMP_FACTORS = 9;       // VP_BUMP_SHADOW: (1 / lamp range^2, 1, 0.5, neon attenuation k in 1 / (1 + k d^2))
constexpr GLuint BANNER_TOP_LEFT = 12;   // (x, y, z, 1)
constexpr GLuint BANNER_ACROSS = 13;     // the top edge (x, y, z, 0)
constexpr GLuint BANNER_DOWN = 14;       // the left edge (x, y, z, 0)
constexpr GLuint BANNER_FACING = 15;     // the unit normal (x, y, z, 0)
constexpr GLuint BANNER_WAVES = 16;      // the two waves' phases: (a, a + pi / 2, b, b + pi / 2)
constexpr GLuint BANNER_ACROSS_SLOPE = 17;  // across / |across|^2, w the waves' amplitude in metres
constexpr GLuint BANNER_DOWN_SLOPE = 18;    // down / |down|^2
constexpr GLuint BANNER_VINYL = 19;      // the vinyl's colour
constexpr GLuint FOG_COLOR = 20;
constexpr GLuint RAIN_OFFSET = 21;       // added to each streak's place in the unit cube before the wrap (w 0)
constexpr GLuint RAIN_SIZE = 22;         // the rain volume's size (w 0)
constexpr GLuint RAIN_ORIGIN = 23;       // its low corner (w 1)
constexpr GLuint RAIN_TAIL = 24;         // a streak's tail from its head (w 0)
constexpr GLuint RAIN_COLOR = 25;        // the head's colour (added to the frame)
constexpr GLuint EYE_POSITION = 26;      // the camera (x, y, z, 1), object space = world space
constexpr GLuint RIPPLE_SCROLL = 27;     // VP_STREET_PUDDLE: the ripples' offset (x, y) and scale (z)
constexpr GLuint SHADOW_LIMITS = 28;     // the shadow map's size in texels (x, y) and its depth range (z)
constexpr GLuint LAMP_DIRECTION = 29;    // the way the lamp's shade points (x, y, z, 0)
constexpr GLuint LAMP_CONE = 30;         // the shade's edge: light = clamp(x cos(angle off the shade's axis) + y, 0, 1)

}  // namespace environment

struct Programs {
    GLuint bump;    // VP_BUMP_SHADOW: TEX0/TEX1 the surface's coordinates, TEX2 the lamp's vector, colours as below
    GLuint banner;  // VP_BANNER: a banner's grid waved and lit (DECAL texturing and color sum add fog)
    GLuint rain;    // VP_RAIN: rain streaks falling and wrapping round a volume around the camera
    GLuint puddle;  // VP_STREET_PUDDLE: the street's puddles, reflecting
};

// Loads the programs; false (and the error printed) if one does not assemble.
[[nodiscard]] bool LoadPrograms(Programs &programs);
void DeletePrograms(Programs &programs);

// The lights the bump combiners mix (each stage's own constants).
struct BumpLighting {
    GLfloat lampColor[4];
    GLfloat specularColor[4];
    GLfloat neonColor[4];
    GLfloat ambient[4];
    float shadowStrength;  // how much of the lamp's diffuse light a shadow takes away, 0 to 1
};

// The register combiners for VP_BUMP_SHADOW's surfaces, all eight general stages (the shadow
// term comes from the shadow map). VP_BUMP_SHADOW gives: TEX2 the lamp's vector in tangent space (normalized by the cube
// map), primary RGB the half vector (0.5 + 0.5 H), primary alpha 1 - the lamp's cone and range, secondary RGB the magenta
// neon light's vector times its attenuation, and the fog coordinate. TEX0 alpha is the surface's gloss, TEX3 the shadow
// map's test (1 lit, 0 in shadow; taken as 1 without shadowed).
// The shadow takes only the lamp's light, at most shadowStrength of its diffuse part; the ambient and neon terms stay.
//   stage 0: spare 0 = N.L, spare 1 = N.H              alpha: spare 0 = falloff = (1 - cone x (1 - d^2 / range^2))^2
//   stage 1: texture 2 = N.L(neon)                     alpha: spare 1 = (N.H)^2, primary = lit falloff (x shadow test)
//   stage 2: texture 2 = N.L(neon) x neon colour       alpha: spare 0 = (1 - s) x falloff + s x lit falloff
//   stage 3: spare 0 = N.L x spare 0 alpha             alpha: (N.H)^4, primary = lit falloff x gloss
//   stage 4: spare 0 = spare 0 x lamp + texture 2      alpha: (N.H)^8
//   stage 5: spare 0 = spare 0 + ambient               alpha: (N.H)^16
//   stage 6: spare 0 = 2 x spare 0 x albedo            alpha: spare 1 = (N.H)^16 x lit falloff x gloss
//   stage 7: spare 0 = spare 0 + spare 1 alpha x specular colour
//   final:   fog x spare 0 + (1 - fog) x fog colour
void SetUpBumpCombiners(const BumpLighting &lighting, bool shadowed);

// Pass 4's texture shader and combiners for VP_STREET_PUDDLE: unit 0 the cobbles, unit 2 the signed ripple
// offsets (DSDT), unit 3 the reflection read at its coordinates offset by rippleStrength x the ripples; the result is
// the reflection fading with the fog, weighted (in two stages) by wetness x (0.95 + 0.65 x (1 - |N.V|)^4) + pooling / 2
// + 0.6 x wetness: the pools are mirrors.
void SetUpPuddleShaders(GLuint mask, GLuint ripples, GLuint reflection, float rippleStrength);

// Turns off the register combiners (and their per-stage constants) and the vertex program, and every texture unit's
// targets.
void ResetShaderState();

}  // namespace neon_alley
