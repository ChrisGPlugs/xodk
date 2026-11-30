// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The fixed-function state of OpenGL: lighting and materials,
// fog, texture coordinate generation, user clip planes, points, lines, polygon modes, offset and stipple, the stencil
// faces (EXT_stencil_two_side), blending, the alpha test and the logic operation, in the groups of the GL 1.5
// specification's state tables (§6.2). Positions, directions and planes are kept in eye coordinates, as GL transforms
// them when they are given. The emission is in emit/fixed_function.cpp, the entry points in api/.

#pragma once

#include <GL/gl.h>
#include <GL/glext.h>
#include <cstdint>
#include <xodk/graphics/gpu.hpp>

namespace xodk::graphics::gl {

// --- Implementation limits

inline constexpr int LIGHT_COUNT = static_cast<int>(gpu::LIGHTS);
inline constexpr int CLIP_PLANE_COUNT = 6;
inline constexpr int GENERATED_COORDINATES = 4;  // s, t, r, q
// Points and lines: the NV2A takes sizes in 1/8 pixel steps, points up to 63.875 (SET_POINT_SIZE), lines up to 63
// (SET_LINE_WIDTH).
inline constexpr float MAXIMUM_POINT_SIZE = 63.875f;
inline constexpr float MAXIMUM_LINE_WIDTH = 63.0f;
inline constexpr int STIPPLE_ROWS = 32;

// --- Lighting (tables 6.10 and 6.11)

struct LightSource {
    GLfloat ambient[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    GLfloat diffuse[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    GLfloat specular[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    GLfloat position[4] = {0.0f, 0.0f, 1.0f, 0.0f};  // eye coordinates; w 0: a directional light
    GLfloat spotDirection[3] = {0.0f, 0.0f, -1.0f};   // eye coordinates
    GLfloat spotExponent = 0.0f;
    GLfloat spotCutoff = 180.0f;                      // degrees; 180: not a spot light
    GLfloat constantAttenuation = 1.0f;
    GLfloat linearAttenuation = 0.0f;
    GLfloat quadraticAttenuation = 0.0f;
};

struct Material {
    GLfloat ambient[4] = {0.2f, 0.2f, 0.2f, 1.0f};
    GLfloat diffuse[4] = {0.8f, 0.8f, 0.8f, 1.0f};
    GLfloat specular[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    GLfloat emission[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    GLfloat shininess = 0.0f;
};

struct LightingState {
    bool enabled = false;
    bool lightEnabled[LIGHT_COUNT] = {};
    LightSource lights[LIGHT_COUNT];
    Material materials[2];  // front, back
    GLfloat modelAmbient[4] = {0.2f, 0.2f, 0.2f, 1.0f};
    bool localViewer = false;
    bool twoSide = false;
    GLenum colorControl = GL_SINGLE_COLOR;
    bool colorMaterial = false;
    GLenum colorMaterialFace = GL_FRONT_AND_BACK;
    GLenum colorMaterialParameter = GL_AMBIENT_AND_DIFFUSE;
    // GL_COLOR_SUM: without lighting, the secondary colour is added to the primary one.
    bool colorSum = false;
};

// --- Fog (table 6.9; EXT_fog_coord, NV_fog_distance)

struct FogState {
    bool enabled = false;
    GLenum mode = GL_EXP;
    GLfloat density = 1.0f;
    GLfloat start = 0.0f;
    GLfloat end = 1.0f;
    GLfloat index = 0.0f;
    GLfloat color[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    GLenum coordinateSource = GL_FRAGMENT_DEPTH;
    GLenum distanceMode = GL_EYE_PLANE_ABSOLUTE_NV;

    bool operator==(const FogState &) const = default;
};

// --- Texture coordinate generation (table 6.4), per texture unit

struct CoordinateGeneration {
    bool enabled = false;
    GLenum mode = GL_EYE_LINEAR;
    GLfloat objectPlane[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    GLfloat eyePlane[4] = {0.0f, 0.0f, 0.0f, 0.0f};  // eye coordinates
};

struct TextureGenerationUnit {
    CoordinateGeneration coordinates[GENERATED_COORDINATES];  // s, t, r, q
};

// --- Clip planes (table 6.4)

struct ClipPlaneState {
    bool enabled[CLIP_PLANE_COUNT] = {};
    GLfloat planes[CLIP_PLANE_COUNT][4] = {};  // eye coordinates
};

// --- Points, lines and polygons (tables 6.6 to 6.8; ARB_point_parameters, ARB_point_sprite)

struct PointState {
    GLfloat size = 1.0f;
    bool smooth = false;
    bool sprite = false;
    bool coordinateReplace[gpu::TEXTURE_STAGES] = {};
    GLfloat minimumSize = 0.0f;
    GLfloat maximumSize = MAXIMUM_POINT_SIZE;
    GLfloat fadeThreshold = 1.0f;
    GLfloat distanceAttenuation[3] = {1.0f, 0.0f, 0.0f};
};

struct LineState {
    GLfloat width = 1.0f;
    bool smooth = false;
    bool stipple = false;
    GLushort stipplePattern = 0xFFFF;
    GLint stippleRepeat = 1;
};

struct PolygonRasterState {
    GLenum frontMode = GL_FILL;
    GLenum backMode = GL_FILL;
    GLfloat offsetFactor = 0.0f;
    GLfloat offsetUnits = 0.0f;
    bool offsetFill = false;
    bool offsetLine = false;
    bool offsetPoint = false;
    bool smooth = false;
    bool stipple = false;
    // GL's 32 x 32 pattern as glPolygonStipple took it: four bytes per row, the first row at the window's bottom, the
    // most significant bit of each byte leftmost.
    uint8_t stipplePattern[STIPPLE_ROWS * 4];
};

// --- Fragment operations (tables 6.12 and 6.13)

struct StencilFace {
    GLenum function = GL_ALWAYS;
    GLint reference = 0;
    GLuint valueMask = ~0u;
    GLuint writeMask = ~0u;  // the front face's is StencilState::writeMask too (glClear's)
    GLenum fail = GL_KEEP;
    GLenum depthFail = GL_KEEP;
    GLenum depthPass = GL_KEEP;
};

// The stencil faces, kept as Mesa keeps them: the front face, the back face of GL 2.0's separate functions, and the back
// face of EXT_stencil_two_side, which is the back face while GL_STENCIL_TEST_TWO_SIDE_EXT is on. glStencilFunc,
// glStencilOp and glStencilMask set the first two, or the third while glActiveStencilFaceEXT's face is GL_BACK.
enum StencilSlot : int {
    STENCIL_FRONT = 0,
    STENCIL_BACK = 1,
    STENCIL_TWO_SIDE_BACK = 2,
};

struct StencilFaceState {
    StencilFace faces[3];
    bool twoSide = false;           // GL_STENCIL_TEST_TWO_SIDE_EXT
    GLenum activeFace = GL_FRONT;  // glActiveStencilFaceEXT

    // The slot back faces take.
    [[nodiscard]] int BackSlot() const
    {
        return twoSide ? STENCIL_TWO_SIDE_BACK : STENCIL_BACK;
    }
};

struct BlendState {
    GLenum sourceRgb = GL_ONE;
    GLenum destinationRgb = GL_ZERO;
    GLenum sourceAlpha = GL_ONE;
    GLenum destinationAlpha = GL_ZERO;
    GLenum equationRgb = GL_FUNC_ADD;
    GLenum equationAlpha = GL_FUNC_ADD;
    GLfloat color[4] = {0.0f, 0.0f, 0.0f, 0.0f};
};

struct AlphaTestState {
    bool enabled = false;
    GLenum function = GL_ALWAYS;
    GLfloat reference = 0.0f;
};

struct LogicOperationState {
    bool enabled = false;
    GLenum operation = GL_COPY;
};

// --- What the emitter derives and keeps between draws (emit/fixed_function.cpp)

struct FixedFunctionDerived {
    // The texture stages the clip planes use (bit n: stage n runs CLIP_PLANE).
    uint8_t clipPlaneStages = 0;
    // The stages the clip planes gave up since the clip planes were last sent, whose own state is sent again.
    uint8_t releasedClipPlaneStages = 0;
    // What the final combiner was last set up for (fog, the secondary colour added), 0xFF: not yet.
    uint8_t finalCombinerKey = 0xFF;
};

// --- All of it

struct FixedFunctionState {
    LightingState lighting;
    FogState fog;
    TextureGenerationUnit textureGeneration[gpu::TEXTURE_STAGES];
    ClipPlaneState clipPlanes;
    PointState points;
    LineState lines;
    PolygonRasterState polygons;
    StencilFaceState stencil;
    BlendState blend;
    AlphaTestState alphaTest;
    LogicOperationState logicOperation;
    bool rescaleNormal = false;
    FixedFunctionDerived derived;
};

// Sets the values GL starts with that are not every light's or unit's own default (light 0's colours, the s and t
// planes, the stipple pattern).
void InitializeFixedFunctionState(FixedFunctionState &state);

}  // namespace xodk::graphics::gl
