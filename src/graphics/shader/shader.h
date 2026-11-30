// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of <xodk/graphics/shader.hpp>: vertex programs assembled from NV_vertex_program or vs.1.1 text, and pixel
// setups (texture shader stages and register combiners) from ps.1.x text, sent to the GPU without writing its methods.
// A program and a setup are objects the C API creates and destroys; each function calls its C++ twin.
//
//     xodk_shader_vertex_program *program = xodk_shader_vertex_program_create();
//     if (xodk_shader_vertex_program_assemble(program, text, NULL) != XODK_SHADER_ASSEMBLE_SUCCESS)
//         printf("%s\n", xodk_shader_vertex_program_message(program));
//     xodk_shader_vertex_program_load(program, 0);
//     xodk_shader_vertex_program_bind(program);

#pragma once

#include <stddef.h>
#include <stdint.h>

#ifndef __cplusplus
#include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum xodk_shader_assemble_result {
    XODK_SHADER_ASSEMBLE_SUCCESS,
    XODK_SHADER_ASSEMBLE_NO_VERSION,
    XODK_SHADER_ASSEMBLE_SYNTAX_ERROR,
    XODK_SHADER_ASSEMBLE_UNKNOWN_INSTRUCTION,
    XODK_SHADER_ASSEMBLE_INVALID_REGISTER,
    XODK_SHADER_ASSEMBLE_INVALID_SWIZZLE,
    XODK_SHADER_ASSEMBLE_TOO_MANY_CONSTANTS,
    XODK_SHADER_ASSEMBLE_TOO_MANY_ATTRIBUTES,
    XODK_SHADER_ASSEMBLE_PAIRING_IMPOSSIBLE,
    XODK_SHADER_ASSEMBLE_TOO_MANY_INSTRUCTIONS,
    XODK_SHADER_ASSEMBLE_NO_FREE_TEMPORARY,
    XODK_SHADER_ASSEMBLE_POSITION_NOT_WRITTEN,
    XODK_SHADER_ASSEMBLE_UNSUPPORTED,
    XODK_SHADER_ASSEMBLE_TOO_MANY_NAMES,
    XODK_SHADER_ASSEMBLE_INVALID_SETUP,
} xodk_shader_assemble_result;

#define XODK_SHADER_PROGRAM_SLOTS 136
#define XODK_SHADER_FIRST_CONSTANT_REGISTER (-96)
#define XODK_SHADER_LAST_CONSTANT_REGISTER 95
#define XODK_SHADER_VIEWPORT_SCALE_REGISTER (-38)
#define XODK_SHADER_VIEWPORT_OFFSET_REGISTER (-37)

// How a vertex program is assembled (shader::VertexProgramOptions); null takes the defaults (both true).
typedef struct xodk_shader_vertex_program_options {
    bool viewport_transform;
    bool pair_instructions;
} xodk_shader_vertex_program_options;

// What texture instructions in ps.1.x text sample, per stage (shader::TextureKind).
typedef enum xodk_shader_texture_kind {
    XODK_SHADER_TEXTURE_AUTOMATIC,
    XODK_SHADER_TEXTURE_2D,
    XODK_SHADER_TEXTURE_3D,
    XODK_SHADER_TEXTURE_CUBE_MAP,
} xodk_shader_texture_kind;

typedef struct xodk_shader_vertex_program xodk_shader_vertex_program;
typedef struct xodk_shader_pixel_setup xodk_shader_pixel_setup;

const char *xodk_shader_describe_assemble_result(xodk_shader_assemble_result result);

// --- Vertex programs

// A new, empty program (null without memory); destroy frees it.
xodk_shader_vertex_program *xodk_shader_vertex_program_create(void);
void xodk_shader_vertex_program_destroy(xodk_shader_vertex_program *program);
xodk_shader_assemble_result xodk_shader_vertex_program_assemble(xodk_shader_vertex_program *program, const char *text,
                                                                const xodk_shader_vertex_program_options *options);
// The last assembly's message ("line L, column C: ..."), and its line and column (0 when not at a place).
const char *xodk_shader_vertex_program_message(const xodk_shader_vertex_program *program);
uint32_t xodk_shader_vertex_program_error_line(const xodk_shader_vertex_program *program);
uint32_t xodk_shader_vertex_program_error_column(const xodk_shader_vertex_program *program);
uint32_t xodk_shader_vertex_program_slot_count(const xodk_shader_vertex_program *program);
// The register of the constant named name in *register_number; false when the text does not name it.
bool xodk_shader_vertex_program_find_constant(const xodk_shader_vertex_program *program, const char *name, int *register_number);
bool xodk_shader_vertex_program_load(xodk_shader_vertex_program *program, uint32_t address);
void xodk_shader_vertex_program_bind(const xodk_shader_vertex_program *program);
bool xodk_shader_vertex_program_set_constant(const xodk_shader_vertex_program *program, const char *name, const float *vectors, uint32_t count);
bool xodk_shader_vertex_program_set_constant_matrix(const xodk_shader_vertex_program *program, const char *name, const float matrix[16]);

void xodk_shader_set_constants(int register_number, const float *vectors, uint32_t count);
void xodk_shader_set_constant_matrix(int register_number, const float matrix[16]);
void xodk_shader_use_fixed_function(void);

// --- Pixel setups

// A new setup (one stage passing nothing: black until assembled; null without memory); destroy frees it.
xodk_shader_pixel_setup *xodk_shader_pixel_setup_create(void);
void xodk_shader_pixel_setup_destroy(xodk_shader_pixel_setup *setup);
// texture_kinds: four xodk_shader_texture_kind values, or null for all AUTOMATIC.
xodk_shader_assemble_result xodk_shader_pixel_setup_assemble(xodk_shader_pixel_setup *setup, const char *text, const uint8_t *texture_kinds);
const char *xodk_shader_pixel_setup_message(const xodk_shader_pixel_setup *setup);
bool xodk_shader_pixel_setup_set_constant(xodk_shader_pixel_setup *setup, int register_number, const float rgba[4]);
// Texture stage 1-3's bump matrix {m00, m01, m10, m11}, luminance scale and offset; false for another stage.
bool xodk_shader_pixel_setup_set_bump_environment(xodk_shader_pixel_setup *setup, uint32_t stage, const float matrix[4], float scale, float offset);
void xodk_shader_pixel_setup_bind(const xodk_shader_pixel_setup *setup);

#ifdef __cplusplus
}
#endif
