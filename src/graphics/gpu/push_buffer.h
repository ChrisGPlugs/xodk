// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2020 Lucas Eriksson
// SPDX-FileCopyrightText: 2020-2025 Ryan Wendland
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C method writers of <xodk/graphics/gpu/push_buffer.hpp>, inline. Each
// writes at a cursor and returns the cursor after what it wrote; each matches the C++ writer of the same name (overloads
// carry their arity or type in the name). Part of <xodk/graphics/gpu.h>.

#pragma once

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <xodk/graphics/gpu/nv2a_methods.h>

#ifndef __cplusplus
#include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

// --- The 3D class's values

typedef enum xodk_gpu_subchannel {
    XODK_GPU_SUBCHANNEL_THREE_D = 0,
    XODK_GPU_SUBCHANNEL_MEMORY_COPY = 2,
    XODK_GPU_SUBCHANNEL_IMAGE_BLIT = 3,
    XODK_GPU_SUBCHANNEL_SURFACES_2D = 4,
} xodk_gpu_subchannel;

typedef enum xodk_gpu_primitive {
    XODK_GPU_PRIMITIVE_POINTS = NV097_SET_BEGIN_END_OP_POINTS,
    XODK_GPU_PRIMITIVE_LINES = NV097_SET_BEGIN_END_OP_LINES,
    XODK_GPU_PRIMITIVE_LINE_LOOP = NV097_SET_BEGIN_END_OP_LINE_LOOP,
    XODK_GPU_PRIMITIVE_LINE_STRIP = NV097_SET_BEGIN_END_OP_LINE_STRIP,
    XODK_GPU_PRIMITIVE_TRIANGLES = NV097_SET_BEGIN_END_OP_TRIANGLES,
    XODK_GPU_PRIMITIVE_TRIANGLE_STRIP = NV097_SET_BEGIN_END_OP_TRIANGLE_STRIP,
    XODK_GPU_PRIMITIVE_TRIANGLE_FAN = NV097_SET_BEGIN_END_OP_TRIANGLE_FAN,
    XODK_GPU_PRIMITIVE_QUADS = NV097_SET_BEGIN_END_OP_QUADS,
    XODK_GPU_PRIMITIVE_QUAD_STRIP = NV097_SET_BEGIN_END_OP_QUAD_STRIP,
    XODK_GPU_PRIMITIVE_POLYGON = NV097_SET_BEGIN_END_OP_POLYGON,
} xodk_gpu_primitive;

typedef enum xodk_gpu_compare_function {
    XODK_GPU_COMPARE_NEVER = 0x200,
    XODK_GPU_COMPARE_LESS = 0x201,
    XODK_GPU_COMPARE_EQUAL = 0x202,
    XODK_GPU_COMPARE_LESS_OR_EQUAL = 0x203,
    XODK_GPU_COMPARE_GREATER = 0x204,
    XODK_GPU_COMPARE_NOT_EQUAL = 0x205,
    XODK_GPU_COMPARE_GREATER_OR_EQUAL = 0x206,
    XODK_GPU_COMPARE_ALWAYS = 0x207,
} xodk_gpu_compare_function;

typedef enum xodk_gpu_vertex_attribute {
    XODK_GPU_ATTRIBUTE_POSITION = NV2A_VERTEX_ATTRIBUTE_POSITION,
    XODK_GPU_ATTRIBUTE_WEIGHT = NV2A_VERTEX_ATTRIBUTE_WEIGHT,
    XODK_GPU_ATTRIBUTE_NORMAL = NV2A_VERTEX_ATTRIBUTE_NORMAL,
    XODK_GPU_ATTRIBUTE_DIFFUSE = NV2A_VERTEX_ATTRIBUTE_DIFFUSE,
    XODK_GPU_ATTRIBUTE_SPECULAR = NV2A_VERTEX_ATTRIBUTE_SPECULAR,
    XODK_GPU_ATTRIBUTE_FOG = NV2A_VERTEX_ATTRIBUTE_FOG,
    XODK_GPU_ATTRIBUTE_POINT_SIZE = NV2A_VERTEX_ATTRIBUTE_POINT_SIZE,
    XODK_GPU_ATTRIBUTE_BACK_DIFFUSE = NV2A_VERTEX_ATTRIBUTE_BACK_DIFFUSE,
    XODK_GPU_ATTRIBUTE_BACK_SPECULAR = NV2A_VERTEX_ATTRIBUTE_BACK_SPECULAR,
    XODK_GPU_ATTRIBUTE_TEXTURE0 = NV2A_VERTEX_ATTRIBUTE_TEXTURE0,
    XODK_GPU_ATTRIBUTE_TEXTURE1 = NV2A_VERTEX_ATTRIBUTE_TEXTURE1,
    XODK_GPU_ATTRIBUTE_TEXTURE2 = NV2A_VERTEX_ATTRIBUTE_TEXTURE2,
    XODK_GPU_ATTRIBUTE_TEXTURE3 = NV2A_VERTEX_ATTRIBUTE_TEXTURE3,
} xodk_gpu_vertex_attribute;

typedef enum xodk_gpu_vertex_format {
    XODK_GPU_VERTEX_FORMAT_UNSIGNED_BYTE_D3D = NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_D3D,
    XODK_GPU_VERTEX_FORMAT_FLOAT = NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_F,
    XODK_GPU_VERTEX_FORMAT_UNSIGNED_BYTE_OGL = NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_UB_OGL,
    XODK_GPU_VERTEX_FORMAT_SHORT = NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_S32K,
} xodk_gpu_vertex_format;

typedef enum xodk_gpu_transform_mode {
    XODK_GPU_TRANSFORM_MODE_FIXED = NV097_SET_TRANSFORM_EXECUTION_MODE_MODE_FIXED,
    XODK_GPU_TRANSFORM_MODE_PROGRAM = NV097_SET_TRANSFORM_EXECUTION_MODE_MODE_PROGRAM,
} xodk_gpu_transform_mode;

typedef enum xodk_gpu_transform_range {
    XODK_GPU_TRANSFORM_RANGE_USER = 0,
    XODK_GPU_TRANSFORM_RANGE_PRIVATE = 1,
} xodk_gpu_transform_range;

typedef enum xodk_gpu_skin_mode {
    XODK_GPU_SKIN_MODE_OFF = NV097_SET_SKIN_MODE_OFF,
    XODK_GPU_SKIN_MODE_TWO_MATRICES_LAST_WEIGHT_IMPLIED = NV097_SET_SKIN_MODE_2G,
    XODK_GPU_SKIN_MODE_TWO_MATRICES = NV097_SET_SKIN_MODE_2,
    XODK_GPU_SKIN_MODE_THREE_MATRICES_LAST_WEIGHT_IMPLIED = NV097_SET_SKIN_MODE_3G,
    XODK_GPU_SKIN_MODE_THREE_MATRICES = NV097_SET_SKIN_MODE_3,
    XODK_GPU_SKIN_MODE_FOUR_MATRICES_LAST_WEIGHT_IMPLIED = NV097_SET_SKIN_MODE_4G,
    XODK_GPU_SKIN_MODE_FOUR_MATRICES = NV097_SET_SKIN_MODE_4,
} xodk_gpu_skin_mode;

#define XODK_GPU_CLEAR_DEPTH NV097_CLEAR_SURFACE_Z
#define XODK_GPU_CLEAR_STENCIL NV097_CLEAR_SURFACE_STENCIL
#define XODK_GPU_CLEAR_COLOR NV097_CLEAR_SURFACE_COLOR
#define XODK_GPU_CLEAR_RED NV097_CLEAR_SURFACE_R
#define XODK_GPU_CLEAR_GREEN NV097_CLEAR_SURFACE_G
#define XODK_GPU_CLEAR_BLUE NV097_CLEAR_SURFACE_B
#define XODK_GPU_CLEAR_ALPHA NV097_CLEAR_SURFACE_A

#define XODK_GPU_COLOR_MASK_BLUE NV097_SET_COLOR_MASK_BLUE_WRITE_ENABLE
#define XODK_GPU_COLOR_MASK_GREEN NV097_SET_COLOR_MASK_GREEN_WRITE_ENABLE
#define XODK_GPU_COLOR_MASK_RED NV097_SET_COLOR_MASK_RED_WRITE_ENABLE
#define XODK_GPU_COLOR_MASK_ALPHA NV097_SET_COLOR_MASK_ALPHA_WRITE_ENABLE

typedef enum xodk_gpu_texture_address {
    XODK_GPU_TEXTURE_ADDRESS_WRAP = NV097_SET_TEXTURE_ADDRESS_WRAP,
    XODK_GPU_TEXTURE_ADDRESS_MIRROR = NV097_SET_TEXTURE_ADDRESS_MIRROR,
    XODK_GPU_TEXTURE_ADDRESS_CLAMP_TO_EDGE = NV097_SET_TEXTURE_ADDRESS_CLAMP_TO_EDGE,
    XODK_GPU_TEXTURE_ADDRESS_CLAMP_TO_BORDER = NV097_SET_TEXTURE_ADDRESS_BORDER,
    XODK_GPU_TEXTURE_ADDRESS_CLAMP = NV097_SET_TEXTURE_ADDRESS_CLAMP_OGL,
} xodk_gpu_texture_address;

typedef enum xodk_gpu_blend_factor {
    XODK_GPU_BLEND_ZERO = NV097_SET_BLEND_FUNC_SFACTOR_V_ZERO,
    XODK_GPU_BLEND_ONE = NV097_SET_BLEND_FUNC_SFACTOR_V_ONE,
    XODK_GPU_BLEND_SOURCE_COLOR = NV097_SET_BLEND_FUNC_SFACTOR_V_SRC_COLOR,
    XODK_GPU_BLEND_ONE_MINUS_SOURCE_COLOR = NV097_SET_BLEND_FUNC_SFACTOR_V_ONE_MINUS_SRC_COLOR,
    XODK_GPU_BLEND_SOURCE_ALPHA = NV097_SET_BLEND_FUNC_SFACTOR_V_SRC_ALPHA,
    XODK_GPU_BLEND_ONE_MINUS_SOURCE_ALPHA = NV097_SET_BLEND_FUNC_SFACTOR_V_ONE_MINUS_SRC_ALPHA,
    XODK_GPU_BLEND_DESTINATION_ALPHA = NV097_SET_BLEND_FUNC_SFACTOR_V_DST_ALPHA,
    XODK_GPU_BLEND_ONE_MINUS_DESTINATION_ALPHA = NV097_SET_BLEND_FUNC_SFACTOR_V_ONE_MINUS_DST_ALPHA,
    XODK_GPU_BLEND_DESTINATION_COLOR = NV097_SET_BLEND_FUNC_SFACTOR_V_DST_COLOR,
    XODK_GPU_BLEND_ONE_MINUS_DESTINATION_COLOR = NV097_SET_BLEND_FUNC_SFACTOR_V_ONE_MINUS_DST_COLOR,
    XODK_GPU_BLEND_SOURCE_ALPHA_SATURATE = NV097_SET_BLEND_FUNC_SFACTOR_V_SRC_ALPHA_SATURATE,
    XODK_GPU_BLEND_CONSTANT_COLOR = NV097_SET_BLEND_FUNC_SFACTOR_V_CONSTANT_COLOR,
    XODK_GPU_BLEND_ONE_MINUS_CONSTANT_COLOR = NV097_SET_BLEND_FUNC_SFACTOR_V_ONE_MINUS_CONSTANT_COLOR,
    XODK_GPU_BLEND_CONSTANT_ALPHA = NV097_SET_BLEND_FUNC_SFACTOR_V_CONSTANT_ALPHA,
    XODK_GPU_BLEND_ONE_MINUS_CONSTANT_ALPHA = NV097_SET_BLEND_FUNC_SFACTOR_V_ONE_MINUS_CONSTANT_ALPHA,
} xodk_gpu_blend_factor;

typedef enum xodk_gpu_blend_equation {
    XODK_GPU_BLEND_EQUATION_ADD = NV097_SET_BLEND_EQUATION_V_FUNC_ADD,
    XODK_GPU_BLEND_EQUATION_SUBTRACT = NV097_SET_BLEND_EQUATION_V_FUNC_SUBTRACT,
    XODK_GPU_BLEND_EQUATION_REVERSE_SUBTRACT = NV097_SET_BLEND_EQUATION_V_FUNC_REVERSE_SUBTRACT,
    XODK_GPU_BLEND_EQUATION_MIN = NV097_SET_BLEND_EQUATION_V_MIN,
    XODK_GPU_BLEND_EQUATION_MAX = NV097_SET_BLEND_EQUATION_V_MAX,
    XODK_GPU_BLEND_EQUATION_ADD_SIGNED = NV097_SET_BLEND_EQUATION_V_FUNC_ADD_SIGNED,
    XODK_GPU_BLEND_EQUATION_REVERSE_SUBTRACT_SIGNED = NV097_SET_BLEND_EQUATION_V_FUNC_REVERSE_SUBTRACT_SIGNED,
} xodk_gpu_blend_equation;

typedef enum xodk_gpu_polygon_mode {
    XODK_GPU_POLYGON_MODE_POINT = NV097_SET_FRONT_POLYGON_MODE_V_POINT,
    XODK_GPU_POLYGON_MODE_LINE = NV097_SET_FRONT_POLYGON_MODE_V_LINE,
    XODK_GPU_POLYGON_MODE_FILL = NV097_SET_FRONT_POLYGON_MODE_V_FILL,
} xodk_gpu_polygon_mode;

typedef enum xodk_gpu_cull_face {
    XODK_GPU_CULL_FRONT = NV097_SET_CULL_FACE_V_FRONT,
    XODK_GPU_CULL_BACK = NV097_SET_CULL_FACE_V_BACK,
    XODK_GPU_CULL_FRONT_AND_BACK = NV097_SET_CULL_FACE_V_FRONT_AND_BACK,
} xodk_gpu_cull_face;

typedef enum xodk_gpu_front_face {
    XODK_GPU_FRONT_FACE_CLOCKWISE = NV097_SET_FRONT_FACE_V_CW,
    XODK_GPU_FRONT_FACE_COUNTER_CLOCKWISE = NV097_SET_FRONT_FACE_V_CCW,
} xodk_gpu_front_face;

typedef enum xodk_gpu_texture_generation {
    XODK_GPU_TEXTURE_GENERATION_DISABLE = NV097_SET_TEXGEN_S_DISABLE,
    XODK_GPU_TEXTURE_GENERATION_EYE_LINEAR = NV097_SET_TEXGEN_S_EYE_LINEAR,
    XODK_GPU_TEXTURE_GENERATION_OBJECT_LINEAR = NV097_SET_TEXGEN_S_OBJECT_LINEAR,
    XODK_GPU_TEXTURE_GENERATION_SPHERE_MAP = NV097_SET_TEXGEN_S_SPHERE_MAP,
    XODK_GPU_TEXTURE_GENERATION_REFLECTION_MAP = NV097_SET_TEXGEN_S_REFLECTION_MAP,
    XODK_GPU_TEXTURE_GENERATION_NORMAL_MAP = NV097_SET_TEXGEN_S_NORMAL_MAP,
} xodk_gpu_texture_generation;

typedef enum xodk_gpu_texture_coordinate {
    XODK_GPU_TEXTURE_COORDINATE_S = 0,
    XODK_GPU_TEXTURE_COORDINATE_T = 1,
    XODK_GPU_TEXTURE_COORDINATE_R = 2,
    XODK_GPU_TEXTURE_COORDINATE_Q = 3,
} xodk_gpu_texture_coordinate;

typedef enum xodk_gpu_fog_source {
    XODK_GPU_FOG_SOURCE_SPECULAR_ALPHA = NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA,
    XODK_GPU_FOG_SOURCE_RADIAL = NV097_SET_FOG_GEN_MODE_V_RADIAL,
    XODK_GPU_FOG_SOURCE_PLANAR = NV097_SET_FOG_GEN_MODE_V_PLANAR,
    XODK_GPU_FOG_SOURCE_ABSOLUTE_PLANAR = NV097_SET_FOG_GEN_MODE_V_ABS_PLANAR,
    XODK_GPU_FOG_SOURCE_FOG_COORDINATE = NV097_SET_FOG_GEN_MODE_V_FOG_X,
} xodk_gpu_fog_source;

typedef enum xodk_gpu_fog_mode {
    XODK_GPU_FOG_MODE_LINEAR = NV097_SET_FOG_MODE_V_LINEAR,
    XODK_GPU_FOG_MODE_EXPONENTIAL = NV097_SET_FOG_MODE_V_EXP,
    XODK_GPU_FOG_MODE_EXPONENTIAL_SQUARED = NV097_SET_FOG_MODE_V_EXP2,
    XODK_GPU_FOG_MODE_EXPONENTIAL_ABSOLUTE = NV097_SET_FOG_MODE_V_EXP_ABS,
    XODK_GPU_FOG_MODE_EXPONENTIAL_SQUARED_ABSOLUTE = NV097_SET_FOG_MODE_V_EXP2_ABS,
    XODK_GPU_FOG_MODE_LINEAR_ABSOLUTE = NV097_SET_FOG_MODE_V_LINEAR_ABS,
} xodk_gpu_fog_mode;

typedef enum xodk_gpu_border_source {
    XODK_GPU_BORDER_SOURCE_TEXTURE = NV097_SET_TEXTURE_FORMAT_BORDER_SOURCE_TEXTURE,
    XODK_GPU_BORDER_SOURCE_COLOR = NV097_SET_TEXTURE_FORMAT_BORDER_SOURCE_COLOR,
} xodk_gpu_border_source;

typedef enum xodk_gpu_texture_format {
    XODK_GPU_TEXTURE_FORMAT_Y8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_Y8,
    XODK_GPU_TEXTURE_FORMAT_AY8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_AY8,
    XODK_GPU_TEXTURE_FORMAT_A1R5G5B5_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A1R5G5B5,
    XODK_GPU_TEXTURE_FORMAT_X1R5G5B5_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_X1R5G5B5,
    XODK_GPU_TEXTURE_FORMAT_A4R4G4B4_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A4R4G4B4,
    XODK_GPU_TEXTURE_FORMAT_R5G6B5_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_R5G6B5,
    XODK_GPU_TEXTURE_FORMAT_A8R8G8B8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8,
    XODK_GPU_TEXTURE_FORMAT_X8R8G8B8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_X8R8G8B8,
    XODK_GPU_TEXTURE_FORMAT_DXT1 = NV097_SET_TEXTURE_FORMAT_COLOR_L_DXT1_A1R5G5B5,
    XODK_GPU_TEXTURE_FORMAT_DXT3 = NV097_SET_TEXTURE_FORMAT_COLOR_L_DXT23_A8R8G8B8,
    XODK_GPU_TEXTURE_FORMAT_DXT5 = NV097_SET_TEXTURE_FORMAT_COLOR_L_DXT45_A8R8G8B8,
    XODK_GPU_TEXTURE_FORMAT_A1R5G5B5 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A1R5G5B5,
    XODK_GPU_TEXTURE_FORMAT_R5G6B5 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_R5G6B5,
    XODK_GPU_TEXTURE_FORMAT_A8R8G8B8 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8R8G8B8,
    XODK_GPU_TEXTURE_FORMAT_Y8 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_Y8,
    XODK_GPU_TEXTURE_FORMAT_A8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8,
    XODK_GPU_TEXTURE_FORMAT_A8Y8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8Y8,
    XODK_GPU_TEXTURE_FORMAT_AY8 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_AY8,
    XODK_GPU_TEXTURE_FORMAT_X1R5G5B5 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_X1R5G5B5,
    XODK_GPU_TEXTURE_FORMAT_A4R4G4B4 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A4R4G4B4,
    XODK_GPU_TEXTURE_FORMAT_X8R8G8B8 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_X8R8G8B8,
    XODK_GPU_TEXTURE_FORMAT_A8 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8,
    XODK_GPU_TEXTURE_FORMAT_A8Y8 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8Y8,
    XODK_GPU_TEXTURE_FORMAT_R6G5B5_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_R6G5B5,
    XODK_GPU_TEXTURE_FORMAT_G8B8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_G8B8,
    XODK_GPU_TEXTURE_FORMAT_R8B8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_R8B8,
    XODK_GPU_TEXTURE_FORMAT_Y16 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_Y16,
    XODK_GPU_TEXTURE_FORMAT_Y16_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_Y16,
    XODK_GPU_TEXTURE_FORMAT_DEPTH_Y16_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_DEPTH_Y16_FIXED,
    XODK_GPU_TEXTURE_FORMAT_DEPTH_X8_Y24_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_DEPTH_X8_Y24_FIXED,
    XODK_GPU_TEXTURE_FORMAT_DEPTH_Y16 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_DEPTH_Y16_FIXED,
    XODK_GPU_TEXTURE_FORMAT_DEPTH_X8_Y24 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_DEPTH_X8_Y24_FIXED,
    XODK_GPU_TEXTURE_FORMAT_A8B8G8R8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8B8G8R8,
    XODK_GPU_TEXTURE_FORMAT_R8G8B8A8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_R8G8B8A8,
    XODK_GPU_TEXTURE_FORMAT_A8B8G8R8 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_A8B8G8R8,
    XODK_GPU_TEXTURE_FORMAT_B8G8R8A8 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_B8G8R8A8,
    XODK_GPU_TEXTURE_FORMAT_R8G8B8A8 = NV097_SET_TEXTURE_FORMAT_COLOR_LU_IMAGE_R8G8B8A8,
    XODK_GPU_TEXTURE_FORMAT_B8G8R8A8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_B8G8R8A8,
    XODK_GPU_TEXTURE_FORMAT_I8_A8R8G8B8_SWIZZLED = NV097_SET_TEXTURE_FORMAT_COLOR_SZ_I8_A8R8G8B8,
    XODK_GPU_TEXTURE_FORMAT_YUY2 = NV097_SET_TEXTURE_FORMAT_COLOR_LC_IMAGE_CR8YB8CB8YA8,
    XODK_GPU_TEXTURE_FORMAT_UYVY = NV097_SET_TEXTURE_FORMAT_COLOR_LC_IMAGE_YB8CR8YA8CB8,
} xodk_gpu_texture_format;

typedef enum xodk_gpu_palette_length {
    XODK_GPU_PALETTE_ENTRIES_256 = NV097_SET_TEXTURE_PALETTE_LENGTH_256,
    XODK_GPU_PALETTE_ENTRIES_128 = NV097_SET_TEXTURE_PALETTE_LENGTH_128,
    XODK_GPU_PALETTE_ENTRIES_64 = NV097_SET_TEXTURE_PALETTE_LENGTH_64,
    XODK_GPU_PALETTE_ENTRIES_32 = NV097_SET_TEXTURE_PALETTE_LENGTH_32,
} xodk_gpu_palette_length;

typedef enum xodk_gpu_convolution_kernel {
    XODK_GPU_CONVOLUTION_QUINCUNX = NV097_SET_TEXTURE_FILTER_CONVOLUTION_KERNEL_QUINCUNX,
    XODK_GPU_CONVOLUTION_GAUSSIAN_3 = NV097_SET_TEXTURE_FILTER_CONVOLUTION_KERNEL_GAUSSIAN_3,
} xodk_gpu_convolution_kernel;

typedef enum xodk_gpu_texture_filter {
    XODK_GPU_FILTER_NEAREST = NV097_SET_TEXTURE_FILTER_MIN_BOX_LOD0,
    XODK_GPU_FILTER_LINEAR = NV097_SET_TEXTURE_FILTER_MIN_TENT_LOD0,
    XODK_GPU_FILTER_NEAREST_MIPMAP_NEAREST = NV097_SET_TEXTURE_FILTER_MIN_BOX_NEARESTLOD,
    XODK_GPU_FILTER_LINEAR_MIPMAP_NEAREST = NV097_SET_TEXTURE_FILTER_MIN_TENT_NEARESTLOD,
    XODK_GPU_FILTER_NEAREST_MIPMAP_LINEAR = NV097_SET_TEXTURE_FILTER_MIN_BOX_TENT_LOD,
    XODK_GPU_FILTER_LINEAR_MIPMAP_LINEAR = NV097_SET_TEXTURE_FILTER_MIN_TENT_TENT_LOD,
    XODK_GPU_FILTER_MINIFY_CONVOLUTION = NV097_SET_TEXTURE_FILTER_MIN_CONVOLUTION_2D_LOD0,
    XODK_GPU_FILTER_MAGNIFY_CONVOLUTION = NV097_SET_TEXTURE_FILTER_MAG_CONVOLUTION_2D_LOD0,
} xodk_gpu_texture_filter;

typedef enum xodk_gpu_stencil_operation {
    XODK_GPU_STENCIL_KEEP = NV097_SET_STENCIL_OP_V_KEEP,
    XODK_GPU_STENCIL_ZERO = NV097_SET_STENCIL_OP_V_ZERO,
    XODK_GPU_STENCIL_REPLACE = NV097_SET_STENCIL_OP_V_REPLACE,
    XODK_GPU_STENCIL_INCREMENT_SATURATE = NV097_SET_STENCIL_OP_V_INCRSAT,
    XODK_GPU_STENCIL_DECREMENT_SATURATE = NV097_SET_STENCIL_OP_V_DECRSAT,
    XODK_GPU_STENCIL_INVERT = NV097_SET_STENCIL_OP_V_INVERT,
    XODK_GPU_STENCIL_INCREMENT = NV097_SET_STENCIL_OP_V_INCR,
    XODK_GPU_STENCIL_DECREMENT = NV097_SET_STENCIL_OP_V_DECR,
} xodk_gpu_stencil_operation;

typedef enum xodk_gpu_light_type {
    XODK_GPU_LIGHT_OFF = NV097_SET_LIGHT_ENABLE_MASK_LIGHT0_OFF,
    XODK_GPU_LIGHT_INFINITE = NV097_SET_LIGHT_ENABLE_MASK_LIGHT0_INFINITE,
    XODK_GPU_LIGHT_LOCAL = NV097_SET_LIGHT_ENABLE_MASK_LIGHT0_LOCAL,
    XODK_GPU_LIGHT_SPOT = NV097_SET_LIGHT_ENABLE_MASK_LIGHT0_SPOT,
} xodk_gpu_light_type;

typedef enum xodk_gpu_shade_model {
    XODK_GPU_SHADE_FLAT = NV097_SET_SHADE_MODEL_FLAT,
    XODK_GPU_SHADE_SMOOTH = NV097_SET_SHADE_MODEL_SMOOTH,
} xodk_gpu_shade_model;

typedef enum xodk_gpu_material_source {
    XODK_GPU_MATERIAL_SOURCE_MATERIAL = 0,
    XODK_GPU_MATERIAL_SOURCE_VERTEX_DIFFUSE = 1,
    XODK_GPU_MATERIAL_SOURCE_VERTEX_SPECULAR = 2,
} xodk_gpu_material_source;

typedef struct xodk_gpu_color_material {
    xodk_gpu_material_source emission;
    xodk_gpu_material_source ambient;
    xodk_gpu_material_source diffuse;
    xodk_gpu_material_source specular;
    xodk_gpu_material_source back_emission;
    xodk_gpu_material_source back_ambient;
    xodk_gpu_material_source back_diffuse;
    xodk_gpu_material_source back_specular;
} xodk_gpu_color_material;

#define XODK_GPU_TEXTURE_STAGES 4
#define XODK_GPU_MODEL_VIEW_MATRICES 4
#define XODK_GPU_LIGHTS 8
#define XODK_GPU_PROGRAM_WORDS_PER_METHOD 8

typedef struct xodk_gpu_program_instruction {
    uint32_t words[4];
} xodk_gpu_program_instruction;

// A cursor in the push buffer.
typedef uint32_t *xodk_gpu_push;

// value placed in the bit field mask covers; a method all of whose parameters go to it (array methods).
#define XODK_GPU_FIELD(mask, value) ((((uint32_t)(value)) << __builtin_ctz(mask)) & (mask))
#define XODK_GPU_SAME_METHOD(method) (0x40000000u | (method))

// --- Raw methods

static inline xodk_gpu_push xodk_gpu_header_on(xodk_gpu_push push, xodk_gpu_subchannel subchannel, uint32_t method, uint32_t count)
{
    *push = (count << 18) | ((uint32_t)subchannel << 13) | method;
    return push + 1;
}

static inline xodk_gpu_push xodk_gpu_header(xodk_gpu_push push, uint32_t method, uint32_t count)
{
    return xodk_gpu_header_on(push, XODK_GPU_SUBCHANNEL_THREE_D, method, count);
}

static inline xodk_gpu_push xodk_gpu_word(xodk_gpu_push push, uint32_t value)
{
    *push = value;
    return push + 1;
}

static inline xodk_gpu_push xodk_gpu_float(xodk_gpu_push push, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return xodk_gpu_word(push, bits);
}

static inline xodk_gpu_push xodk_gpu_floats(xodk_gpu_push push, const float *values, uint32_t count)
{
    for (uint32_t index = 0; index < count; index++)
        push = xodk_gpu_float(push, values[index]);
    return push;
}

static inline xodk_gpu_push xodk_gpu_method(xodk_gpu_push push, uint32_t method, uint32_t value)
{
    return xodk_gpu_word(xodk_gpu_header(push, method, 1), value);
}

static inline xodk_gpu_push xodk_gpu_method_on(xodk_gpu_push push, xodk_gpu_subchannel subchannel, uint32_t method, uint32_t value)
{
    return xodk_gpu_word(xodk_gpu_header_on(push, subchannel, method, 1), value);
}

static inline xodk_gpu_push xodk_gpu_method2(xodk_gpu_push push, uint32_t method, uint32_t first, uint32_t second)
{
    push = xodk_gpu_header(push, method, 2);
    push = xodk_gpu_word(push, first);
    return xodk_gpu_word(push, second);
}

static inline xodk_gpu_push xodk_gpu_method3(xodk_gpu_push push, uint32_t method, uint32_t first, uint32_t second, uint32_t third)
{
    push = xodk_gpu_header(push, method, 3);
    push = xodk_gpu_word(push, first);
    push = xodk_gpu_word(push, second);
    return xodk_gpu_word(push, third);
}

static inline xodk_gpu_push xodk_gpu_method4(xodk_gpu_push push, uint32_t method, uint32_t first, uint32_t second, uint32_t third, uint32_t fourth)
{
    push = xodk_gpu_header(push, method, 4);
    push = xodk_gpu_word(push, first);
    push = xodk_gpu_word(push, second);
    push = xodk_gpu_word(push, third);
    return xodk_gpu_word(push, fourth);
}

static inline xodk_gpu_push xodk_gpu_method1f(xodk_gpu_push push, uint32_t method, float value)
{
    return xodk_gpu_float(xodk_gpu_header(push, method, 1), value);
}

static inline xodk_gpu_push xodk_gpu_method2f(xodk_gpu_push push, uint32_t method, float first, float second)
{
    push = xodk_gpu_header(push, method, 2);
    push = xodk_gpu_float(push, first);
    return xodk_gpu_float(push, second);
}

static inline xodk_gpu_push xodk_gpu_method3f(xodk_gpu_push push, uint32_t method, float first, float second, float third)
{
    push = xodk_gpu_header(push, method, 3);
    push = xodk_gpu_float(push, first);
    push = xodk_gpu_float(push, second);
    return xodk_gpu_float(push, third);
}

static inline xodk_gpu_push xodk_gpu_method4f(xodk_gpu_push push, uint32_t method, float first, float second, float third, float fourth)
{
    push = xodk_gpu_header(push, method, 4);
    push = xodk_gpu_float(push, first);
    push = xodk_gpu_float(push, second);
    push = xodk_gpu_float(push, third);
    return xodk_gpu_float(push, fourth);
}

static inline xodk_gpu_push xodk_gpu_matrix4x4(xodk_gpu_push push, uint32_t method, const float matrix[16])
{
    return xodk_gpu_floats(xodk_gpu_header(push, method, 16), matrix, 16);
}

static inline xodk_gpu_push xodk_gpu_matrix4x4_transposed(xodk_gpu_push push, uint32_t method, const float matrix[16])
{
    push = xodk_gpu_header(push, method, 16);
    for (int column = 0; column < 4; column++) {
        for (int row = 0; row < 4; row++)
            push = xodk_gpu_float(push, matrix[row * 4 + column]);
    }
    return push;
}

static inline xodk_gpu_push xodk_gpu_matrix4x3(xodk_gpu_push push, uint32_t method, const float matrix[16])
{
    return xodk_gpu_floats(xodk_gpu_header(push, method, 12), matrix, 12);
}

// --- Drawing

static inline xodk_gpu_push xodk_gpu_begin(xodk_gpu_push push, xodk_gpu_primitive primitive)
{
    return xodk_gpu_method(push, NV097_SET_BEGIN_END, primitive);
}

static inline xodk_gpu_push xodk_gpu_end(xodk_gpu_push push)
{
    return xodk_gpu_method(push, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
}

static inline xodk_gpu_push xodk_gpu_draw_arrays(xodk_gpu_push push, uint32_t start, uint32_t count)
{
    assert(count >= 1 && count <= 256);
    uint32_t value = XODK_GPU_FIELD(NV097_DRAW_ARRAYS_COUNT, count - 1) | XODK_GPU_FIELD(NV097_DRAW_ARRAYS_START_INDEX, start);
    return xodk_gpu_method(push, XODK_GPU_SAME_METHOD(NV097_DRAW_ARRAYS), value);
}

static inline xodk_gpu_push xodk_gpu_elements16(xodk_gpu_push push, const uint16_t *indices, uint32_t count)
{
    assert(count % 2 == 0);
    push = xodk_gpu_header(push, XODK_GPU_SAME_METHOD(NV097_ARRAY_ELEMENT16), count / 2);
    memcpy(push, indices, count * sizeof(uint16_t));
    return push + count / 2;
}

static inline xodk_gpu_push xodk_gpu_elements32(xodk_gpu_push push, const uint32_t *indices, uint32_t count)
{
    push = xodk_gpu_header(push, XODK_GPU_SAME_METHOD(NV097_ARRAY_ELEMENT32), count);
    memcpy(push, indices, count * sizeof(uint32_t));
    return push + count;
}

static inline xodk_gpu_push xodk_gpu_vertex3f(xodk_gpu_push push, float x, float y, float z)
{
    return xodk_gpu_method3f(push, NV097_SET_VERTEX3F, x, y, z);
}

static inline xodk_gpu_push xodk_gpu_vertex4f(xodk_gpu_push push, float x, float y, float z, float w)
{
    return xodk_gpu_method4f(push, NV097_SET_VERTEX4F, x, y, z, w);
}

static inline xodk_gpu_push xodk_gpu_set_vertex_data2f(xodk_gpu_push push, xodk_gpu_vertex_attribute attribute, float x, float y)
{
    return xodk_gpu_method2f(push, NV097_SET_VERTEX_DATA2F_M + attribute * 8, x, y);
}

static inline xodk_gpu_push xodk_gpu_set_vertex_data4f(xodk_gpu_push push, xodk_gpu_vertex_attribute attribute, float x, float y, float z, float w)
{
    return xodk_gpu_method4f(push, NV097_SET_VERTEX_DATA4F_M + attribute * 16, x, y, z, w);
}

static inline uint32_t xodk_gpu_pack_shorts(int16_t low, int16_t high)
{
    return ((uint32_t)(uint16_t)high << 16) | (uint16_t)low;
}

static inline xodk_gpu_push xodk_gpu_set_vertex_data2s(xodk_gpu_push push, xodk_gpu_vertex_attribute attribute, int16_t x, int16_t y)
{
    return xodk_gpu_method(push, NV097_SET_VERTEX_DATA2S + attribute * 4, xodk_gpu_pack_shorts(x, y));
}

static inline xodk_gpu_push xodk_gpu_set_vertex_data4s(xodk_gpu_push push, xodk_gpu_vertex_attribute attribute, int16_t x, int16_t y, int16_t z,
                                                       int16_t w)
{
    return xodk_gpu_method2(push, NV097_SET_VERTEX_DATA4S_M + attribute * 8, xodk_gpu_pack_shorts(x, y), xodk_gpu_pack_shorts(z, w));
}

static inline xodk_gpu_push xodk_gpu_set_vertex_data4ub(xodk_gpu_push push, xodk_gpu_vertex_attribute attribute, uint8_t x, uint8_t y, uint8_t z,
                                                        uint8_t w)
{
    uint32_t packed = ((uint32_t)w << 24) | ((uint32_t)z << 16) | ((uint32_t)y << 8) | x;
    return xodk_gpu_method(push, NV097_SET_VERTEX_DATA4UB + attribute * 4, packed);
}

static inline xodk_gpu_push xodk_gpu_set_color4f(xodk_gpu_push push, float red, float green, float blue, float alpha)
{
    return xodk_gpu_set_vertex_data4f(push, XODK_GPU_ATTRIBUTE_DIFFUSE, red, green, blue, alpha);
}

static inline xodk_gpu_push xodk_gpu_set_color4ub(xodk_gpu_push push, uint8_t red, uint8_t green, uint8_t blue, uint8_t alpha)
{
    return xodk_gpu_set_vertex_data4ub(push, XODK_GPU_ATTRIBUTE_DIFFUSE, red, green, blue, alpha);
}

static inline xodk_gpu_push xodk_gpu_set_texture_coordinates(xodk_gpu_push push, uint32_t stage, float s, float t, float r)
{
    xodk_gpu_vertex_attribute attribute = (xodk_gpu_vertex_attribute)(XODK_GPU_ATTRIBUTE_TEXTURE0 + stage);
    return xodk_gpu_set_vertex_data4f(push, attribute, s, t, r, 1.0f);
}

static inline xodk_gpu_push xodk_gpu_set_vertex_array_format(xodk_gpu_push push, xodk_gpu_vertex_attribute attribute, xodk_gpu_vertex_format format,
                                                             uint32_t size, uint32_t stride)
{
    uint32_t value = XODK_GPU_FIELD(NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE, format) | XODK_GPU_FIELD(NV097_SET_VERTEX_DATA_ARRAY_FORMAT_SIZE, size)
                     | XODK_GPU_FIELD(NV097_SET_VERTEX_DATA_ARRAY_FORMAT_STRIDE, stride);
    return xodk_gpu_method(push, NV097_SET_VERTEX_DATA_ARRAY_FORMAT + attribute * 4, value);
}

static inline xodk_gpu_push xodk_gpu_set_vertex_array_offset(xodk_gpu_push push, xodk_gpu_vertex_attribute attribute, uint32_t physical_address)
{
    return xodk_gpu_method(push, NV097_SET_VERTEX_DATA_ARRAY_OFFSET + attribute * 4, physical_address);
}

static inline xodk_gpu_push xodk_gpu_set_edge_flag_enabled(xodk_gpu_push push, bool enabled)
{
    return xodk_gpu_method(push, NV097_SET_EDGE_FLAG, enabled ? 1 : 0);
}

// --- Engine control and clearing

static inline xodk_gpu_push xodk_gpu_no_operation(xodk_gpu_push push, uint32_t parameter)
{
    return xodk_gpu_method(push, NV097_NO_OPERATION, parameter);
}

static inline xodk_gpu_push xodk_gpu_wait_for_idle_method(xodk_gpu_push push)
{
    return xodk_gpu_method(push, NV097_WAIT_FOR_IDLE, 0);
}

static inline xodk_gpu_push xodk_gpu_set_object(xodk_gpu_push push, uint32_t handle)
{
    return xodk_gpu_method(push, NV097_SET_OBJECT, handle);
}

static inline xodk_gpu_push xodk_gpu_clear_surface(xodk_gpu_push push, uint32_t flags)
{
    return xodk_gpu_method(push, NV097_CLEAR_SURFACE, flags);
}

static inline xodk_gpu_push xodk_gpu_set_clear_rectangle_horizontal(xodk_gpu_push push, uint32_t first, uint32_t end)
{
    return xodk_gpu_method(push, NV097_SET_CLEAR_RECT_HORIZONTAL, ((end - 1) << 16) | first);
}

static inline xodk_gpu_push xodk_gpu_set_clear_rectangle_vertical(xodk_gpu_push push, uint32_t first, uint32_t end)
{
    return xodk_gpu_method(push, NV097_SET_CLEAR_RECT_VERTICAL, ((end - 1) << 16) | first);
}

static inline xodk_gpu_push xodk_gpu_set_color_clear_value(xodk_gpu_push push, uint32_t color)
{
    return xodk_gpu_method(push, NV097_SET_COLOR_CLEAR_VALUE, color);
}

static inline xodk_gpu_push xodk_gpu_set_depth_stencil_clear_value(xodk_gpu_push push, uint32_t value)
{
    return xodk_gpu_method(push, NV097_SET_ZSTENCIL_CLEAR_VALUE, value);
}

// --- Viewport and clipping

static inline xodk_gpu_push xodk_gpu_set_viewport_offset(xodk_gpu_push push, float x, float y, float z, float w)
{
    return xodk_gpu_method4f(push, NV097_SET_VIEWPORT_OFFSET, x, y, z, w);
}

static inline xodk_gpu_push xodk_gpu_set_viewport_scale(xodk_gpu_push push, float x, float y, float z, float w)
{
    return xodk_gpu_method4f(push, NV097_SET_VIEWPORT_SCALE, x, y, z, w);
}

static inline xodk_gpu_push xodk_gpu_set_clip_min(xodk_gpu_push push, float z_near)
{
    return xodk_gpu_method1f(push, NV097_SET_CLIP_MIN, z_near);
}

static inline xodk_gpu_push xodk_gpu_set_clip_max(xodk_gpu_push push, float z_far)
{
    return xodk_gpu_method1f(push, NV097_SET_CLIP_MAX, z_far);
}

static inline xodk_gpu_push xodk_gpu_set_scissor_rectangle(xodk_gpu_push push, bool inclusive, uint32_t x, uint32_t y, uint32_t width, uint32_t height)
{
    push = xodk_gpu_method(push, NV097_SET_WINDOW_CLIP_TYPE, inclusive ? 1 : 0);
    push = xodk_gpu_method(push, NV097_SET_WINDOW_CLIP_HORIZONTAL, ((x + width) << 16) | x);
    return xodk_gpu_method(push, NV097_SET_WINDOW_CLIP_VERTICAL, ((y + height) << 16) | y);
}

// --- Rasterisation and tests

static inline xodk_gpu_push xodk_gpu_set_control0(xodk_gpu_push push, bool stencil_write, bool float_depth, bool perspective_depth,
                                                  bool perspective_texturing, bool convert_ycbcr)
{
    uint32_t value = (stencil_write ? NV097_SET_CONTROL0_STENCIL_WRITE_ENABLE : 0) | (float_depth ? NV097_SET_CONTROL0_Z_FORMAT_FLOAT : 0)
                     | (perspective_depth ? NV097_SET_CONTROL0_Z_PERSPECTIVE_ENABLE : 0)
                     | (perspective_texturing ? NV097_SET_CONTROL0_TEXTURE_PERSPECTIVE_ENABLE : 0)
                     | (convert_ycbcr ? NV097_SET_CONTROL0_COLOR_SPACE_CONVERT_CRYCB_TO_RGB : 0);
    return xodk_gpu_method(push, NV097_SET_CONTROL0, value);
}

static inline xodk_gpu_push xodk_gpu_set_alpha_test_enabled(xodk_gpu_push push, bool enabled)
{
    return xodk_gpu_method(push, NV097_SET_ALPHA_TEST_ENABLE, enabled ? 1 : 0);
}

static inline xodk_gpu_push xodk_gpu_set_alpha_function(xodk_gpu_push push, xodk_gpu_compare_function function)
{
    return xodk_gpu_method(push, NV097_SET_ALPHA_FUNC, function);
}

static inline xodk_gpu_push xodk_gpu_set_alpha_reference(xodk_gpu_push push, uint8_t reference)
{
    return xodk_gpu_method(push, NV097_SET_ALPHA_REF, reference);
}

static inline xodk_gpu_push xodk_gpu_set_blend_enabled(xodk_gpu_push push, bool enabled)
{
    return xodk_gpu_method(push, NV097_SET_BLEND_ENABLE, enabled ? 1 : 0);
}

static inline xodk_gpu_push xodk_gpu_set_blend_source_factor(xodk_gpu_push push, xodk_gpu_blend_factor factor)
{
    return xodk_gpu_method(push, NV097_SET_BLEND_FUNC_SFACTOR, factor);
}

static inline xodk_gpu_push xodk_gpu_set_blend_destination_factor(xodk_gpu_push push, xodk_gpu_blend_factor factor)
{
    return xodk_gpu_method(push, NV097_SET_BLEND_FUNC_DFACTOR, factor);
}

static inline xodk_gpu_push xodk_gpu_set_blend_equation(xodk_gpu_push push, xodk_gpu_blend_equation equation)
{
    return xodk_gpu_method(push, NV097_SET_BLEND_EQUATION, equation);
}

static inline xodk_gpu_push xodk_gpu_set_cull_face_enabled(xodk_gpu_push push, bool enabled)
{
    return xodk_gpu_method(push, NV097_SET_CULL_FACE_ENABLE, enabled ? 1 : 0);
}

static inline xodk_gpu_push xodk_gpu_set_cull_face(xodk_gpu_push push, xodk_gpu_cull_face face)
{
    return xodk_gpu_method(push, NV097_SET_CULL_FACE, face);
}

static inline xodk_gpu_push xodk_gpu_set_front_face(xodk_gpu_push push, xodk_gpu_front_face face)
{
    return xodk_gpu_method(push, NV097_SET_FRONT_FACE, face);
}

static inline xodk_gpu_push xodk_gpu_set_front_polygon_mode(xodk_gpu_push push, xodk_gpu_polygon_mode mode)
{
    return xodk_gpu_method(push, NV097_SET_FRONT_POLYGON_MODE, mode);
}

static inline xodk_gpu_push xodk_gpu_set_back_polygon_mode(xodk_gpu_push push, xodk_gpu_polygon_mode mode)
{
    return xodk_gpu_method(push, NV097_SET_BACK_POLYGON_MODE, mode);
}

static inline xodk_gpu_push xodk_gpu_set_depth_test_enabled(xodk_gpu_push push, bool enabled)
{
    return xodk_gpu_method(push, NV097_SET_DEPTH_TEST_ENABLE, enabled ? 1 : 0);
}

static inline xodk_gpu_push xodk_gpu_set_depth_function(xodk_gpu_push push, xodk_gpu_compare_function function)
{
    return xodk_gpu_method(push, NV097_SET_DEPTH_FUNC, function);
}

static inline xodk_gpu_push xodk_gpu_set_depth_mask(xodk_gpu_push push, bool write_depth)
{
    return xodk_gpu_method(push, NV097_SET_DEPTH_MASK, write_depth ? 1 : 0);
}

static inline xodk_gpu_push xodk_gpu_set_color_mask(xodk_gpu_push push, uint32_t channels)
{
    return xodk_gpu_method(push, NV097_SET_COLOR_MASK, channels);
}

static inline xodk_gpu_push xodk_gpu_set_dither_enabled(xodk_gpu_push push, bool enabled)
{
    return xodk_gpu_method(push, NV097_SET_DITHER_ENABLE, enabled ? 1 : 0);
}

static inline xodk_gpu_push xodk_gpu_set_shade_model(xodk_gpu_push push, xodk_gpu_shade_model model)
{
    return xodk_gpu_method(push, NV097_SET_SHADE_MODEL, model);
}

static inline xodk_gpu_push xodk_gpu_set_stencil_test_enabled(xodk_gpu_push push, bool enabled)
{
    return xodk_gpu_method(push, NV097_SET_STENCIL_TEST_ENABLE, enabled ? 1 : 0);
}

static inline xodk_gpu_push xodk_gpu_set_stencil_function(xodk_gpu_push push, xodk_gpu_compare_function function)
{
    return xodk_gpu_method(push, NV097_SET_STENCIL_FUNC, function);
}

static inline xodk_gpu_push xodk_gpu_set_stencil_reference(xodk_gpu_push push, uint32_t reference)
{
    return xodk_gpu_method(push, NV097_SET_STENCIL_FUNC_REF, reference);
}

static inline xodk_gpu_push xodk_gpu_set_stencil_function_mask(xodk_gpu_push push, uint32_t mask)
{
    return xodk_gpu_method(push, NV097_SET_STENCIL_FUNC_MASK, mask);
}

static inline xodk_gpu_push xodk_gpu_set_stencil_write_mask(xodk_gpu_push push, uint32_t mask)
{
    return xodk_gpu_method(push, NV097_SET_STENCIL_MASK, mask);
}

static inline xodk_gpu_push xodk_gpu_set_stencil_operation_fail(xodk_gpu_push push, xodk_gpu_stencil_operation operation)
{
    return xodk_gpu_method(push, NV097_SET_STENCIL_OP_FAIL, operation);
}

static inline xodk_gpu_push xodk_gpu_set_stencil_operation_depth_fail(xodk_gpu_push push, xodk_gpu_stencil_operation operation)
{
    return xodk_gpu_method(push, NV097_SET_STENCIL_OP_ZFAIL, operation);
}

static inline xodk_gpu_push xodk_gpu_set_stencil_operation_pass(xodk_gpu_push push, xodk_gpu_stencil_operation operation)
{
    return xodk_gpu_method(push, NV097_SET_STENCIL_OP_ZPASS, operation);
}

// --- Fog

static inline xodk_gpu_push xodk_gpu_set_fog_enabled(xodk_gpu_push push, bool enabled)
{
    return xodk_gpu_method(push, NV097_SET_FOG_ENABLE, enabled ? 1 : 0);
}

static inline xodk_gpu_push xodk_gpu_set_fog_mode(xodk_gpu_push push, xodk_gpu_fog_mode mode)
{
    return xodk_gpu_method(push, NV097_SET_FOG_MODE, mode);
}

static inline xodk_gpu_push xodk_gpu_set_fog_source(xodk_gpu_push push, xodk_gpu_fog_source source)
{
    return xodk_gpu_method(push, NV097_SET_FOG_GEN_MODE, source);
}

static inline xodk_gpu_push xodk_gpu_set_fog_color(xodk_gpu_push push, uint32_t color)
{
    return xodk_gpu_method(push, NV097_SET_FOG_COLOR, color);
}

static inline xodk_gpu_push xodk_gpu_set_fog_parameters(xodk_gpu_push push, float bias, float scale)
{
    return xodk_gpu_method3f(push, NV097_SET_FOG_PARAMS, bias, scale, 0.0f);
}

static inline xodk_gpu_push xodk_gpu_set_fog_plane(xodk_gpu_push push, float a, float b, float c, float d)
{
    return xodk_gpu_method4f(push, NV097_SET_FOG_PLANE, a, b, c, d);
}

// --- Transform

static inline xodk_gpu_push xodk_gpu_set_transform_mode(xodk_gpu_push push, xodk_gpu_transform_mode mode, xodk_gpu_transform_range range)
{
    uint32_t value = XODK_GPU_FIELD(NV097_SET_TRANSFORM_EXECUTION_MODE_MODE, mode) | XODK_GPU_FIELD(NV097_SET_TRANSFORM_EXECUTION_MODE_RANGE_MODE, range);
    return xodk_gpu_method(push, NV097_SET_TRANSFORM_EXECUTION_MODE, value);
}

static inline xodk_gpu_push xodk_gpu_set_skin_mode(xodk_gpu_push push, xodk_gpu_skin_mode mode)
{
    return xodk_gpu_method(push, NV097_SET_SKIN_MODE, mode);
}

static inline xodk_gpu_push xodk_gpu_set_normalization_enabled(xodk_gpu_push push, bool enabled)
{
    return xodk_gpu_method(push, NV097_SET_NORMALIZATION_ENABLE, enabled ? 1 : 0);
}

static inline xodk_gpu_push xodk_gpu_set_model_view_matrix(xodk_gpu_push push, uint32_t weight, const float matrix[16])
{
    assert(weight < XODK_GPU_MODEL_VIEW_MATRICES);
    return xodk_gpu_matrix4x4(push, NV097_SET_MODEL_VIEW_MATRIX + weight * 64, matrix);
}

static inline xodk_gpu_push xodk_gpu_set_inverse_model_view_matrix(xodk_gpu_push push, uint32_t weight, const float matrix[16])
{
    assert(weight < XODK_GPU_MODEL_VIEW_MATRICES);
    return xodk_gpu_matrix4x4(push, NV097_SET_INVERSE_MODEL_VIEW_MATRIX + weight * 64, matrix);
}

static inline xodk_gpu_push xodk_gpu_set_projection_matrix(xodk_gpu_push push, const float matrix[16])
{
    return xodk_gpu_matrix4x4(push, NV097_SET_PROJECTION_MATRIX, matrix);
}

static inline xodk_gpu_push xodk_gpu_set_composite_matrix(xodk_gpu_push push, const float matrix[16])
{
    return xodk_gpu_matrix4x4(push, NV097_SET_COMPOSITE_MATRIX, matrix);
}

static inline xodk_gpu_push xodk_gpu_set_texture_matrix_enabled(xodk_gpu_push push, uint32_t stage, bool enabled)
{
    assert(stage < XODK_GPU_TEXTURE_STAGES);
    return xodk_gpu_method(push, NV097_SET_TEXTURE_MATRIX_ENABLE + stage * 4, enabled ? 1 : 0);
}

static inline xodk_gpu_push xodk_gpu_set_texture_matrix(xodk_gpu_push push, uint32_t stage, const float matrix[16])
{
    assert(stage < XODK_GPU_TEXTURE_STAGES);
    return xodk_gpu_matrix4x4(push, NV097_SET_TEXTURE_MATRIX + stage * 64, matrix);
}

static inline xodk_gpu_push xodk_gpu_set_texture_generation(xodk_gpu_push push, uint32_t stage, xodk_gpu_texture_coordinate coordinate,
                                                            xodk_gpu_texture_generation generation)
{
    assert(stage < XODK_GPU_TEXTURE_STAGES);
    return xodk_gpu_method(push, NV097_SET_TEXGEN_S + coordinate * 4 + stage * 16, generation);
}

static inline xodk_gpu_push xodk_gpu_set_program_load_address(xodk_gpu_push push, uint32_t address)
{
    return xodk_gpu_method(push, NV097_SET_TRANSFORM_PROGRAM_LOAD, address);
}

static inline xodk_gpu_push xodk_gpu_set_program_start_address(xodk_gpu_push push, uint32_t address)
{
    return xodk_gpu_method(push, NV097_SET_TRANSFORM_PROGRAM_START, address);
}

static inline xodk_gpu_push xodk_gpu_set_constant_load_address(xodk_gpu_push push, uint32_t address)
{
    return xodk_gpu_method(push, NV097_SET_TRANSFORM_CONSTANT_LOAD, address);
}

static inline xodk_gpu_push xodk_gpu_set_program_constant_write_enabled(xodk_gpu_push push, bool enabled)
{
    return xodk_gpu_method(push, NV097_SET_TRANSFORM_PROGRAM_CXT_WRITE_EN, enabled ? 1 : 0);
}

static inline xodk_gpu_push xodk_gpu_load_program(xodk_gpu_push push, const xodk_gpu_program_instruction *instructions, uint32_t count)
{
    assert(count <= XODK_GPU_PROGRAM_WORDS_PER_METHOD);
    push = xodk_gpu_header(push, NV097_SET_TRANSFORM_PROGRAM, count * 4);
    for (uint32_t index = 0; index < count; index++) {
        for (int word = 0; word < 4; word++)
            push = xodk_gpu_word(push, instructions[index].words[word]);
    }
    return push;
}

static inline xodk_gpu_push xodk_gpu_load_constants(xodk_gpu_push push, const float *vectors, uint32_t count)
{
    assert(count <= XODK_GPU_PROGRAM_WORDS_PER_METHOD);
    return xodk_gpu_floats(xodk_gpu_header(push, NV097_SET_TRANSFORM_CONSTANT, count * 4), vectors, count * 4);
}

// --- Lighting

static inline xodk_gpu_push xodk_gpu_set_lighting_enabled(xodk_gpu_push push, bool enabled)
{
    return xodk_gpu_method(push, NV097_SET_LIGHTING_ENABLE, enabled ? 1 : 0);
}

static inline xodk_gpu_push xodk_gpu_set_specular_enabled(xodk_gpu_push push, bool enabled)
{
    return xodk_gpu_method(push, NV097_SET_SPECULAR_ENABLE, enabled ? 1 : 0);
}

static inline xodk_gpu_push xodk_gpu_set_two_sided_lighting_enabled(xodk_gpu_push push, bool enabled)
{
    return xodk_gpu_method(push, NV097_SET_TWO_SIDE_LIGHT_EN, enabled ? 1 : 0);
}

static inline xodk_gpu_push xodk_gpu_set_light_types(xodk_gpu_push push, const xodk_gpu_light_type types[XODK_GPU_LIGHTS])
{
    uint32_t value = 0;
    for (uint32_t light = 0; light < XODK_GPU_LIGHTS; light++)
        value |= (uint32_t)types[light] << (light * 2);
    return xodk_gpu_method(push, NV097_SET_LIGHT_ENABLE_MASK, value);
}

static inline xodk_gpu_push xodk_gpu_set_color_material(xodk_gpu_push push, const xodk_gpu_color_material *sources)
{
    uint32_t value = ((sources->emission & 3) << 0) | ((sources->ambient & 3) << 2) | ((sources->diffuse & 3) << 4) | ((sources->specular & 3) << 6)
                     | ((sources->back_emission & 3) << 8) | ((sources->back_ambient & 3) << 10) | ((sources->back_diffuse & 3) << 12)
                     | ((sources->back_specular & 3) << 14);
    return xodk_gpu_method(push, NV097_SET_COLOR_MATERIAL, value);
}

static inline xodk_gpu_push xodk_gpu_set_specular_parameters(xodk_gpu_push push, const float coefficients[6])
{
    return xodk_gpu_floats(xodk_gpu_header(push, NV097_SET_SPECULAR_PARAMS, 6), coefficients, 6);
}

static inline xodk_gpu_push xodk_gpu_set_back_specular_parameters(xodk_gpu_push push, const float coefficients[6])
{
    return xodk_gpu_floats(xodk_gpu_header(push, NV097_SET_BACK_SPECULAR_PARAMS, 6), coefficients, 6);
}

static inline xodk_gpu_push xodk_gpu_set_scene_ambient_color(xodk_gpu_push push, float red, float green, float blue)
{
    return xodk_gpu_method3f(push, NV097_SET_SCENE_AMBIENT_COLOR, red, green, blue);
}

static inline xodk_gpu_push xodk_gpu_set_back_scene_ambient_color(xodk_gpu_push push, float red, float green, float blue)
{
    return xodk_gpu_method3f(push, NV097_SET_BACK_SCENE_AMBIENT_COLOR, red, green, blue);
}

static inline xodk_gpu_push xodk_gpu_set_material_emission(xodk_gpu_push push, float red, float green, float blue)
{
    return xodk_gpu_method3f(push, NV097_SET_MATERIAL_EMISSION, red, green, blue);
}

static inline xodk_gpu_push xodk_gpu_set_back_material_emission(xodk_gpu_push push, float red, float green, float blue)
{
    return xodk_gpu_method3f(push, NV097_SET_BACK_MATERIAL_EMISSION, red, green, blue);
}

static inline xodk_gpu_push xodk_gpu_set_material_alpha(xodk_gpu_push push, float alpha)
{
    return xodk_gpu_method1f(push, NV097_SET_MATERIAL_ALPHA, alpha);
}

static inline xodk_gpu_push xodk_gpu_set_back_material_alpha(xodk_gpu_push push, float alpha)
{
    return xodk_gpu_method1f(push, NV097_SET_BACK_MATERIAL_ALPHA, alpha);
}

// A light's methods: front ones at 128-byte steps, back ones at 64-byte steps.
static inline uint32_t xodk_gpu_light_method(uint32_t method, uint32_t light)
{
    assert(light < XODK_GPU_LIGHTS);
    return method + light * 128;
}

static inline uint32_t xodk_gpu_back_light_method(uint32_t method, uint32_t light)
{
    assert(light < XODK_GPU_LIGHTS);
    return method + light * 64;
}

static inline xodk_gpu_push xodk_gpu_set_light_ambient_color(xodk_gpu_push push, uint32_t light, float red, float green, float blue)
{
    return xodk_gpu_method3f(push, xodk_gpu_light_method(NV097_SET_LIGHT_AMBIENT_COLOR, light), red, green, blue);
}

static inline xodk_gpu_push xodk_gpu_set_light_diffuse_color(xodk_gpu_push push, uint32_t light, float red, float green, float blue)
{
    return xodk_gpu_method3f(push, xodk_gpu_light_method(NV097_SET_LIGHT_DIFFUSE_COLOR, light), red, green, blue);
}

static inline xodk_gpu_push xodk_gpu_set_light_specular_color(xodk_gpu_push push, uint32_t light, float red, float green, float blue)
{
    return xodk_gpu_method3f(push, xodk_gpu_light_method(NV097_SET_LIGHT_SPECULAR_COLOR, light), red, green, blue);
}

static inline xodk_gpu_push xodk_gpu_set_back_light_ambient_color(xodk_gpu_push push, uint32_t light, float red, float green, float blue)
{
    return xodk_gpu_method3f(push, xodk_gpu_back_light_method(NV097_SET_BACK_LIGHT_AMBIENT_COLOR, light), red, green, blue);
}

static inline xodk_gpu_push xodk_gpu_set_back_light_diffuse_color(xodk_gpu_push push, uint32_t light, float red, float green, float blue)
{
    return xodk_gpu_method3f(push, xodk_gpu_back_light_method(NV097_SET_BACK_LIGHT_DIFFUSE_COLOR, light), red, green, blue);
}

static inline xodk_gpu_push xodk_gpu_set_back_light_specular_color(xodk_gpu_push push, uint32_t light, float red, float green, float blue)
{
    return xodk_gpu_method3f(push, xodk_gpu_back_light_method(NV097_SET_BACK_LIGHT_SPECULAR_COLOR, light), red, green, blue);
}

static inline xodk_gpu_push xodk_gpu_set_light_local_range(xodk_gpu_push push, uint32_t light, float range)
{
    return xodk_gpu_method1f(push, xodk_gpu_light_method(NV097_SET_LIGHT_LOCAL_RANGE, light), range);
}

static inline xodk_gpu_push xodk_gpu_set_light_local_position(xodk_gpu_push push, uint32_t light, float x, float y, float z)
{
    return xodk_gpu_method3f(push, xodk_gpu_light_method(NV097_SET_LIGHT_LOCAL_POSITION, light), x, y, z);
}

static inline xodk_gpu_push xodk_gpu_set_light_local_attenuation(xodk_gpu_push push, uint32_t light, float constant, float linear, float quadratic)
{
    return xodk_gpu_method3f(push, xodk_gpu_light_method(NV097_SET_LIGHT_LOCAL_ATTENUATION, light), constant, linear, quadratic);
}

static inline xodk_gpu_push xodk_gpu_set_light_infinite_direction(xodk_gpu_push push, uint32_t light, float x, float y, float z)
{
    return xodk_gpu_method3f(push, xodk_gpu_light_method(NV097_SET_LIGHT_INFINITE_DIRECTION, light), x, y, z);
}

static inline xodk_gpu_push xodk_gpu_set_light_infinite_half_vector(xodk_gpu_push push, uint32_t light, float x, float y, float z)
{
    return xodk_gpu_method3f(push, xodk_gpu_light_method(NV097_SET_LIGHT_INFINITE_HALF_VECTOR, light), x, y, z);
}

static inline xodk_gpu_push xodk_gpu_set_light_spot_direction(xodk_gpu_push push, uint32_t light, float x, float y, float z, float w)
{
    return xodk_gpu_method4f(push, xodk_gpu_light_method(NV097_SET_LIGHT_SPOT_DIRECTION, light), x, y, z, w);
}

static inline xodk_gpu_push xodk_gpu_set_light_spot_falloff(xodk_gpu_push push, uint32_t light, float x, float y, float z)
{
    return xodk_gpu_method3f(push, xodk_gpu_light_method(NV097_SET_LIGHT_SPOT_FALLOFF, light), x, y, z);
}

// --- Textures (per stage, 0 to 3)

static inline uint32_t xodk_gpu_texture_method(uint32_t method, uint32_t stage)
{
    assert(stage < XODK_GPU_TEXTURE_STAGES);
    return method + stage * 64;
}

static inline xodk_gpu_push xodk_gpu_set_texture_offset(xodk_gpu_push push, uint32_t stage, uint32_t physical_address)
{
    return xodk_gpu_method(push, xodk_gpu_texture_method(NV097_SET_TEXTURE_OFFSET, stage), physical_address);
}

static inline xodk_gpu_push xodk_gpu_set_texture_format(xodk_gpu_push push, uint32_t stage, uint32_t dma_object, bool cube_map,
                                                        xodk_gpu_border_source border_source, uint32_t dimensions, xodk_gpu_texture_format format,
                                                        uint32_t mipmap_levels, uint32_t log2_width, uint32_t log2_height, uint32_t log2_depth)
{
    uint32_t value = XODK_GPU_FIELD(NV097_SET_TEXTURE_FORMAT_CONTEXT_DMA, dma_object) | XODK_GPU_FIELD(NV097_SET_TEXTURE_FORMAT_CUBEMAP_ENABLE, cube_map ? 1 : 0)
                     | XODK_GPU_FIELD(NV097_SET_TEXTURE_FORMAT_BORDER_SOURCE, border_source)
                     | XODK_GPU_FIELD(NV097_SET_TEXTURE_FORMAT_DIMENSIONALITY, dimensions) | XODK_GPU_FIELD(NV097_SET_TEXTURE_FORMAT_COLOR, format)
                     | XODK_GPU_FIELD(NV097_SET_TEXTURE_FORMAT_MIPMAP_LEVELS, mipmap_levels)
                     | XODK_GPU_FIELD(NV097_SET_TEXTURE_FORMAT_BASE_SIZE_U, log2_width) | XODK_GPU_FIELD(NV097_SET_TEXTURE_FORMAT_BASE_SIZE_V, log2_height)
                     | XODK_GPU_FIELD(NV097_SET_TEXTURE_FORMAT_BASE_SIZE_P, log2_depth);
    return xodk_gpu_method(push, xodk_gpu_texture_method(NV097_SET_TEXTURE_FORMAT, stage), value);
}

static inline xodk_gpu_push xodk_gpu_set_texture_address(xodk_gpu_push push, uint32_t stage, xodk_gpu_texture_address u, bool wrap_u,
                                                         xodk_gpu_texture_address v, bool wrap_v, xodk_gpu_texture_address p, bool wrap_p, bool wrap_q)
{
    uint32_t value = (uint32_t)u | ((wrap_u ? 1u : 0u) << 4) | ((uint32_t)v << 8) | ((wrap_v ? 1u : 0u) << 12) | ((uint32_t)p << 16)
                     | ((wrap_p ? 1u : 0u) << 20) | ((wrap_q ? 1u : 0u) << 24);
    return xodk_gpu_method(push, xodk_gpu_texture_method(NV097_SET_TEXTURE_ADDRESS, stage), value);
}

static inline xodk_gpu_push xodk_gpu_set_texture_control0(xodk_gpu_push push, uint32_t stage, bool enabled, uint32_t minimum_lod, uint32_t maximum_lod)
{
    uint32_t value = (enabled ? NV097_SET_TEXTURE_CONTROL0_ENABLE : 0) | XODK_GPU_FIELD(NV097_SET_TEXTURE_CONTROL0_MIN_LOD_CLAMP, minimum_lod)
                     | XODK_GPU_FIELD(NV097_SET_TEXTURE_CONTROL0_MAX_LOD_CLAMP, maximum_lod);
    return xodk_gpu_method(push, xodk_gpu_texture_method(NV097_SET_TEXTURE_CONTROL0, stage), value);
}

static inline xodk_gpu_push xodk_gpu_set_texture_pitch(xodk_gpu_push push, uint32_t stage, uint32_t pitch)
{
    return xodk_gpu_method(push, xodk_gpu_texture_method(NV097_SET_TEXTURE_CONTROL1, stage), XODK_GPU_FIELD(NV097_SET_TEXTURE_CONTROL1_IMAGE_PITCH, pitch));
}

static inline xodk_gpu_push xodk_gpu_set_texture_filter(xodk_gpu_push push, uint32_t stage, uint32_t lod_bias, xodk_gpu_convolution_kernel kernel,
                                                        xodk_gpu_texture_filter minification, xodk_gpu_texture_filter magnification, bool red_signed,
                                                        bool green_signed, bool blue_signed, bool alpha_signed)
{
    uint32_t value = XODK_GPU_FIELD(NV097_SET_TEXTURE_FILTER_MIPMAP_LOD_BIAS, lod_bias) | XODK_GPU_FIELD(NV097_SET_TEXTURE_FILTER_CONVOLUTION_KERNEL, kernel)
                     | XODK_GPU_FIELD(NV097_SET_TEXTURE_FILTER_MIN, minification) | XODK_GPU_FIELD(NV097_SET_TEXTURE_FILTER_MAG, magnification)
                     | XODK_GPU_FIELD(NV097_SET_TEXTURE_FILTER_ASIGNED, alpha_signed ? 1 : 0)
                     | XODK_GPU_FIELD(NV097_SET_TEXTURE_FILTER_RSIGNED, red_signed ? 1 : 0)
                     | XODK_GPU_FIELD(NV097_SET_TEXTURE_FILTER_GSIGNED, green_signed ? 1 : 0)
                     | XODK_GPU_FIELD(NV097_SET_TEXTURE_FILTER_BSIGNED, blue_signed ? 1 : 0);
    return xodk_gpu_method(push, xodk_gpu_texture_method(NV097_SET_TEXTURE_FILTER, stage), value);
}

static inline xodk_gpu_push xodk_gpu_set_texture_image_rectangle(xodk_gpu_push push, uint32_t stage, uint32_t width, uint32_t height)
{
    uint32_t value = XODK_GPU_FIELD(NV097_SET_TEXTURE_IMAGE_RECT_WIDTH, width) | XODK_GPU_FIELD(NV097_SET_TEXTURE_IMAGE_RECT_HEIGHT, height);
    return xodk_gpu_method(push, xodk_gpu_texture_method(NV097_SET_TEXTURE_IMAGE_RECT, stage), value);
}

static inline xodk_gpu_push xodk_gpu_set_texture_palette(xodk_gpu_push push, uint32_t stage, uint32_t dma_object, xodk_gpu_palette_length length,
                                                         uint32_t physical_address)
{
    uint32_t value = XODK_GPU_FIELD(NV097_SET_TEXTURE_PALETTE_CONTEXT_DMA, dma_object) | XODK_GPU_FIELD(NV097_SET_TEXTURE_PALETTE_LENGTH, length)
                     | (physical_address & NV097_SET_TEXTURE_PALETTE_OFFSET);
    return xodk_gpu_method(push, xodk_gpu_texture_method(NV097_SET_TEXTURE_PALETTE, stage), value);
}

static inline xodk_gpu_push xodk_gpu_set_texture_border_color(xodk_gpu_push push, uint32_t stage, uint32_t color)
{
    return xodk_gpu_method(push, xodk_gpu_texture_method(NV097_SET_TEXTURE_BORDER_COLOR, stage), color);
}

static inline xodk_gpu_push xodk_gpu_set_bump_matrix(xodk_gpu_push push, uint32_t stage, const float matrix[4])
{
    return xodk_gpu_floats(xodk_gpu_header(push, xodk_gpu_texture_method(NV097_SET_TEXTURE_SET_BUMP_ENV_MAT, stage), 4), matrix, 4);
}

static inline xodk_gpu_push xodk_gpu_set_bump_scale(xodk_gpu_push push, uint32_t stage, float scale)
{
    return xodk_gpu_method1f(push, xodk_gpu_texture_method(NV097_SET_TEXTURE_SET_BUMP_ENV_SCALE, stage), scale);
}

static inline xodk_gpu_push xodk_gpu_set_bump_offset(xodk_gpu_push push, uint32_t stage, float offset)
{
    return xodk_gpu_method1f(push, xodk_gpu_texture_method(NV097_SET_TEXTURE_SET_BUMP_ENV_OFFSET, stage), offset);
}

#ifdef __cplusplus
}
#endif
