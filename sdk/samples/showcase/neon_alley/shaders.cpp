// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The vertex programs and register combiners (shaders.hpp). ARB_vertex_program has no SIN: the banner program wraps
// its phases into -pi to pi with FRC and uses a parabola with one refinement step (within 0.001 of sine).

#include "shaders.hpp"

#include <GL/glext.h>
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace neon_alley {

namespace {

// --- The programs

// VP_BUMP_SHADOW: TEX3 the shadow map's coordinates (s and t in its texels, r in the depth buffer's units,
// as the GL takes them from a program for a linear depth texture; the matrix in env[0..3] has the scales). Outside the
// light's frustum (behind the light, beyond its sides or its far plane: env[28] has the map's size and depth range)
// r is 0, so the compare reads lit there. Besides those outputs, for the eight combiner stages (shaders.hpp):
// primary RGB the half vector between the lamp and the eye in tangent space, normalized (0.5 + 0.5 H), primary alpha
// 1 - cone x (1 - the lamp's distance squared over its range squared, at most 1), cone the lamp's shade (env[29] the
// direction it points, env[30] its edge: k cos + b, 0 to 1); secondary RGB the magenta neon light's tangent-space
// direction times 1 / (1 + k d^2) (0.5 + 0.5 v); the fog coordinate the eye-space distance along the view axis.
constexpr const char *BUMP_PROGRAM = R"(!!ARBvp1.0
PARAM mvp[4] = { state.matrix.mvp };
PARAM modelviewZ = state.matrix.modelview.row[2];
PARAM lightPosition = program.env[4];
PARAM neonPosition = program.env[8];
PARAM factors = program.env[9];
PARAM eyePosition = program.env[26];
PARAM shadow[4] = { program.env[0..3] };
PARAM shadowLimits = program.env[28];
PARAM lampDirection = program.env[29];
PARAM spot = program.env[30];
PARAM zero = { 0.0, 0.0, 0.0, 0.0 };
TEMP lightVector, viewVector, halfVector, neonVector, tangentVector, scalars, shadowCoordinates, upper, lower;
DP4 result.position.x, mvp[0], vertex.position;
DP4 result.position.y, mvp[1], vertex.position;
DP4 result.position.z, mvp[2], vertex.position;
DP4 result.position.w, mvp[3], vertex.position;
MOV result.texcoord[0], vertex.texcoord[0];
MOV result.texcoord[1], vertex.texcoord[0];
DP4 shadowCoordinates.x, shadow[0], vertex.position;
DP4 shadowCoordinates.y, shadow[1], vertex.position;
DP4 shadowCoordinates.z, shadow[2], vertex.position;
DP4 shadowCoordinates.w, shadow[3], vertex.position;
MUL upper.xyz, shadowLimits, shadowCoordinates.w;
SUB upper.xyz, upper, shadowCoordinates;
SGE upper.xyz, upper, zero;
SGE lower.xy, shadowCoordinates, zero;
SLT lower.z, zero.x, shadowCoordinates.w;
MUL upper.xyz, upper, lower;
MUL upper.x, upper.x, upper.y;
MUL upper.x, upper.x, upper.z;
MOV result.texcoord[3].xyw, shadowCoordinates;
MUL result.texcoord[3].z, shadowCoordinates.z, upper.x;
SUB lightVector, lightPosition, vertex.position;
DP3 result.texcoord[2].x, vertex.texcoord[1], lightVector;
DP3 result.texcoord[2].y, vertex.texcoord[2], lightVector;
DP3 result.texcoord[2].z, vertex.normal, lightVector;
MOV result.texcoord[2].w, factors.y;
DP3 scalars.x, lightVector, lightVector;
MUL scalars.y, scalars.x, factors.x;
MIN scalars.y, scalars.y, factors.y;
SUB scalars.y, factors.y, scalars.y;
RSQ scalars.x, scalars.x;
MUL lightVector.xyz, lightVector, scalars.x;
DP3 scalars.w, lightVector, lampDirection;
MAD scalars.w, -scalars.w, spot.x, spot.y;
MAX scalars.w, scalars.w, zero.x;
MIN scalars.w, scalars.w, factors.y;
MAD result.color.primary.w, -scalars.w, scalars.y, factors.y;
SUB viewVector, eyePosition, vertex.position;
DP3 scalars.z, viewVector, viewVector;
RSQ scalars.z, scalars.z;
MAD halfVector.xyz, viewVector, scalars.z, lightVector;
DP3 tangentVector.x, vertex.texcoord[1], halfVector;
DP3 tangentVector.y, vertex.texcoord[2], halfVector;
DP3 tangentVector.z, vertex.normal, halfVector;
DP3 scalars.w, tangentVector, tangentVector;
RSQ scalars.w, scalars.w;
MUL tangentVector.xyz, tangentVector, scalars.w;
MAD result.color.primary.xyz, tangentVector, factors.z, factors.z;
SUB neonVector, neonPosition, vertex.position;
DP3 tangentVector.x, vertex.texcoord[1], neonVector;
DP3 tangentVector.y, vertex.texcoord[2], neonVector;
DP3 tangentVector.z, vertex.normal, neonVector;
DP3 scalars.x, neonVector, neonVector;
RSQ scalars.y, scalars.x;
MAD scalars.x, scalars.x, factors.w, factors.y;
RCP scalars.x, scalars.x;
MUL scalars.y, scalars.y, scalars.x;
MUL tangentVector.xyz, tangentVector, scalars.y;
MAD result.color.secondary.xyz, tangentVector, factors.z, factors.z;
DP4 scalars.x, modelviewZ, vertex.position;
MOV result.fogcoord.x, -scalars.x;
END
)";

// VP_BANNER: the banner's (u, v) grid placed on its edges, pushed along its normal by two waves that grow from the
// cable down (v), lit by the lamp on either side with the waves' slopes in the normal, and fogged as GL_EXP fogs
// (fog = e^(-density x distance), as 2^(eye z x density x log2(e))): primary = lit colour x fog, secondary = fog colour
// x (1 - fog), for GL_DECAL texturing and the color sum.
constexpr const char *BANNER_PROGRAM = R"(!!ARBvp1.0
PARAM mvp[4] = { state.matrix.mvp };
PARAM modelviewZ = state.matrix.modelview.row[2];
PARAM lightPosition = program.env[4];
PARAM lightColor = program.env[5];
PARAM factors = program.env[6];
PARAM ambient = program.env[7];
PARAM topLeft = program.env[12];
PARAM across = program.env[13];
PARAM down = program.env[14];
PARAM facing = program.env[15];
PARAM waves = program.env[16];
PARAM acrossSlope = program.env[17];
PARAM downSlope = program.env[18];
PARAM vinyl = program.env[19];
PARAM fogColor = program.env[20];
PARAM frequencyU = { 7.0, 7.0, 3.0, 3.0 };
PARAM frequencyV = { 0.0, 0.0, 4.0, 4.0 };
PARAM wrap = { 0.15915494, 0.5, 6.2831853, -3.1415927 };
PARAM sine = { 1.2732395, -0.40528473, 0.225, 0.0 };
PARAM heightWeights = { 1.0, 0.0, 0.4, 0.0 };
PARAM slopeUWeights = { 0.0, 7.0, 0.0, 1.2 };
PARAM slopeVWeights = { 0.0, 0.0, 0.0, 1.6 };
PARAM limits = { 0.0, 1.0, 0.0, 0.0 };
TEMP phase, magnitude, wave, shape, world, normal, light, lit;
MAD phase, vertex.position.x, frequencyU, waves;
MAD phase, vertex.position.y, frequencyV, phase;
MAD phase, phase, wrap.x, wrap.y;
FRC phase, phase;
MAD phase, phase, wrap.z, wrap.w;
ABS magnitude, phase;
MUL wave, phase, magnitude;
MUL wave, wave, sine.y;
MAD wave, phase, sine.x, wave;
ABS magnitude, wave;
MAD magnitude, wave, magnitude, -wave;
MAD wave, magnitude, sine.z, wave;
DP4 shape.x, wave, heightWeights;
DP4 shape.y, wave, slopeUWeights;
DP4 shape.z, wave, slopeVWeights;
MUL shape.w, vertex.position.y, acrossSlope.w;
MUL shape.y, shape.y, shape.w;
MUL shape.z, shape.z, shape.w;
MAD shape.z, shape.x, acrossSlope.w, shape.z;
MUL shape.x, shape.x, shape.w;
MAD world, vertex.position.x, across, topLeft;
MAD world, vertex.position.y, down, world;
MAD world, shape.x, facing, world;
MAD normal, -shape.y, acrossSlope, facing;
MAD normal, -shape.z, downSlope, normal;
DP3 normal.w, normal, normal;
RSQ normal.w, normal.w;
MUL normal.xyz, normal, normal.w;
SUB light, lightPosition, world;
DP3 light.w, light, light;
RSQ lit.w, light.w;
MUL light.xyz, light, lit.w;
DP3 lit.x, normal, light;
ABS lit.x, lit.x;
MAD light.w, light.w, factors.x, factors.y;
RCP light.w, light.w;
MUL lit.x, lit.x, light.w;
MAD lit, lightColor, lit.x, ambient;
MUL lit, lit, vinyl;
DP4 phase.x, modelviewZ, world;
MUL phase.x, phase.x, factors.z;
EX2 phase.x, phase.x;
MIN phase.x, phase.x, limits.y;
MUL result.color.primary.xyz, lit, phase.x;
MOV result.color.primary.w, limits.y;
SUB phase.y, limits.y, phase.x;
MUL result.color.secondary, fogColor, phase.y;
DP4 result.position.x, mvp[0], world;
DP4 result.position.y, mvp[1], world;
DP4 result.position.z, mvp[2], world;
DP4 result.position.w, mvp[3], world;
MOV result.texcoord[0], vertex.texcoord[0];
END
)";

// VP_RAIN: each streak's place in the unit cube, moved by the offset (the fall and the camera), wrapped with FRC and
// scaled into the volume; the tail end is raised by the tail vector and fades to black.
constexpr const char *RAIN_PROGRAM = R"(!!ARBvp1.0
PARAM mvp[4] = { state.matrix.mvp };
PARAM offset = program.env[21];
PARAM size = program.env[22];
PARAM origin = program.env[23];
PARAM tail = program.env[24];
PARAM rainColor = program.env[25];
PARAM zero = { 0.0, 0.0, 0.0, 0.0 };
TEMP world;
ADD world, vertex.position, offset;
FRC world, world;
MAD world, world, size, origin;
MAD world, vertex.texcoord[0].x, tail, world;
DP4 result.position.x, mvp[0], world;
DP4 result.position.y, mvp[1], world;
DP4 result.position.z, mvp[2], world;
DP4 result.position.w, mvp[3], world;
MAD result.color.primary, -vertex.texcoord[0].x, rainColor, rainColor;
MOV result.color.secondary, zero;
END
)";

// VP_STREET_PUDDLE: the street again for its puddles. TEX0 the puddle mask, TEX2 the
// ripples scrolled (env[27]: offset in x and y, scale in z), TEX3 the reflection's coordinates, the camera's clip
// position divided by w per vertex onto 0 to 1 (the NV2A has no projective offset stage); primary alpha half the
// water's reflectance, (0.95 + 0.65 x (1 - |N.V|)^4) / 2 (a base and the Fresnel term), primary blue a quarter of where
// the street pools (its middle trough and its gutters, from x), both fading to none from 13 to 18 m from the eye (the
// pass is drawn only so far); the fog coordinate as VP_BUMP_SHADOW's.
constexpr const char *PUDDLE_PROGRAM = R"(!!ARBvp1.0
PARAM mvp[4] = { state.matrix.mvp };
PARAM modelviewZ = state.matrix.modelview.row[2];
PARAM eyePosition = program.env[26];
PARAM ripple = program.env[27];
PARAM constants = { 0.5, 0.5, 1.0, 0.0 };
PARAM zeroOne = { 0.0, 0.0, 0.0, 1.0 };
PARAM pools = { -0.45, 1.0, 1.2, -4.6 };
PARAM reflectance = { 0.325, 0.475, 0.25, 0.0 };
PARAM reach = { -0.2, 3.6, 0.0, 0.0 };
TEMP clip, view, scalars, pooling;
DP4 clip.x, mvp[0], vertex.position;
DP4 clip.y, mvp[1], vertex.position;
DP4 clip.z, mvp[2], vertex.position;
DP4 clip.w, mvp[3], vertex.position;
MOV result.position, clip;
MOV result.texcoord[0], vertex.texcoord[0];
MAD result.texcoord[2].xy, vertex.texcoord[0], ripple.z, ripple;
MOV result.texcoord[2].zw, zeroOne;
RCP scalars.w, clip.w;
MUL scalars.xy, clip, scalars.w;
MAD result.texcoord[3].xy, scalars, constants, constants;
MOV result.texcoord[3].zw, zeroOne;
SUB view, eyePosition, vertex.position;
DP3 scalars.x, view, view;
RSQ scalars.x, scalars.x;
MUL view.xyz, view, scalars.x;
RCP scalars.w, scalars.x;
MAD scalars.w, scalars.w, reach.x, reach.y;
MAX scalars.w, scalars.w, zeroOne.x;
MIN scalars.w, scalars.w, constants.z;
DP3 scalars.y, vertex.normal, view;
ABS scalars.y, scalars.y;
SUB scalars.y, constants.z, scalars.y;
MUL scalars.y, scalars.y, scalars.y;
MUL scalars.y, scalars.y, scalars.y;
MAD pooling.w, scalars.y, reflectance.x, reflectance.y;
MUL result.color.primary.w, pooling.w, scalars.w;
ABS pooling.x, vertex.position.x;
MAD pooling.y, pooling.x, pools.x, pools.y;
MAD pooling.z, pooling.x, pools.z, pools.w;
MAX pooling.y, pooling.y, pooling.z;
MAX pooling.y, pooling.y, zeroOne.x;
MIN pooling.y, pooling.y, constants.z;
MOV result.color.primary.xy, constants.z;
MUL pooling.y, pooling.y, reflectance.z;
MUL result.color.primary.z, pooling.y, scalars.w;
MOV result.color.secondary, zeroOne;
DP4 scalars.z, modelviewZ, vertex.position;
MOV result.fogcoord.x, -scalars.z;
END
)";

bool LoadProgram(GLuint program, const char *name, const char *text)
{
    glBindProgramARB(GL_VERTEX_PROGRAM_ARB, program);
    glProgramStringARB(GL_VERTEX_PROGRAM_ARB, GL_PROGRAM_FORMAT_ASCII_ARB, static_cast<GLsizei>(std::strlen(text)), text);
    GLint errorPosition = -1;
    glGetIntegerv(GL_PROGRAM_ERROR_POSITION_ARB, &errorPosition);
    if (errorPosition == -1)
        return true;
    std::printf("neon_alley: %s: %s\n", name, reinterpret_cast<const char *>(glGetString(GL_PROGRAM_ERROR_STRING_ARB)));
    return false;
}

}  // namespace

bool LoadPrograms(Programs &programs)
{
    GLuint names[4] = {};
    glGenProgramsARB(4, names);
    programs = Programs{names[0], names[1], names[2], names[3]};
    bool loaded = LoadProgram(programs.bump, "VP_BUMP_SHADOW", BUMP_PROGRAM);
    loaded = LoadProgram(programs.banner, "VP_BANNER", BANNER_PROGRAM) && loaded;
    loaded = LoadProgram(programs.rain, "VP_RAIN", RAIN_PROGRAM) && loaded;
    loaded = LoadProgram(programs.puddle, "VP_STREET_PUDDLE", PUDDLE_PROGRAM) && loaded;
    glBindProgramARB(GL_VERTEX_PROGRAM_ARB, 0);
    return loaded;
}

void DeletePrograms(Programs &programs)
{
    const GLuint names[4] = {programs.bump, programs.banner, programs.rain, programs.puddle};
    glDeleteProgramsARB(4, names);
    programs = {};
}

namespace {

// --- The register combiners


// One of a stage's inputs: a register, its mapping and the components it reads.
struct Operand {
    GLenum source;
    GLenum mapping;
    GLenum component;
};

constexpr Operand Color(GLenum source)
{
    return Operand{source, GL_UNSIGNED_IDENTITY_NV, GL_RGB};
}

constexpr Operand Expanded(GLenum source)
{
    return Operand{source, GL_EXPAND_NORMAL_NV, GL_RGB};
}

constexpr Operand Alpha(GLenum source)
{
    return Operand{source, GL_UNSIGNED_IDENTITY_NV, GL_ALPHA};
}

// 1 - alpha.
constexpr Operand InvertedAlpha(GLenum source)
{
    return Operand{source, GL_UNSIGNED_INVERT_NV, GL_ALPHA};
}

// The blue component, as an alpha portion reads a dot product's result.
constexpr Operand Blue(GLenum source)
{
    return Operand{source, GL_UNSIGNED_IDENTITY_NV, GL_BLUE};
}

constexpr Operand ZERO_COLOR{GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB};
constexpr Operand ONE_COLOR{GL_ZERO, GL_UNSIGNED_INVERT_NV, GL_RGB};
constexpr Operand ZERO_ALPHA{GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_ALPHA};
constexpr Operand ONE_ALPHA{GL_ZERO, GL_UNSIGNED_INVERT_NV, GL_ALPHA};

// What a stage portion writes: A x B (or A . B), C x D (or C . D) and their sum, each to a register or GL_DISCARD_NV.
struct Outputs {
    GLenum product;
    GLenum secondProduct;
    GLenum sum;
    GLenum scale;
    bool dotProducts;
};

constexpr Outputs NO_OUTPUTS{GL_DISCARD_NV, GL_DISCARD_NV, GL_DISCARD_NV, GL_NONE, false};

// Sets a stage portion (GL_RGB or GL_ALPHA) whole: every input and output, so nothing of an earlier set-up stays.
void SetStage(int stage, GLenum portion, Operand a, Operand b, Operand c, Operand d, Outputs outputs)
{
    auto combiner = static_cast<GLenum>(GL_COMBINER0_NV + stage);
    glCombinerInputNV(combiner, portion, GL_VARIABLE_A_NV, a.source, a.mapping, a.component);
    glCombinerInputNV(combiner, portion, GL_VARIABLE_B_NV, b.source, b.mapping, b.component);
    glCombinerInputNV(combiner, portion, GL_VARIABLE_C_NV, c.source, c.mapping, c.component);
    glCombinerInputNV(combiner, portion, GL_VARIABLE_D_NV, d.source, d.mapping, d.component);
    GLboolean dots = outputs.dotProducts ? GL_TRUE : GL_FALSE;
    glCombinerOutputNV(combiner, portion, outputs.product, outputs.secondProduct, outputs.sum, outputs.scale, GL_NONE, dots, dots, GL_FALSE);
}

void SetUnusedRgb(int stage)
{
    SetStage(stage, GL_RGB, ZERO_COLOR, ZERO_COLOR, ZERO_COLOR, ZERO_COLOR, NO_OUTPUTS);
}

void SetUnusedAlpha(int stage)
{
    SetStage(stage, GL_ALPHA, ZERO_ALPHA, ZERO_ALPHA, ZERO_ALPHA, ZERO_ALPHA, NO_OUTPUTS);
}

void SetStageConstant(int stage, GLenum constant, const GLfloat value[4])
{
    glCombinerStageParameterfvNV(static_cast<GLenum>(GL_COMBINER0_NV + stage), constant, value);
}

// Stage 0 of both set-ups: spare 0 = N.L, and in alpha the lamp's falloff (1 - d^2 / range^2)^2.
void SetDiffuseDotStage(GLenum secondProduct)
{
    Outputs dots{GL_SPARE0_NV, secondProduct, GL_DISCARD_NV, GL_NONE, true};
    Operand halfVector = secondProduct == GL_DISCARD_NV ? ZERO_COLOR : Expanded(GL_PRIMARY_COLOR_NV);
    Operand normal = secondProduct == GL_DISCARD_NV ? ZERO_COLOR : Expanded(GL_TEXTURE1_ARB);
    SetStage(0, GL_RGB, Expanded(GL_TEXTURE1_ARB), Expanded(GL_TEXTURE2_ARB), normal, halfVector, dots);
    Outputs falloff{GL_SPARE0_NV, GL_DISCARD_NV, GL_DISCARD_NV, GL_NONE, false};
    SetStage(0, GL_ALPHA, InvertedAlpha(GL_PRIMARY_COLOR_NV), InvertedAlpha(GL_PRIMARY_COLOR_NV), ZERO_ALPHA, ZERO_ALPHA, falloff);
}

// The final combiner: fog x lit + (1 - fog) x fog colour, lit being B.
void SetFoggedFinalCombiner(GLenum lit, Operand e, Operand f)
{
    glFinalCombinerInputNV(GL_VARIABLE_A_NV, GL_FOG, GL_UNSIGNED_IDENTITY_NV, GL_ALPHA);
    glFinalCombinerInputNV(GL_VARIABLE_B_NV, lit, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glFinalCombinerInputNV(GL_VARIABLE_C_NV, GL_FOG, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glFinalCombinerInputNV(GL_VARIABLE_D_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glFinalCombinerInputNV(GL_VARIABLE_E_NV, e.source, e.mapping, GL_RGB);
    glFinalCombinerInputNV(GL_VARIABLE_F_NV, f.source, f.mapping, GL_RGB);
    glFinalCombinerInputNV(GL_VARIABLE_G_NV, GL_ZERO, GL_UNSIGNED_INVERT_NV, GL_ALPHA);
}

}  // namespace

void SetUpBumpCombiners(const BumpLighting &lighting, bool shadowed)
{
    glCombinerParameteriNV(GL_NUM_GENERAL_COMBINERS_NV, 8);
    glEnable(GL_PER_STAGE_CONSTANTS_NV);
    Outputs toSpare0{GL_SPARE0_NV, GL_DISCARD_NV, GL_DISCARD_NV, GL_NONE, false};
    Outputs sumToSpare0{GL_DISCARD_NV, GL_DISCARD_NV, GL_SPARE0_NV, GL_NONE, false};
    Outputs squareSpecular{GL_SPARE1_NV, GL_DISCARD_NV, GL_DISCARD_NV, GL_NONE, false};
    Operand shadow = shadowed ? Blue(GL_TEXTURE3_ARB) : ONE_ALPHA;

    // 0: N.L and N.H; the lamp's falloff.
    SetDiffuseDotStage(GL_SPARE1_NV);
    // 1: the neon light's N.L into texture 2 (the lamp's vector is used up); (N.H)^2, and falloff x the shadow map's
    // test (1 lit, 0 in shadow) into primary alpha (the lamp's distance is used up).
    Outputs neonDot{GL_TEXTURE2_ARB, GL_DISCARD_NV, GL_DISCARD_NV, GL_NONE, true};
    SetStage(1, GL_RGB, Expanded(GL_TEXTURE1_ARB), Expanded(GL_SECONDARY_COLOR_NV), ZERO_COLOR, ZERO_COLOR, neonDot);
    Outputs squareAndShadow{GL_SPARE1_NV, GL_PRIMARY_COLOR_NV, GL_DISCARD_NV, GL_NONE, false};
    SetStage(1, GL_ALPHA, Blue(GL_SPARE1_NV), Blue(GL_SPARE1_NV), Alpha(GL_SPARE0_NV), shadow, squareAndShadow);
    // 2: the neon's N.L x magenta into texture 2; the lamp's diffuse weight, a shadow taking shadowStrength of it:
    // falloff x (1 - strength) + lit falloff x strength, into spare 0 alpha.
    Outputs neonColored{GL_TEXTURE2_ARB, GL_DISCARD_NV, GL_DISCARD_NV, GL_NONE, false};
    SetStage(2, GL_RGB, Color(GL_TEXTURE2_ARB), Color(GL_CONSTANT_COLOR0_NV), ZERO_COLOR, ZERO_COLOR, neonColored);
    SetStage(2, GL_ALPHA, Alpha(GL_SPARE0_NV), Alpha(GL_CONSTANT_COLOR0_NV), Alpha(GL_PRIMARY_COLOR_NV), Alpha(GL_CONSTANT_COLOR1_NV), sumToSpare0);
    float strength = std::clamp(lighting.shadowStrength, 0.0f, 1.0f);
    const GLfloat neonAndFloor[4] = {lighting.neonColor[0], lighting.neonColor[1], lighting.neonColor[2], 1.0f - strength};
    const GLfloat lift[4] = {0.0f, 0.0f, 0.0f, strength};
    SetStageConstant(2, GL_CONSTANT_COLOR0_NV, neonAndFloor);
    SetStageConstant(2, GL_CONSTANT_COLOR1_NV, lift);
    // 3: the lamp's N.L x its weight; (N.H)^4, and the lit falloff x gloss into primary alpha.
    SetStage(3, GL_RGB, Color(GL_SPARE0_NV), Alpha(GL_SPARE0_NV), ZERO_COLOR, ZERO_COLOR, toSpare0);
    Outputs squareAndGloss{GL_SPARE1_NV, GL_PRIMARY_COLOR_NV, GL_DISCARD_NV, GL_NONE, false};
    SetStage(3, GL_ALPHA, Alpha(GL_SPARE1_NV), Alpha(GL_SPARE1_NV), Alpha(GL_PRIMARY_COLOR_NV), Alpha(GL_TEXTURE0_ARB), squareAndGloss);
    // 4: x the lamp's colour, + the neon; (N.H)^8.
    SetStage(4, GL_RGB, Color(GL_SPARE0_NV), Color(GL_CONSTANT_COLOR0_NV), Color(GL_TEXTURE2_ARB), ONE_COLOR, sumToSpare0);
    SetStageConstant(4, GL_CONSTANT_COLOR0_NV, lighting.lampColor);
    SetStage(4, GL_ALPHA, Alpha(GL_SPARE1_NV), Alpha(GL_SPARE1_NV), ZERO_ALPHA, ZERO_ALPHA, squareSpecular);
    // 5: + ambient; (N.H)^16.
    SetStage(5, GL_RGB, Color(GL_SPARE0_NV), ONE_COLOR, Color(GL_CONSTANT_COLOR0_NV), ONE_COLOR, sumToSpare0);
    SetStageConstant(5, GL_CONSTANT_COLOR0_NV, lighting.ambient);
    SetStage(5, GL_ALPHA, Alpha(GL_SPARE1_NV), Alpha(GL_SPARE1_NV), ZERO_ALPHA, ZERO_ALPHA, squareSpecular);
    // 6: x albedo, twice (light up to twice the albedo, as the lamp's pool needs); the specular power x lit falloff x
    // gloss.
    Outputs doubledToSpare0{GL_SPARE0_NV, GL_DISCARD_NV, GL_DISCARD_NV, GL_SCALE_BY_TWO_NV, false};
    SetStage(6, GL_RGB, Color(GL_SPARE0_NV), Color(GL_TEXTURE0_ARB), ZERO_COLOR, ZERO_COLOR, doubledToSpare0);
    SetStage(6, GL_ALPHA, Alpha(GL_SPARE1_NV), Alpha(GL_PRIMARY_COLOR_NV), ZERO_ALPHA, ZERO_ALPHA, squareSpecular);
    // 7: + specular x its colour.
    SetStage(7, GL_RGB, Color(GL_SPARE0_NV), ONE_COLOR, Alpha(GL_SPARE1_NV), Color(GL_CONSTANT_COLOR0_NV), sumToSpare0);
    SetStageConstant(7, GL_CONSTANT_COLOR0_NV, lighting.specularColor);
    SetUnusedAlpha(7);
    SetFoggedFinalCombiner(GL_SPARE0_NV, ZERO_COLOR, ZERO_COLOR);
}

void SetUpPuddleShaders(GLuint mask, GLuint ripples, GLuint reflection, float rippleStrength)
{
    // The texture shader: the puddle mask, no stage 1, the ripples, the reflection offset by them.
    glEnable(GL_TEXTURE_SHADER_NV);
    const GLenum operations[4] = {GL_TEXTURE_2D, GL_NONE, GL_TEXTURE_2D, GL_OFFSET_TEXTURE_2D_NV};
    const GLuint textures[4] = {mask, 0, ripples, reflection};
    for (int unit = 0; unit < 4; unit++) {
        glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + unit));
        if (textures[unit] != 0)
            glBindTexture(GL_TEXTURE_2D, textures[unit]);
        glTexEnvi(GL_TEXTURE_SHADER_NV, GL_SHADER_OPERATION_NV, operations[unit]);
    }
    glTexEnvi(GL_TEXTURE_SHADER_NV, GL_PREVIOUS_TEXTURE_INPUT_NV, GL_TEXTURE2_ARB);
    const GLfloat offsetMatrix[4] = {rippleStrength, 0.0f, 0.0f, rippleStrength};
    glTexEnvfv(GL_TEXTURE_SHADER_NV, GL_OFFSET_TEXTURE_MATRIX_NV, offsetMatrix);
    glActiveTexture(GL_TEXTURE0);

    // The combiners, two stages (one pass of the pair): the reflection tinted and weighted by wetness x the vertex's
    // reflectance plus where the street pools, for glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA): the colour is the
    // weighted reflection, added; the alpha POOL_DARKENING of the weight, how much of the stone under it the water hides.
    glCombinerParameteriNV(GL_NUM_GENERAL_COMBINERS_NV, 2);
    glEnable(GL_PER_STAGE_CONSTANTS_NV);
    Outputs toSpare0{GL_SPARE0_NV, GL_DISCARD_NV, GL_DISCARD_NV, GL_NONE, false};
    Outputs doubledSumToSpare0{GL_DISCARD_NV, GL_DISCARD_NV, GL_SPARE0_NV, GL_SCALE_BY_TWO_NV, false};
    // 0: the reflection x its tint; the weight, 2 x (wetness (the puddle mask) x primary alpha + primary blue), the
    // vertex program's halves: wetness x (0.95 + 0.65 x Fresnel) + 0.5 x pooling.
    SetStage(0, GL_RGB, Color(GL_TEXTURE3_ARB), Color(GL_CONSTANT_COLOR0_NV), ZERO_COLOR, ZERO_COLOR, toSpare0);
    SetStage(0, GL_ALPHA, Alpha(GL_TEXTURE0_ARB), Alpha(GL_PRIMARY_COLOR_NV), Blue(GL_PRIMARY_COLOR_NV), ONE_ALPHA, doubledSumToSpare0);
    static const GLfloat TINT[4] = {0.9f, 0.92f, 1.0f, 1.0f};
    SetStageConstant(0, GL_CONSTANT_COLOR0_NV, TINT);
    // 1: the reflection x the weight; the weight x POOL_DARKENING.
    SetStage(1, GL_RGB, Color(GL_SPARE0_NV), Alpha(GL_SPARE0_NV), ZERO_COLOR, ZERO_COLOR, toSpare0);
    SetStage(1, GL_ALPHA, Alpha(GL_SPARE0_NV), Alpha(GL_CONSTANT_COLOR0_NV), ZERO_ALPHA, ZERO_ALPHA, toSpare0);
    static const GLfloat POOL_DARKENING[4] = {0.0f, 0.0f, 0.0f, 0.45f};
    SetStageConstant(1, GL_CONSTANT_COLOR0_NV, POOL_DARKENING);
    // Final: the reflection fading out with the fog (it is added to the street, which has its fog already), its alpha
    // spare 0's.
    glFinalCombinerInputNV(GL_VARIABLE_A_NV, GL_FOG, GL_UNSIGNED_IDENTITY_NV, GL_ALPHA);
    glFinalCombinerInputNV(GL_VARIABLE_B_NV, GL_SPARE0_NV, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glFinalCombinerInputNV(GL_VARIABLE_C_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glFinalCombinerInputNV(GL_VARIABLE_D_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glFinalCombinerInputNV(GL_VARIABLE_E_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glFinalCombinerInputNV(GL_VARIABLE_F_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glFinalCombinerInputNV(GL_VARIABLE_G_NV, GL_SPARE0_NV, GL_UNSIGNED_IDENTITY_NV, GL_ALPHA);
    glEnable(GL_REGISTER_COMBINERS_NV);
}

void ResetShaderState()
{
    glDisable(GL_TEXTURE_SHADER_NV);
    glDisable(GL_REGISTER_COMBINERS_NV);
    glDisable(GL_PER_STAGE_CONSTANTS_NV);
    glDisable(GL_VERTEX_PROGRAM_ARB);
    for (int unit = 3; unit >= 0; unit--) {
        glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + unit));
        glDisable(GL_TEXTURE_2D);
        glDisable(GL_TEXTURE_CUBE_MAP);
    }
}

}  // namespace neon_alley
