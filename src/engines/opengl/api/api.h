// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The entry points: the gl* functions of <GL/gl.h> and <GLES/gl.h>, each
// checking its arguments, writing the current context's state and marking its group dirty (or recording itself in the
// display list being compiled, state/display_lists.h). Without a current context they do nothing. What the api files
// share; the procedure table SDL_GL_GetProcAddress searches is in procedures.cpp.

#pragma once

#include "engines/opengl/state/state.h"
#include <initializer_list>
// XODK's own OpenGL extension entry points (glProgramMicrocodeXODK).
#include <xodk/graphics/gl.h>

namespace xodk::graphics::gl {

// Whether a command GL forbids between glBegin and glEnd must not run: true, with GL_INVALID_OPERATION recorded, inside
// a pair.
[[nodiscard]] bool IsInsideBeginEnd(Context &context);

// Whether capability (a glEnable capability or a client array) is on, in *enabled; false for another value
// (capabilities.cpp).
[[nodiscard]] bool IsEnabled(Context &context, GLenum capability, bool *enabled);

// The texture capabilities: the targets of the active unit (GL_TEXTURE_1D, GL_TEXTURE_2D, GL_TEXTURE_3D,
// GL_TEXTURE_RECTANGLE_ARB, GL_TEXTURE_CUBE_MAP) and GL_SHARED_TEXTURE_PALETTE_EXT; each returns false for another
// capability (api/textures.cpp).
[[nodiscard]] bool SetTextureCapability(Context &context, GLenum capability, bool enabled);
[[nodiscard]] bool IsTextureCapabilityEnabled(const Context &context, GLenum capability, bool *enabled);
// --- State queries (queries.cpp)

// One state value as glGet returns it: up to 16 numbers of one kind. NORMALIZED values (colours, normals, depths) map
// to the whole integer range when read as integers.
struct StateValue {
    enum class Kind : uint8_t {
        BOOLEAN,
        INTEGER,
        FLOAT,
        NORMALIZED,
    };
    Kind kind = Kind::INTEGER;
    int count = 0;
    double values[16] = {};

    void Set(Kind valueKind, std::initializer_list<double> list)
    {
        kind = valueKind;
        count = 0;
        for (double value : list)
            values[count++] = value;
    }

    void SetMatrix(const mat4 &matrix)
    {
        kind = Kind::FLOAT;
        count = 16;
        for (int column = 0; column < 4; column++) {
            for (int row = 0; row < 4; row++)
                values[column * 4 + row] = matrix[column][row];
        }
    }
};

// The value of name among the fixed-function state (fixed_function_queries.cpp); false for another name.
[[nodiscard]] bool QueryFixedFunction(const Context &context, GLenum name, StateValue &value);

// Each sets *value and returns true when name is state it keeps: textures, texture units, pixel storage and the
// texture limits (textures.cpp); buffer bindings and the vertex arrays (buffers.cpp); display lists
// (display_lists.cpp).
[[nodiscard]] bool QueryTextureState(Context &context, GLenum name, StateValue &value);
[[nodiscard]] bool QueryBufferState(Context &context, GLenum name, StateValue &value);
[[nodiscard]] bool QueryDisplayListState(Context &context, GLenum name, StateValue &value);

// The vertex programs (vertex_programs.cpp): the enables GL_VERTEX_PROGRAM_ARB, GL_VERTEX_PROGRAM_TWO_SIDE_ARB
// and GL_VERTEX_PROGRAM_POINT_SIZE_ARB (false for another capability), the state glGet returns, and the program matrix
// a matrix mode names (GL_MATRIX0_ARB on, GL_MATRIX0_NV on; -1 for another mode).
[[nodiscard]] bool SetVertexProgramCapability(Context &context, GLenum capability, bool enabled);
[[nodiscard]] bool IsVertexProgramCapabilityEnabled(const Context &context, GLenum capability, bool *enabled);
[[nodiscard]] bool QueryVertexProgramState(Context &context, GLenum name, StateValue &value);
[[nodiscard]] int ProgramMatrixIndex(GLenum mode);

// An integer colour component as GL maps it: the integer range onto -1 to 1 (table 2.9; lighting.cpp).
[[nodiscard]] float IntegerToColor(GLint value);

// The bool state behind a fixed-function capability (GL_LIGHTING, GL_FOG, GL_BLEND, ...) and its group, or null for
// another value (fixed_function_capabilities.cpp).
[[nodiscard]] bool *FixedFunctionCapability(Context &context, GLenum capability, Dirty *group);

// The point sprite's GL_COORD_REPLACE of a texture unit, for glTexEnv(GL_POINT_SPRITE, ...) to call; false for a unit
// out of range (points_lines_polygons.cpp).
bool SetPointSpriteCoordinateReplace(Context &context, int unit, GLboolean replace);

// --- The pixel pipeline extensions (register_combiners.cpp, texture_shader.cpp)

// GL_REGISTER_COMBINERS_NV, GL_PER_STAGE_CONSTANTS_NV and GL_TEXTURE_SHADER_NV; each returns false for another
// capability.
[[nodiscard]] bool SetPixelPipelineCapability(Context &context, GLenum capability, bool enabled);
[[nodiscard]] bool IsPixelPipelineCapabilityEnabled(const Context &context, GLenum capability, bool *enabled);

// The register combiners' glGet values (GL_NUM_GENERAL_COMBINERS_NV, GL_CONSTANT_COLOR0_NV, ...); false for another name.
[[nodiscard]] bool QueryPixelPipeline(const Context &context, GLenum name, StateValue &value);

// glTexEnv(GL_TEXTURE_SHADER_NV, name, values) on the active unit: the error to record (GL_NO_ERROR when it was set); and
// glGetTexEnv's value (false for a name that is not one).
[[nodiscard]] GLenum SetTextureShaderEnvironment(Context &context, GLenum name, const GLfloat *values);
[[nodiscard]] bool TextureShaderEnvironmentValue(const Context &context, GLenum name, GLfloat *values);

// How many values glTexEnv's name takes (GL_TEXTURE_ENV_COLOR and NV_texture_shader's vectors more than one).
[[nodiscard]] int TextureEnvironmentValueCount(GLenum name);

// --- Framebuffer objects and occlusion queries (framebuffer_objects.cpp, occlusion_queries.cpp)

// The framebuffer objects' glGet values (GL_FRAMEBUFFER_BINDING_EXT, GL_DRAW_BUFFER, ...) and the occlusion queries'
// (GL_CURRENT_OCCLUSION_QUERY_ID_NV, GL_PIXEL_COUNTER_BITS_NV); false for another name.
[[nodiscard]] bool QueryFramebufferObjectState(Context &context, GLenum name, StateValue &value);
[[nodiscard]] bool QueryOcclusionQueryState(Context &context, GLenum name, StateValue &value);

// The raster position's and the pixel zoom's glGet values (raster_pixels.cpp); false for another name.
[[nodiscard]] bool QueryRasterState(const Context &context, GLenum name, StateValue &value);

// --- The procedure table: every gl* entry point the engine defines, sorted by name (generated into the build folder by
// tools/generate_gl_procedure_table.py; opengl.mk)

struct ProcedureEntry {
    const char *name;
    Procedure address;
};

extern const ProcedureEntry PROCEDURE_TABLE[];
extern const size_t PROCEDURE_COUNT;

}  // namespace xodk::graphics::gl
