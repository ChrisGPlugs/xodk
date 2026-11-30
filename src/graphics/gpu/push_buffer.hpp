// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2020 Lucas Eriksson
// SPDX-FileCopyrightText: 2020-2025 Ryan Wendland
// SPDX-FileCopyrightText: 2026 XODK contributors

// The push buffer writer: PushBuffer writes the NV2A 3D class's methods at a
// cursor in the push buffer, each writer returning the PushBuffer so calls chain. Raw methods go through Method and
// Header; the typed writers below name the 3D class's methods and take its values as enums. Part of
// <xodk/graphics/gpu.hpp>; the C writers are in <xodk/graphics/gpu/push_buffer.h>.

#pragma once

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <xodk/graphics/gpu/nv2a_methods.h>

namespace xodk::graphics::gpu {

// --- The 3D class's values

// The subchannels Initialize binds the NV2A's classes to.
enum class Subchannel : uint32_t {
    THREE_D = 0,      // class 0x97, the 3D engine
    MEMORY_COPY = 2,  // class 0x39, memory to memory
    IMAGE_BLIT = 3,   // class 0x9F
    SURFACES_2D = 4,  // class 0x62
};

enum class Primitive : uint32_t {
    POINTS = NV097_SET_BEGIN_END_OP_POINTS,
    LINES = NV097_SET_BEGIN_END_OP_LINES,
    LINE_LOOP = NV097_SET_BEGIN_END_OP_LINE_LOOP,
    LINE_STRIP = NV097_SET_BEGIN_END_OP_LINE_STRIP,
    TRIANGLES = NV097_SET_BEGIN_END_OP_TRIANGLES,
    TRIANGLE_STRIP = NV097_SET_BEGIN_END_OP_TRIANGLE_STRIP,
    TRIANGLE_FAN = NV097_SET_BEGIN_END_OP_TRIANGLE_FAN,
    QUADS = NV097_SET_BEGIN_END_OP_QUADS,
    QUAD_STRIP = NV097_SET_BEGIN_END_OP_QUAD_STRIP,
    POLYGON = NV097_SET_BEGIN_END_OP_POLYGON,
};

// The comparisons of the depth, alpha and stencil tests.
enum class CompareFunction : uint32_t {
    NEVER = 0x200,
    LESS = 0x201,
    EQUAL = 0x202,
    LESS_OR_EQUAL = 0x203,
    GREATER = 0x204,
    NOT_EQUAL = 0x205,
    GREATER_OR_EQUAL = 0x206,
    ALWAYS = 0x207,
};

// The vertex attribute slots.
enum class VertexAttribute : uint32_t {
    POSITION = NV2A_VERTEX_ATTRIBUTE_POSITION,
    WEIGHT = NV2A_VERTEX_ATTRIBUTE_WEIGHT,
    NORMAL = NV2A_VERTEX_ATTRIBUTE_NORMAL,
    DIFFUSE = NV2A_VERTEX_ATTRIBUTE_DIFFUSE,
    SPECULAR = NV2A_VERTEX_ATTRIBUTE_SPECULAR,
    FOG = NV2A_VERTEX_ATTRIBUTE_FOG,
    POINT_SIZE = NV2A_VERTEX_ATTRIBUTE_POINT_SIZE,
    BACK_DIFFUSE = NV2A_VERTEX_ATTRIBUTE_BACK_DIFFUSE,
    BACK_SPECULAR = NV2A_VERTEX_ATTRIBUTE_BACK_SPECULAR,
    TEXTURE0 = NV2A_VERTEX_ATTRIBUTE_TEXTURE0,
    TEXTURE1 = NV2A_VERTEX_ATTRIBUTE_TEXTURE1,
    TEXTURE2 = NV2A_VERTEX_ATTRIBUTE_TEXTURE2,
    TEXTURE3 = NV2A_VERTEX_ATTRIBUTE_TEXTURE3,
};

// A vertex array's component type. Bytes as a colour are BGRA (Direct3D order) or RGBA (OpenGL order).
enum class VertexFormat : uint32_t {
    UNSIGNED_BYTE_D3D = NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_D3D,
    FLOAT = NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_F,
    UNSIGNED_BYTE_OGL = NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_OGL,
    SHORT = NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_S32K,
};

// The vertex pipeline: fixed function or a vertex program; a program's constants in the user range or all of them.
enum class TransformMode : uint32_t {
    FIXED = NV097_SET_TRANSFORM_EXECUTION_MODE_MODE_FIXED,
    PROGRAM = NV097_SET_TRANSFORM_EXECUTION_MODE_MODE_PROGRAM,
};

enum class TransformRange : uint32_t {
    USER = 0,
    PRIVATE = 1,
};

// Vertex blending: the number of model-view matrices, and whether the last weight is the vertex's or one minus the
// others.
enum class SkinMode : uint32_t {
    OFF = NV097_SET_SKIN_MODE_OFF,
    TWO_MATRICES_LAST_WEIGHT_IMPLIED = NV097_SET_SKIN_MODE_2G,
    TWO_MATRICES = NV097_SET_SKIN_MODE_2,
    THREE_MATRICES_LAST_WEIGHT_IMPLIED = NV097_SET_SKIN_MODE_3G,
    THREE_MATRICES = NV097_SET_SKIN_MODE_3,
    FOUR_MATRICES_LAST_WEIGHT_IMPLIED = NV097_SET_SKIN_MODE_4G,
    FOUR_MATRICES = NV097_SET_SKIN_MODE_4,
};

// What ClearSurface clears (combine with |).
inline constexpr uint32_t CLEAR_DEPTH = NV097_CLEAR_SURFACE_Z;
inline constexpr uint32_t CLEAR_STENCIL = NV097_CLEAR_SURFACE_STENCIL;
inline constexpr uint32_t CLEAR_COLOR = NV097_CLEAR_SURFACE_COLOR;
inline constexpr uint32_t CLEAR_RED = NV097_CLEAR_SURFACE_R;
inline constexpr uint32_t CLEAR_GREEN = NV097_CLEAR_SURFACE_G;
inline constexpr uint32_t CLEAR_BLUE = NV097_CLEAR_SURFACE_B;
inline constexpr uint32_t CLEAR_ALPHA = NV097_CLEAR_SURFACE_A;

// The colour channels SetColorMask writes (combine with |).
inline constexpr uint32_t COLOR_MASK_BLUE = NV097_SET_COLOR_MASK_BLUE_WRITE_ENABLE;
inline constexpr uint32_t COLOR_MASK_GREEN = NV097_SET_COLOR_MASK_GREEN_WRITE_ENABLE;
inline constexpr uint32_t COLOR_MASK_RED = NV097_SET_COLOR_MASK_RED_WRITE_ENABLE;
inline constexpr uint32_t COLOR_MASK_ALPHA = NV097_SET_COLOR_MASK_ALPHA_WRITE_ENABLE;

enum class TextureAddress : uint32_t {
    WRAP = NV097_SET_TEXTURE_ADDRESS_WRAP,
    MIRROR = NV097_SET_TEXTURE_ADDRESS_MIRROR,
    CLAMP_TO_EDGE = NV097_SET_TEXTURE_ADDRESS_CLAMP_TO_EDGE,
    CLAMP_TO_BORDER = NV097_SET_TEXTURE_ADDRESS_BORDER,
    CLAMP = NV097_SET_TEXTURE_ADDRESS_CLAMP_OGL,
};

// The source and destination blend factors (both take these values).
enum class BlendFactor : uint32_t {
    ZERO = NV097_SET_BLEND_FUNC_SFACTOR_V_ZERO,
    ONE = NV097_SET_BLEND_FUNC_SFACTOR_V_ONE,
    SOURCE_COLOR = NV097_SET_BLEND_FUNC_SFACTOR_V_SRC_COLOR,
    ONE_MINUS_SOURCE_COLOR = NV097_SET_BLEND_FUNC_SFACTOR_V_ONE_MINUS_SRC_COLOR,
    SOURCE_ALPHA = NV097_SET_BLEND_FUNC_SFACTOR_V_SRC_ALPHA,
    ONE_MINUS_SOURCE_ALPHA = NV097_SET_BLEND_FUNC_SFACTOR_V_ONE_MINUS_SRC_ALPHA,
    DESTINATION_ALPHA = NV097_SET_BLEND_FUNC_SFACTOR_V_DST_ALPHA,
    ONE_MINUS_DESTINATION_ALPHA = NV097_SET_BLEND_FUNC_SFACTOR_V_ONE_MINUS_DST_ALPHA,
    DESTINATION_COLOR = NV097_SET_BLEND_FUNC_SFACTOR_V_DST_COLOR,
    ONE_MINUS_DESTINATION_COLOR = NV097_SET_BLEND_FUNC_SFACTOR_V_ONE_MINUS_DST_COLOR,
    SOURCE_ALPHA_SATURATE = NV097_SET_BLEND_FUNC_SFACTOR_V_SRC_ALPHA_SATURATE,
    CONSTANT_COLOR = NV097_SET_BLEND_FUNC_SFACTOR_V_CONSTANT_COLOR,
    ONE_MINUS_CONSTANT_COLOR = NV097_SET_BLEND_FUNC_SFACTOR_V_ONE_MINUS_CONSTANT_COLOR,
    CONSTANT_ALPHA = NV097_SET_BLEND_FUNC_SFACTOR_V_CONSTANT_ALPHA,
    ONE_MINUS_CONSTANT_ALPHA = NV097_SET_BLEND_FUNC_SFACTOR_V_ONE_MINUS_CONSTANT_ALPHA,
};

enum class BlendEquation : uint32_t {
    ADD = NV097_SET_BLEND_EQUATION_V_FUNC_ADD,
    SUBTRACT = NV097_SET_BLEND_EQUATION_V_FUNC_SUBTRACT,
    REVERSE_SUBTRACT = NV097_SET_BLEND_EQUATION_V_FUNC_REVERSE_SUBTRACT,
    MIN = NV097_SET_BLEND_EQUATION_V_MIN,
    MAX = NV097_SET_BLEND_EQUATION_V_MAX,
    ADD_SIGNED = NV097_SET_BLEND_EQUATION_V_FUNC_ADD_SIGNED,
    REVERSE_SUBTRACT_SIGNED = NV097_SET_BLEND_EQUATION_V_FUNC_REVERSE_SUBTRACT_SIGNED,
};

enum class PolygonMode : uint32_t {
    POINT = NV097_SET_FRONT_POLYGON_MODE_V_POINT,
    LINE = NV097_SET_FRONT_POLYGON_MODE_V_LINE,
    FILL = NV097_SET_FRONT_POLYGON_MODE_V_FILL,
};

enum class CullFace : uint32_t {
    FRONT = NV097_SET_CULL_FACE_V_FRONT,
    BACK = NV097_SET_CULL_FACE_V_BACK,
    FRONT_AND_BACK = NV097_SET_CULL_FACE_V_FRONT_AND_BACK,
};

enum class FrontFace : uint32_t {
    CLOCKWISE = NV097_SET_FRONT_FACE_V_CW,
    COUNTER_CLOCKWISE = NV097_SET_FRONT_FACE_V_CCW,
};

// How a texture coordinate is generated (per coordinate, SetTextureGeneration).
enum class TextureGeneration : uint32_t {
    DISABLE = NV097_SET_TEXGEN_S_DISABLE,
    EYE_LINEAR = NV097_SET_TEXGEN_S_EYE_LINEAR,
    OBJECT_LINEAR = NV097_SET_TEXGEN_S_OBJECT_LINEAR,
    SPHERE_MAP = NV097_SET_TEXGEN_S_SPHERE_MAP,
    REFLECTION_MAP = NV097_SET_TEXGEN_S_REFLECTION_MAP,
    NORMAL_MAP = NV097_SET_TEXGEN_S_NORMAL_MAP,
};

// The texture coordinate SetTextureGeneration sets.
enum class TextureCoordinate : uint32_t {
    S = 0,
    T = 1,
    R = 2,
    Q = 3,
};

// Where the fog factor comes from, and how it falls off.
enum class FogSource : uint32_t {
    SPECULAR_ALPHA = NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA,
    RADIAL = NV097_SET_FOG_GEN_MODE_V_RADIAL,
    PLANAR = NV097_SET_FOG_GEN_MODE_V_PLANAR,
    ABSOLUTE_PLANAR = NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR,
    FOG_COORDINATE = NV097_SET_FOG_GEN_MODE_V_FOG_X,
};

enum class FogMode : uint32_t {
    LINEAR = NV097_SET_FOG_MODE_V_LINEAR,
    EXPONENTIAL = NV097_SET_FOG_MODE_V_EXP,
    EXPONENTIAL_SQUARED = NV097_SET_FOG_MODE_V_EXP2,
    EXPONENTIAL_ABSOLUTE = NV097_SET_FOG_MODE_V_EXP_ABS,
    EXPONENTIAL_SQUARED_ABSOLUTE = NV097_SET_FOG_MODE_V_EXP2_ABS,
    LINEAR_ABSOLUTE = NV097_SET_FOG_MODE_V_LINEAR_ABS,
};

enum class BorderSource : uint32_t {
    TEXTURE = NV097_SET_TEXTURE_FORMAT_BORDER_SOURCE_TEXTURE,
    COLOR = NV097_SET_TEXTURE_FORMAT_BORDER_SOURCE_COLOR,
};

// Texture formats: swizzled (power-of-two, the GPU's tiled order), compressed (DXT), or linear (any size, pitched).
enum class TextureFormat : uint32_t {
    Y8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_Y8,
    AY8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_AY8,
    A1R5G5B5_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A1R5G5B5,
    X1R5G5B5_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_X1R5G5B5,
    A4R4G4B4_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A4R4G4B4,
    R5G6B5_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_R5G6B5,
    A8R8G8B8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8,
    X8R8G8B8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_X8R8G8B8,
    DXT1 = NV097_SET_TEXTURE_FORMAT_COLOR_L_DXT1_A1R5G5B5,
    DXT3 = NV097_SET_TEXTURE_FORMAT_COLOR_L_DXT23_A8R8G8B8,
    DXT5 = NV097_SET_TEXTURE_FORMAT_COLOR_L_DXT45_A8R8G8B8,
    A1R5G5B5 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A1R5G5B5,
    R5G6B5 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_R5G6B5,
    A8R8G8B8 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8,
    Y8 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_Y8,
    A8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8,
    A8Y8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8Y8,
    AY8 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_AY8,
    X1R5G5B5 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_X1R5G5B5,
    A4R4G4B4 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A4R4G4B4,
    X8R8G8B8 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_X8R8G8B8,
    A8 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8,
    A8Y8 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8Y8,
    R6G5B5_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_R6G5B5,
    G8B8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_G8B8,
    R8B8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_R8B8,
    Y16 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_Y16,
    Y16_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_Y16,
    // Depth buffers as textures: sampled in a 2D or 3D projective stage, each texel is compared with the coordinate r
    // divided by q (in the depth buffer's units: 0 to 0xFFFF or 0xFFFFFF) by NV097_SET_SHADOW_COMPARE_FUNC's function,
    // giving 1 or 0 in every channel.
    DEPTH_Y16_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_DEPTH_Y16_FIXED,
    DEPTH_X8_Y24_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_DEPTH_X8_Y24_FIXED,
    DEPTH_Y16 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_DEPTH_Y16_FIXED,
    DEPTH_X8_Y24 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_DEPTH_X8_Y24_FIXED,
    A8B8G8R8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8B8G8R8,
    R8G8B8A8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_R8G8B8A8,
    A8B8G8R8 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8B8G8R8,
    B8G8R8A8 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_B8G8R8A8,
    R8G8B8A8 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_R8G8B8A8,
    B8G8R8A8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_B8G8R8A8,
    // Two channels: G8B8 (blue in the low byte, green in the high one), and two 16-bit ones (NV_texture_shader's HILO).
    G8B8 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_G8B8,
    YB16YA16_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_YB_16_YA_16,
    YB16YA16 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_YB16YA16,
    // 8-bit indices into a palette of A8R8G8B8 colours (SetTexturePalette).
    I8_A8R8G8B8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_I8_A8R8G8B8,
    // Packed YUV 4:2:2: YUY2 (Y0 U Y1 V) and UYVY (U Y0 V Y1), linear only. The texture unit converts them to RGB (BT.601,
    // limited range) only while SetControl0's YCbCr conversion is on; otherwise they sample as red = Y, green = Cb, blue = Cr.
    YUY2 = NV097_SET_TEXTURE_FORMAT_COLOR_LC_IMAGE_CR8YB8CB8YA8,
    UYVY = NV097_SET_TEXTURE_FORMAT_COLOR_LC_IMAGE_YB8CR8YA8CB8,
};

enum class PaletteLength : uint32_t {
    ENTRIES_256 = NV097_SET_TEXTURE_PALETTE_LENGTH_256,
    ENTRIES_128 = NV097_SET_TEXTURE_PALETTE_LENGTH_128,
    ENTRIES_64 = NV097_SET_TEXTURE_PALETTE_LENGTH_64,
    ENTRIES_32 = NV097_SET_TEXTURE_PALETTE_LENGTH_32,
};

enum class ConvolutionKernel : uint32_t {
    QUINCUNX = NV097_SET_TEXTURE_FILTER_CONVOLUTION_KERNEL_QUINCUNX,
    GAUSSIAN_3 = NV097_SET_TEXTURE_FILTER_CONVOLUTION_KERNEL_GAUSSIAN_3,
};

// A texture filter (magnification takes the first two). Within a level: nearest or linear; between mipmap levels: the
// nearest level or both.
enum class TextureFilter : uint32_t {
    NEAREST = NV097_SET_TEXTURE_FILTER_MIN_BOX_LOD0,
    LINEAR = NV097_SET_TEXTURE_FILTER_MIN_TENT_LOD0,
    NEAREST_MIPMAP_NEAREST = NV097_SET_TEXTURE_FILTER_MIN_BOX_NEARESTLOD,
    LINEAR_MIPMAP_NEAREST = NV097_SET_TEXTURE_FILTER_MIN_TENT_NEARESTLOD,
    NEAREST_MIPMAP_LINEAR = NV097_SET_TEXTURE_FILTER_MIN_BOX_TENT_LOD,
    LINEAR_MIPMAP_LINEAR = NV097_SET_TEXTURE_FILTER_MIN_TENT_TENT_LOD,
    // The convolution filter of level 0 (the kernel SetTextureFilter names), as a minification and a magnification
    // filter: what reduces a multisampled target's samples to pixels.
    MINIFY_CONVOLUTION = NV097_SET_TEXTURE_FILTER_MIN_CONVOLUTION_2D_LOD0,
    MAGNIFY_CONVOLUTION = NV097_SET_TEXTURE_FILTER_MAG_CONVOLUTION_2D_LOD0,
};

enum class StencilOperation : uint32_t {
    KEEP = NV097_SET_STENCIL_OP_V_KEEP,
    ZERO = NV097_SET_STENCIL_OP_V_ZERO,
    REPLACE = NV097_SET_STENCIL_OP_V_REPLACE,
    INCREMENT_SATURATE = NV097_SET_STENCIL_OP_V_INCRSAT,
    DECREMENT_SATURATE = NV097_SET_STENCIL_OP_V_DECRSAT,
    INVERT = NV097_SET_STENCIL_OP_V_INVERT,
    INCREMENT = NV097_SET_STENCIL_OP_V_INCR,
    DECREMENT = NV097_SET_STENCIL_OP_V_DECR,
};

enum class LightType : uint32_t {
    OFF = NV097_SET_LIGHT_ENABLE_MASK_LIGHT0_OFF,
    DIRECTIONAL = NV097_SET_LIGHT_ENABLE_MASK_LIGHT0_INFINITE,  // an infinite (directional) light; INFINITE is a Win32 macro
    LOCAL = NV097_SET_LIGHT_ENABLE_MASK_LIGHT0_LOCAL,
    SPOT = NV097_SET_LIGHT_ENABLE_MASK_LIGHT0_SPOT,
};

enum class ShadeModel : uint32_t {
    FLAT = NV097_SET_SHADE_MODEL_FLAT,
    SMOOTH = NV097_SET_SHADE_MODEL_SMOOTH,
};

// Where a lighting colour comes from: the material, or a vertex colour.
enum class MaterialSource : uint32_t {
    MATERIAL = 0,
    VERTEX_DIFFUSE = 1,
    VERTEX_SPECULAR = 2,
};

// The colour sources of SetColorMaterial, front and back.
struct ColorMaterial {
    MaterialSource emission;
    MaterialSource ambient;
    MaterialSource diffuse;
    MaterialSource specular;
    MaterialSource backEmission;
    MaterialSource backAmbient;
    MaterialSource backDiffuse;
    MaterialSource backSpecular;
};

inline constexpr uint32_t TEXTURE_STAGES = 4;
inline constexpr uint32_t MODEL_VIEW_MATRICES = 4;
inline constexpr uint32_t LIGHTS = 8;
// The most vertex program instructions or constant vectors one method takes.
inline constexpr uint32_t PROGRAM_WORDS_PER_METHOD = 8;
// The vertex indices a draw names stay below this: the NV2A rejects a DRAW_ARRAYS start index above 0xFFFF.
// A draw of vertices further on moves the vertex array offsets to them and starts at index 0 again.
inline constexpr uint32_t VERTEX_INDEX_LIMIT = 0x10000;

// One vertex program instruction (four words).
struct ProgramInstruction {
    uint32_t words[4];
};

// value placed in the bit field mask covers.
[[nodiscard]] constexpr uint32_t Field(uint32_t mask, uint32_t value)
{
    return (value << __builtin_ctz(mask)) & mask;
}

[[nodiscard]] constexpr uint32_t MethodHeader(Subchannel subchannel, uint32_t method, uint32_t count)
{
    return (count << 18) | (static_cast<uint32_t>(subchannel) << 13) | method;
}

// Makes the parameters of method all go to method (an array method such as NV097_INLINE_ARRAY or NV097_DRAW_ARRAYS),
// where they would otherwise go to the following methods.
[[nodiscard]] constexpr uint32_t SameMethod(uint32_t method)
{
    return 0x40000000 | method;
}

// --- The writer

class PushBuffer {
public:
    explicit PushBuffer(uint32_t *start)
        : cursor(start)
    {
    }

    [[nodiscard]] uint32_t *Cursor() const
    {
        return cursor;
    }

    // --- Raw methods

    // A method header for count parameters; the parameters follow with Word and Float.
    PushBuffer &Header(uint32_t method, uint32_t count, Subchannel subchannel = Subchannel::THREE_D)
    {
        *cursor++ = MethodHeader(subchannel, method, count);
        return *this;
    }

    PushBuffer &Word(uint32_t value)
    {
        *cursor++ = value;
        return *this;
    }

    PushBuffer &Float(float value)
    {
        uint32_t bits;
        memcpy(&bits, &value, sizeof(bits));
        return Word(bits);
    }

    // count parameters at once, after a Header.
    PushBuffer &Words(const uint32_t *values, uint32_t count)
    {
        memcpy(cursor, values, count * sizeof(uint32_t));
        cursor += count;
        return *this;
    }

    // method with one parameter, or with several (each to the next method number, unless SameMethod).
    PushBuffer &Method(uint32_t method, uint32_t value)
    {
        return Header(method, 1).Word(value);
    }

    PushBuffer &Method(uint32_t method, std::initializer_list<uint32_t> values)
    {
        Header(method, static_cast<uint32_t>(values.size()));
        for (uint32_t value : values)
            Word(value);
        return *this;
    }

    PushBuffer &MethodFloats(uint32_t method, std::initializer_list<float> values)
    {
        Header(method, static_cast<uint32_t>(values.size()));
        for (float value : values)
            Float(value);
        return *this;
    }

    PushBuffer &MethodOn(Subchannel subchannel, uint32_t method, uint32_t value)
    {
        return Header(method, 1, subchannel).Word(value);
    }

    PushBuffer &MethodOn(Subchannel subchannel, uint32_t method, std::initializer_list<uint32_t> values)
    {
        Header(method, static_cast<uint32_t>(values.size()), subchannel);
        for (uint32_t value : values)
            Word(value);
        return *this;
    }

    // A 4 x 4 matrix (16 floats, row after row) as it is, transposed, or its first three rows.
    PushBuffer &Matrix4x4(uint32_t method, const float matrix[16])
    {
        Header(method, 16);
        return Floats(matrix, 16);
    }

    PushBuffer &Matrix4x4Transposed(uint32_t method, const float matrix[16])
    {
        Header(method, 16);
        for (int column = 0; column < 4; column++) {
            for (int row = 0; row < 4; row++)
                Float(matrix[row * 4 + column]);
        }
        return *this;
    }

    PushBuffer &Matrix4x3(uint32_t method, const float matrix[16])
    {
        Header(method, 12);
        return Floats(matrix, 12);
    }

    // --- Drawing

    // Starts a primitive; vertices or array draws follow, then End.
    PushBuffer &Begin(Primitive primitive)
    {
        return Method(NV097_SET_BEGIN_END, static_cast<uint32_t>(primitive));
    }

    PushBuffer &End()
    {
        return Method(NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
    }

    // Draws count (1 to 256) vertices of the vertex arrays from start on, all below VERTEX_INDEX_LIMIT.
    PushBuffer &DrawArrays(uint32_t start, uint32_t count)
    {
        assert(count >= 1 && count <= 256 && start + count <= VERTEX_INDEX_LIMIT);
        return Method(SameMethod(NV097_DRAW_ARRAYS), Field(NV097_DRAW_ARRAYS_COUNT, count - 1) | Field(NV097_DRAW_ARRAYS_START_INDEX, start));
    }

    // Draws the vertices of the vertex arrays the indices name (below VERTEX_INDEX_LIMIT); 16-bit indices go two to a
    // word, so count is even.
    PushBuffer &Elements16(const uint16_t *indices, uint32_t count)
    {
        assert(count % 2 == 0);
        Header(SameMethod(NV097_ARRAY_ELEMENT16), count / 2);
        memcpy(cursor, indices, count * sizeof(uint16_t));
        cursor += count / 2;
        return *this;
    }

    PushBuffer &Elements32(const uint32_t *indices, uint32_t count)
    {
        Header(SameMethod(NV097_ARRAY_ELEMENT32), count);
        memcpy(cursor, indices, count * sizeof(uint32_t));
        cursor += count;
        return *this;
    }

    // One vertex's position, which also emits the vertex with the attributes set before it.
    PushBuffer &Vertex(float x, float y, float z)
    {
        return MethodFloats(NV097_SET_VERTEX3F, {x, y, z});
    }

    PushBuffer &Vertex(float x, float y, float z, float w)
    {
        return MethodFloats(NV097_SET_VERTEX4F, {x, y, z, w});
    }

    // An attribute of the next vertex, as two or four floats, two or four shorts, or four bytes.
    PushBuffer &SetVertexData(VertexAttribute attribute, float x, float y)
    {
        return MethodFloats(NV097_SET_VERTEX_DATA2F_M + Index(attribute) * 8, {x, y});
    }

    PushBuffer &SetVertexData(VertexAttribute attribute, float x, float y, float z, float w)
    {
        return MethodFloats(NV097_SET_VERTEX_DATA4F_M + Index(attribute) * 16, {x, y, z, w});
    }

    PushBuffer &SetVertexData(VertexAttribute attribute, int16_t x, int16_t y)
    {
        return Method(NV097_SET_VERTEX_DATA2S + Index(attribute) * 4, PackShorts(x, y));
    }

    PushBuffer &SetVertexData(VertexAttribute attribute, int16_t x, int16_t y, int16_t z, int16_t w)
    {
        return Method(NV097_SET_VERTEX_DATA4S_M + Index(attribute) * 8, {PackShorts(x, y), PackShorts(z, w)});
    }

    PushBuffer &SetVertexData(VertexAttribute attribute, uint8_t x, uint8_t y, uint8_t z, uint8_t w)
    {
        uint32_t packed = (static_cast<uint32_t>(w) << 24) | (static_cast<uint32_t>(z) << 16) | (static_cast<uint32_t>(y) << 8) | x;
        return Method(NV097_SET_VERTEX_DATA4UB + Index(attribute) * 4, packed);
    }

    // The next vertex's diffuse colour, and its texture coordinates of a stage.
    PushBuffer &SetColor(float red, float green, float blue, float alpha = 1.0f)
    {
        return SetVertexData(VertexAttribute::DIFFUSE, red, green, blue, alpha);
    }

    PushBuffer &SetColor(uint8_t red, uint8_t green, uint8_t blue, uint8_t alpha)
    {
        return SetVertexData(VertexAttribute::DIFFUSE, red, green, blue, alpha);
    }

    PushBuffer &SetTextureCoordinates(uint32_t stage, float s, float t, float r)
    {
        auto attribute = static_cast<VertexAttribute>(static_cast<uint32_t>(VertexAttribute::TEXTURE0) + stage);
        return SetVertexData(attribute, s, t, r, 1.0f);
    }

    // A vertex array: components of format, size of them a vertex, stride bytes apart, at physicalAddress.
    PushBuffer &SetVertexArrayFormat(VertexAttribute attribute, VertexFormat format, uint32_t size, uint32_t stride)
    {
        uint32_t value = Field(NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE, static_cast<uint32_t>(format))
                         | Field(NV097_SET_VERTEX_DATA_ARRAY_FORMAT_SIZE, size) | Field(NV097_SET_VERTEX_DATA_ARRAY_FORMAT_STRIDE, stride);
        return Method(NV097_SET_VERTEX_DATA_ARRAY_FORMAT + Index(attribute) * 4, value);
    }

    PushBuffer &SetVertexArrayOffset(VertexAttribute attribute, uint32_t physicalAddress)
    {
        return Method(NV097_SET_VERTEX_DATA_ARRAY_OFFSET + Index(attribute) * 4, physicalAddress);
    }

    PushBuffer &SetEdgeFlagEnabled(bool enabled)
    {
        return Method(NV097_SET_EDGE_FLAG, Boolean(enabled));
    }

    // --- Engine control

    PushBuffer &NoOperation(uint32_t parameter = 0)
    {
        return Method(NV097_NO_OPERATION, parameter);
    }

    PushBuffer &WaitForIdle()
    {
        return Method(NV097_WAIT_FOR_IDLE, 0);
    }

    // Binds an object to the 3D subchannel by its handle.
    PushBuffer &SetObject(uint32_t handle)
    {
        return Method(NV097_SET_OBJECT, handle);
    }

    // --- Clearing

    // Clears the clear rectangle of the surfaces flags name (CLEAR_...).
    PushBuffer &ClearSurface(uint32_t flags)
    {
        return Method(NV097_CLEAR_SURFACE, flags);
    }

    // The clear rectangle: pixels first to last - 1, horizontally and vertically.
    PushBuffer &SetClearRectangleHorizontal(uint32_t first, uint32_t end)
    {
        return Method(NV097_SET_CLEAR_RECT_HORIZONTAL, ((end - 1) << 16) | first);
    }

    PushBuffer &SetClearRectangleVertical(uint32_t first, uint32_t end)
    {
        return Method(NV097_SET_CLEAR_RECT_VERTICAL, ((end - 1) << 16) | first);
    }

    PushBuffer &SetColorClearValue(uint32_t color)
    {
        return Method(NV097_SET_COLOR_CLEAR_VALUE, color);
    }

    PushBuffer &SetDepthStencilClearValue(uint32_t value)
    {
        return Method(NV097_SET_ZSTENCIL_CLEAR_VALUE, value);
    }

    // --- Viewport and clipping

    PushBuffer &SetViewportOffset(float x, float y, float z, float w)
    {
        return MethodFloats(NV097_SET_VIEWPORT_OFFSET, {x, y, z, w});
    }

    PushBuffer &SetViewportScale(float x, float y, float z, float w)
    {
        return MethodFloats(NV097_SET_VIEWPORT_SCALE, {x, y, z, w});
    }

    // The depth range, in the depth buffer's units.
    PushBuffer &SetClipMin(float zNear)
    {
        return MethodFloats(NV097_SET_CLIP_MIN, {zNear});
    }

    PushBuffer &SetClipMax(float zFar)
    {
        return MethodFloats(NV097_SET_CLIP_MAX, {zFar});
    }

    // The scissor rectangle; inclusive keeps the pixels inside it, otherwise those outside.
    PushBuffer &SetScissorRectangle(bool inclusive, uint32_t x, uint32_t y, uint32_t width, uint32_t height)
    {
        return Method(NV097_SET_WINDOW_CLIP_TYPE, Boolean(inclusive))
            .Method(NV097_SET_WINDOW_CLIP_HORIZONTAL, ((x + width) << 16) | x)
            .Method(NV097_SET_WINDOW_CLIP_VERTICAL, ((y + height) << 16) | y);
    }

    // --- Rasterisation and tests

    // CONTROL0: stencil writes, a floating-point depth buffer, perspective-correct (W) depth, perspective-correct texturing,
    // and whether YUY2 and UYVY textures are converted to RGB when sampled. SetRenderTarget sets it to
    // stencil writes, W depth and perspective-correct texturing, without the conversion.
    PushBuffer &SetControl0(bool stencilWrite, bool floatDepth, bool perspectiveDepth, bool perspectiveTexturing, bool convertYCbCr)
    {
        uint32_t value = (stencilWrite ? NV097_SET_CONTROL0_STENCIL_WRITE_ENABLE : 0) | (floatDepth ? NV097_SET_CONTROL0_Z_FORMAT_FLOAT : 0)
                         | (perspectiveDepth ? NV097_SET_CONTROL0_Z_PERSPECTIVE_ENABLE : 0)
                         | (perspectiveTexturing ? NV097_SET_CONTROL0_TEXTURE_PERSPECTIVE_ENABLE : 0)
                         | (convertYCbCr ? NV097_SET_CONTROL0_COLOR_SPACE_CONVERT_CRYCB_TO_RGB : 0);
        return Method(NV097_SET_CONTROL0, value);
    }

    PushBuffer &SetAlphaTestEnabled(bool enabled)
    {
        return Method(NV097_SET_ALPHA_TEST_ENABLE, Boolean(enabled));
    }

    PushBuffer &SetAlphaFunction(CompareFunction function)
    {
        return Method(NV097_SET_ALPHA_FUNC, static_cast<uint32_t>(function));
    }

    PushBuffer &SetAlphaReference(uint8_t reference)
    {
        return Method(NV097_SET_ALPHA_REF, reference);
    }

    PushBuffer &SetBlendEnabled(bool enabled)
    {
        return Method(NV097_SET_BLEND_ENABLE, Boolean(enabled));
    }

    PushBuffer &SetBlendSourceFactor(BlendFactor factor)
    {
        return Method(NV097_SET_BLEND_FUNC_SFACTOR, static_cast<uint32_t>(factor));
    }

    PushBuffer &SetBlendDestinationFactor(BlendFactor factor)
    {
        return Method(NV097_SET_BLEND_FUNC_DFACTOR, static_cast<uint32_t>(factor));
    }

    PushBuffer &SetBlendEquation(BlendEquation equation)
    {
        return Method(NV097_SET_BLEND_EQUATION, static_cast<uint32_t>(equation));
    }

    PushBuffer &SetCullFaceEnabled(bool enabled)
    {
        return Method(NV097_SET_CULL_FACE_ENABLE, Boolean(enabled));
    }

    PushBuffer &SetCullFace(CullFace face)
    {
        return Method(NV097_SET_CULL_FACE, static_cast<uint32_t>(face));
    }

    PushBuffer &SetFrontFace(FrontFace face)
    {
        return Method(NV097_SET_FRONT_FACE, static_cast<uint32_t>(face));
    }

    PushBuffer &SetFrontPolygonMode(PolygonMode mode)
    {
        return Method(NV097_SET_FRONT_POLYGON_MODE, static_cast<uint32_t>(mode));
    }

    PushBuffer &SetBackPolygonMode(PolygonMode mode)
    {
        return Method(NV097_SET_BACK_POLYGON_MODE, static_cast<uint32_t>(mode));
    }

    PushBuffer &SetDepthTestEnabled(bool enabled)
    {
        return Method(NV097_SET_DEPTH_TEST_ENABLE, Boolean(enabled));
    }

    PushBuffer &SetDepthFunction(CompareFunction function)
    {
        return Method(NV097_SET_DEPTH_FUNC, static_cast<uint32_t>(function));
    }

    // Whether depth is written.
    PushBuffer &SetDepthMask(bool writeDepth)
    {
        return Method(NV097_SET_DEPTH_MASK, Boolean(writeDepth));
    }

    // The colour channels written (COLOR_MASK_...).
    PushBuffer &SetColorMask(uint32_t channels)
    {
        return Method(NV097_SET_COLOR_MASK, channels);
    }

    PushBuffer &SetDitherEnabled(bool enabled)
    {
        return Method(NV097_SET_DITHER_ENABLE, Boolean(enabled));
    }

    PushBuffer &SetShadeModel(ShadeModel model)
    {
        return Method(NV097_SET_SHADE_MODEL, static_cast<uint32_t>(model));
    }

    PushBuffer &SetStencilTestEnabled(bool enabled)
    {
        return Method(NV097_SET_STENCIL_TEST_ENABLE, Boolean(enabled));
    }

    PushBuffer &SetStencilFunction(CompareFunction function)
    {
        return Method(NV097_SET_STENCIL_FUNC, static_cast<uint32_t>(function));
    }

    PushBuffer &SetStencilReference(uint32_t reference)
    {
        return Method(NV097_SET_STENCIL_FUNC_REF, reference);
    }

    // The bits the stencil test compares, and the bits it writes.
    PushBuffer &SetStencilFunctionMask(uint32_t mask)
    {
        return Method(NV097_SET_STENCIL_FUNC_MASK, mask);
    }

    PushBuffer &SetStencilWriteMask(uint32_t mask)
    {
        return Method(NV097_SET_STENCIL_MASK, mask);
    }

    // The stencil operation when the stencil test fails, when it passes and the depth test fails, and when both pass.
    PushBuffer &SetStencilOperationFail(StencilOperation operation)
    {
        return Method(NV097_SET_STENCIL_OP_FAIL, static_cast<uint32_t>(operation));
    }

    PushBuffer &SetStencilOperationDepthFail(StencilOperation operation)
    {
        return Method(NV097_SET_STENCIL_OP_ZFAIL, static_cast<uint32_t>(operation));
    }

    PushBuffer &SetStencilOperationPass(StencilOperation operation)
    {
        return Method(NV097_SET_STENCIL_OP_ZPASS, static_cast<uint32_t>(operation));
    }

    // --- Fog

    PushBuffer &SetFogEnabled(bool enabled)
    {
        return Method(NV097_SET_FOG_ENABLE, Boolean(enabled));
    }

    PushBuffer &SetFogMode(FogMode mode)
    {
        return Method(NV097_SET_FOG_MODE, static_cast<uint32_t>(mode));
    }

    PushBuffer &SetFogSource(FogSource source)
    {
        return Method(NV097_SET_FOG_GEN_MODE, static_cast<uint32_t>(source));
    }

    PushBuffer &SetFogColor(uint32_t color)
    {
        return Method(NV097_SET_FOG_COLOR, color);
    }

    // The fog factor: bias + scale * distance (with the mode's falloff).
    PushBuffer &SetFogParameters(float bias, float scale)
    {
        return MethodFloats(NV097_SET_FOG_PARAMS, {bias, scale, 0.0f});
    }

    PushBuffer &SetFogPlane(float a, float b, float c, float d)
    {
        return MethodFloats(NV097_SET_FOG_PLANE, {a, b, c, d});
    }

    // --- Transform

    PushBuffer &SetTransformMode(TransformMode mode, TransformRange range)
    {
        return Method(NV097_SET_TRANSFORM_EXECUTION_MODE,
                      Field(NV097_SET_TRANSFORM_EXECUTION_MODE_MODE, static_cast<uint32_t>(mode))
                          | Field(NV097_SET_TRANSFORM_EXECUTION_MODE_RANGE_MODE, static_cast<uint32_t>(range)));
    }

    PushBuffer &SetSkinMode(SkinMode mode)
    {
        return Method(NV097_SET_SKIN_MODE, static_cast<uint32_t>(mode));
    }

    PushBuffer &SetNormalizationEnabled(bool enabled)
    {
        return Method(NV097_SET_NORMALIZATION_ENABLE, Boolean(enabled));
    }

    // The matrices: model-view (one per blend weight) and its inverse, projection, composite, and a stage's texture
    // matrix.
    PushBuffer &SetModelViewMatrix(uint32_t weight, const float matrix[16])
    {
        assert(weight < MODEL_VIEW_MATRICES);
        return Matrix4x4(NV097_SET_MODEL_VIEW_MATRIX + weight * 64, matrix);
    }

    PushBuffer &SetInverseModelViewMatrix(uint32_t weight, const float matrix[16])
    {
        assert(weight < MODEL_VIEW_MATRICES);
        return Matrix4x4(NV097_SET_INVERSE_MODEL_VIEW_MATRIX + weight * 64, matrix);
    }

    PushBuffer &SetProjectionMatrix(const float matrix[16])
    {
        return Matrix4x4(NV097_SET_PROJECTION_MATRIX, matrix);
    }

    PushBuffer &SetCompositeMatrix(const float matrix[16])
    {
        return Matrix4x4(NV097_SET_COMPOSITE_MATRIX, matrix);
    }

    PushBuffer &SetTextureMatrixEnabled(uint32_t stage, bool enabled)
    {
        assert(stage < TEXTURE_STAGES);
        return Method(NV097_SET_TEXTURE_MATRIX_ENABLE + stage * 4, Boolean(enabled));
    }

    PushBuffer &SetTextureMatrix(uint32_t stage, const float matrix[16])
    {
        assert(stage < TEXTURE_STAGES);
        return Matrix4x4(NV097_SET_TEXTURE_MATRIX + stage * 64, matrix);
    }

    PushBuffer &SetTextureGeneration(uint32_t stage, TextureCoordinate coordinate, TextureGeneration generation)
    {
        assert(stage < TEXTURE_STAGES);
        uint32_t method = NV097_SET_TEXGEN_S + static_cast<uint32_t>(coordinate) * 4 + stage * 16;
        return Method(method, static_cast<uint32_t>(generation));
    }

    // The vertex program: where the next instructions and constants load, where execution starts, and whether the
    // program may write its constants.
    PushBuffer &SetProgramLoadAddress(uint32_t address)
    {
        return Method(NV097_SET_TRANSFORM_PROGRAM_LOAD, address);
    }

    PushBuffer &SetProgramStartAddress(uint32_t address)
    {
        return Method(NV097_SET_TRANSFORM_PROGRAM_START, address);
    }

    PushBuffer &SetConstantLoadAddress(uint32_t address)
    {
        return Method(NV097_SET_TRANSFORM_CONSTANT_LOAD, address);
    }

    PushBuffer &SetProgramConstantWriteEnabled(bool enabled)
    {
        return Method(NV097_SET_TRANSFORM_PROGRAM_CXT_WRITE_EN, Boolean(enabled));
    }

    // Loads count (up to 8) instructions at the load address.
    PushBuffer &LoadProgram(const ProgramInstruction *instructions, uint32_t count)
    {
        assert(count <= PROGRAM_WORDS_PER_METHOD);
        Header(NV097_SET_TRANSFORM_PROGRAM, count * 4);
        for (uint32_t index = 0; index < count; index++) {
            for (uint32_t word : instructions[index].words)
                Word(word);
        }
        return *this;
    }

    // Loads count (up to 8) four-float constants at the constant load address.
    PushBuffer &LoadConstants(const float *vectors, uint32_t count)
    {
        assert(count <= PROGRAM_WORDS_PER_METHOD);
        Header(NV097_SET_TRANSFORM_CONSTANT, count * 4);
        return Floats(vectors, count * 4);
    }

    // --- Lighting

    PushBuffer &SetLightingEnabled(bool enabled)
    {
        return Method(NV097_SET_LIGHTING_ENABLE, Boolean(enabled));
    }

    PushBuffer &SetSpecularEnabled(bool enabled)
    {
        return Method(NV097_SET_SPECULAR_ENABLE, Boolean(enabled));
    }

    PushBuffer &SetTwoSidedLightingEnabled(bool enabled)
    {
        return Method(NV097_SET_TWO_SIDE_LIGHT_EN, Boolean(enabled));
    }

    // Each light's type (LightType::OFF for none), lights 0 to 7.
    PushBuffer &SetLightTypes(const LightType (&types)[LIGHTS])
    {
        uint32_t value = 0;
        for (uint32_t light = 0; light < LIGHTS; light++)
            value |= static_cast<uint32_t>(types[light]) << (light * 2);
        return Method(NV097_SET_LIGHT_ENABLE_MASK, value);
    }

    PushBuffer &SetColorMaterial(const ColorMaterial &sources)
    {
        uint32_t value = Source(sources.emission, 0) | Source(sources.ambient, 2) | Source(sources.diffuse, 4) | Source(sources.specular, 6)
                         | Source(sources.backEmission, 8) | Source(sources.backAmbient, 10) | Source(sources.backDiffuse, 12)
                         | Source(sources.backSpecular, 14);
        return Method(NV097_SET_COLOR_MATERIAL, value);
    }

    // The specular power curve's six coefficients, front and back.
    PushBuffer &SetSpecularParameters(const float (&coefficients)[6])
    {
        Header(NV097_SET_SPECULAR_PARAMS, 6);
        return Floats(coefficients, 6);
    }

    PushBuffer &SetBackSpecularParameters(const float (&coefficients)[6])
    {
        Header(NV097_SET_BACK_SPECULAR_PARAMS, 6);
        return Floats(coefficients, 6);
    }

    PushBuffer &SetSceneAmbientColor(float red, float green, float blue)
    {
        return MethodFloats(NV097_SET_SCENE_AMBIENT_COLOR, {red, green, blue});
    }

    PushBuffer &SetBackSceneAmbientColor(float red, float green, float blue)
    {
        return MethodFloats(NV097_SET_BACK_SCENE_AMBIENT_COLOR, {red, green, blue});
    }

    PushBuffer &SetMaterialEmission(float red, float green, float blue)
    {
        return MethodFloats(NV097_SET_MATERIAL_EMISSION, {red, green, blue});
    }

    PushBuffer &SetBackMaterialEmission(float red, float green, float blue)
    {
        return MethodFloats(NV097_SET_BACK_MATERIAL_EMISSION, {red, green, blue});
    }

    PushBuffer &SetMaterialAlpha(float alpha)
    {
        return MethodFloats(NV097_SET_MATERIAL_ALPHA, {alpha});
    }

    PushBuffer &SetBackMaterialAlpha(float alpha)
    {
        return MethodFloats(NV097_SET_BACK_MATERIAL_ALPHA, {alpha});
    }

    // A light's colours (front, at 128-byte steps; back, at 64-byte steps).
    PushBuffer &SetLightAmbientColor(uint32_t light, float red, float green, float blue)
    {
        return MethodFloats(LightMethod(NV097_SET_LIGHT_AMBIENT_COLOR, light), {red, green, blue});
    }

    PushBuffer &SetLightDiffuseColor(uint32_t light, float red, float green, float blue)
    {
        return MethodFloats(LightMethod(NV097_SET_LIGHT_DIFFUSE_COLOR, light), {red, green, blue});
    }

    PushBuffer &SetLightSpecularColor(uint32_t light, float red, float green, float blue)
    {
        return MethodFloats(LightMethod(NV097_SET_LIGHT_SPECULAR_COLOR, light), {red, green, blue});
    }

    PushBuffer &SetBackLightAmbientColor(uint32_t light, float red, float green, float blue)
    {
        return MethodFloats(BackLightMethod(NV097_SET_BACK_LIGHT_AMBIENT_COLOR, light), {red, green, blue});
    }

    PushBuffer &SetBackLightDiffuseColor(uint32_t light, float red, float green, float blue)
    {
        return MethodFloats(BackLightMethod(NV097_SET_BACK_LIGHT_DIFFUSE_COLOR, light), {red, green, blue});
    }

    PushBuffer &SetBackLightSpecularColor(uint32_t light, float red, float green, float blue)
    {
        return MethodFloats(BackLightMethod(NV097_SET_BACK_LIGHT_SPECULAR_COLOR, light), {red, green, blue});
    }

    // A light's geometry: range, position and attenuation (local and spot lights), direction and half vector
    // (infinite lights), spot direction and falloff.
    PushBuffer &SetLightLocalRange(uint32_t light, float range)
    {
        return MethodFloats(LightMethod(NV097_SET_LIGHT_LOCAL_RANGE, light), {range});
    }

    PushBuffer &SetLightLocalPosition(uint32_t light, float x, float y, float z)
    {
        return MethodFloats(LightMethod(NV097_SET_LIGHT_LOCAL_POSITION, light), {x, y, z});
    }

    PushBuffer &SetLightLocalAttenuation(uint32_t light, float constant, float linear, float quadratic)
    {
        return MethodFloats(LightMethod(NV097_SET_LIGHT_LOCAL_ATTENUATION, light), {constant, linear, quadratic});
    }

    PushBuffer &SetLightInfiniteDirection(uint32_t light, float x, float y, float z)
    {
        return MethodFloats(LightMethod(NV097_SET_LIGHT_INFINITE_DIRECTION, light), {x, y, z});
    }

    PushBuffer &SetLightInfiniteHalfVector(uint32_t light, float x, float y, float z)
    {
        return MethodFloats(LightMethod(NV097_SET_LIGHT_INFINITE_HALF_VECTOR, light), {x, y, z});
    }

    PushBuffer &SetLightSpotDirection(uint32_t light, float x, float y, float z, float w)
    {
        return MethodFloats(LightMethod(NV097_SET_LIGHT_SPOT_DIRECTION, light), {x, y, z, w});
    }

    PushBuffer &SetLightSpotFalloff(uint32_t light, float x, float y, float z)
    {
        return MethodFloats(LightMethod(NV097_SET_LIGHT_SPOT_FALLOFF, light), {x, y, z});
    }

    // --- Textures (per stage, 0 to 3)

    // The texture's physical address.
    PushBuffer &SetTextureOffset(uint32_t stage, uint32_t physicalAddress)
    {
        return Method(TextureMethod(NV097_SET_TEXTURE_OFFSET, stage), physicalAddress);
    }

    // The texture's format: its DMA object (0 or 1), cube map or not, where border texels come from, 2 or 3 dimensions,
    // texel format, mipmap levels, and the base size as powers of two.
    PushBuffer &SetTextureFormat(uint32_t stage, uint32_t dmaObject, bool cubeMap, BorderSource borderSource, uint32_t dimensions,
                                 TextureFormat format, uint32_t mipmapLevels, uint32_t log2Width, uint32_t log2Height, uint32_t log2Depth)
    {
        uint32_t value = Field(NV097_SET_TEXTURE_FORMAT_CONTEXT_DMA, dmaObject) | Field(NV097_SET_TEXTURE_FORMAT_CUBEMAP_ENABLE, Boolean(cubeMap))
                         | Field(NV097_SET_TEXTURE_FORMAT_BORDER_SOURCE, static_cast<uint32_t>(borderSource))
                         | Field(NV097_SET_TEXTURE_FORMAT_DIMENSIONALITY, dimensions)
                         | Field(NV097_SET_TEXTURE_FORMAT_COLOR, static_cast<uint32_t>(format))
                         | Field(NV097_SET_TEXTURE_FORMAT_MIPMAP_LEVELS, mipmapLevels) | Field(NV097_SET_TEXTURE_FORMAT_BASE_SIZE_U, log2Width)
                         | Field(NV097_SET_TEXTURE_FORMAT_BASE_SIZE_V, log2Height) | Field(NV097_SET_TEXTURE_FORMAT_BASE_SIZE_P, log2Depth);
        return Method(TextureMethod(NV097_SET_TEXTURE_FORMAT, stage), value);
    }

    // Each coordinate's addressing, and whether it wraps cylindrically.
    PushBuffer &SetTextureAddress(uint32_t stage, TextureAddress u, bool wrapU, TextureAddress v, bool wrapV, TextureAddress p, bool wrapP,
                                  bool wrapQ)
    {
        uint32_t value = static_cast<uint32_t>(u) | (Boolean(wrapU) << 4) | (static_cast<uint32_t>(v) << 8) | (Boolean(wrapV) << 12)
                         | (static_cast<uint32_t>(p) << 16) | (Boolean(wrapP) << 20) | (Boolean(wrapQ) << 24);
        return Method(TextureMethod(NV097_SET_TEXTURE_ADDRESS, stage), value);
    }

    // Enables the stage and clamps its level of detail (fixed point, 4.8).
    PushBuffer &SetTextureControl0(uint32_t stage, bool enabled, uint32_t minimumLod, uint32_t maximumLod)
    {
        uint32_t value = (enabled ? NV097_SET_TEXTURE_CONTROL0_ENABLE : 0) | Field(NV097_SET_TEXTURE_CONTROL0_MIN_LOD_CLAMP, minimumLod)
                         | Field(NV097_SET_TEXTURE_CONTROL0_MAX_LOD_CLAMP, maximumLod);
        return Method(TextureMethod(NV097_SET_TEXTURE_CONTROL0, stage), value);
    }

    // A linear texture's pitch in bytes.
    PushBuffer &SetTexturePitch(uint32_t stage, uint32_t pitch)
    {
        return Method(TextureMethod(NV097_SET_TEXTURE_CONTROL1, stage), Field(NV097_SET_TEXTURE_CONTROL1_IMAGE_PITCH, pitch));
    }

    // The filters, level-of-detail bias, convolution kernel, and which channels are signed.
    PushBuffer &SetTextureFilter(uint32_t stage, uint32_t lodBias, ConvolutionKernel kernel, TextureFilter minification, TextureFilter magnification,
                                 bool redSigned, bool greenSigned, bool blueSigned, bool alphaSigned)
    {
        uint32_t value = Field(NV097_SET_TEXTURE_FILTER_MIPMAP_LOD_BIAS, lodBias)
                         | Field(NV097_SET_TEXTURE_FILTER_CONVOLUTION_KERNEL, static_cast<uint32_t>(kernel))
                         | Field(NV097_SET_TEXTURE_FILTER_MIN, static_cast<uint32_t>(minification))
                         | Field(NV097_SET_TEXTURE_FILTER_MAG, static_cast<uint32_t>(magnification))
                         | Field(NV097_SET_TEXTURE_FILTER_ASIGNED, Boolean(alphaSigned)) | Field(NV097_SET_TEXTURE_FILTER_RSIGNED, Boolean(redSigned))
                         | Field(NV097_SET_TEXTURE_FILTER_GSIGNED, Boolean(greenSigned)) | Field(NV097_SET_TEXTURE_FILTER_BSIGNED, Boolean(blueSigned));
        return Method(TextureMethod(NV097_SET_TEXTURE_FILTER, stage), value);
    }

    // A linear texture's size in texels.
    PushBuffer &SetTextureImageRectangle(uint32_t stage, uint32_t width, uint32_t height)
    {
        uint32_t value = Field(NV097_SET_TEXTURE_IMAGE_RECT_WIDTH, width) | Field(NV097_SET_TEXTURE_IMAGE_RECT_HEIGHT, height);
        return Method(TextureMethod(NV097_SET_TEXTURE_IMAGE_RECT, stage), value);
    }

    // The palette: its DMA object (0 or 1), entries, and physical address (64-byte aligned; the field holds the address
    // itself, not shifted).
    PushBuffer &SetTexturePalette(uint32_t stage, uint32_t dmaObject, PaletteLength length, uint32_t physicalAddress)
    {
        uint32_t value = Field(NV097_SET_TEXTURE_PALETTE_CONTEXT_DMA, dmaObject) | Field(NV097_SET_TEXTURE_PALETTE_LENGTH, static_cast<uint32_t>(length))
                         | (physicalAddress & NV097_SET_TEXTURE_PALETTE_OFFSET);
        return Method(TextureMethod(NV097_SET_TEXTURE_PALETTE, stage), value);
    }

    PushBuffer &SetTextureBorderColor(uint32_t stage, uint32_t color)
    {
        return Method(TextureMethod(NV097_SET_TEXTURE_BORDER_COLOR, stage), color);
    }

    // The bump-mapping matrix (2 x 2), scale and offset (stages 1 to 3). The matrix's entries go in the order 00, 01, 11,
    // 10, as the methods take them.
    PushBuffer &SetBumpMatrix(uint32_t stage, const float (&matrix)[4])
    {
        Header(TextureMethod(NV097_SET_TEXTURE_SET_BUMP_ENV_MAT, stage), 4);
        return Floats(matrix, 4);
    }

    PushBuffer &SetBumpScale(uint32_t stage, float scale)
    {
        return MethodFloats(TextureMethod(NV097_SET_TEXTURE_SET_BUMP_ENV_SCALE, stage), {scale});
    }

    PushBuffer &SetBumpOffset(uint32_t stage, float offset)
    {
        return MethodFloats(TextureMethod(NV097_SET_TEXTURE_SET_BUMP_ENV_OFFSET, stage), {offset});
    }

private:
    PushBuffer &Floats(const float *values, uint32_t count)
    {
        for (uint32_t index = 0; index < count; index++)
            Float(values[index]);
        return *this;
    }

    static uint32_t Boolean(bool value)
    {
        return value ? 1 : 0;
    }

    static uint32_t Index(VertexAttribute attribute)
    {
        return static_cast<uint32_t>(attribute);
    }

    static uint32_t PackShorts(int16_t low, int16_t high)
    {
        return (static_cast<uint32_t>(static_cast<uint16_t>(high)) << 16) | static_cast<uint16_t>(low);
    }

    static uint32_t Source(MaterialSource source, uint32_t shift)
    {
        return (static_cast<uint32_t>(source) & 3) << shift;
    }

    static uint32_t LightMethod(uint32_t method, uint32_t light)
    {
        assert(light < LIGHTS);
        return method + light * 128;
    }

    static uint32_t BackLightMethod(uint32_t method, uint32_t light)
    {
        assert(light < LIGHTS);
        return method + light * 64;
    }

    static uint32_t TextureMethod(uint32_t method, uint32_t stage)
    {
        assert(stage < TEXTURE_STAGES);
        return method + stage * 64;
    }

    uint32_t *cursor;
};

}  // namespace xodk::graphics::gpu
