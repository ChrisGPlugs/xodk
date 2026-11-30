// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// NV_texture_shader and NV_texture_shader2's texture environment (glTexEnv and glGetTexEnv with GL_TEXTURE_SHADER_NV,
// the extensions' §3.8.13 and §3.8.13.2): the active unit's shader operation, cull modes, previous texture input, dot
// product mapping, offset matrix, scale and bias, and the shared constant eye vector; GL_SHADER_CONSISTENT_NV from the
// resolved stages (texture/texture_shader.cpp). api/textures.cpp's glTexEnv calls in here.

#include "engines/opengl/api/api.h"

#include "engines/opengl/texture/texture_shader.h"
#include <algorithm>
#include <xodk/debug/output.hpp>

namespace xodk::graphics::gl {

namespace {

// Whether the note on NV_texture_shader3's operations was printed.
bool notedThirdOperations = false;

}  // namespace

GLenum SetTextureShaderEnvironment(Context &context, GLenum name, const GLfloat *values)
{
    int unit = context.state.transform.activeTextureUnit;
    TextureShaderUnitState &state = context.state.textureShaders.units[unit];
    auto asEnum = static_cast<GLenum>(values[0]);
    switch (name) {
    case GL_SHADER_OPERATION_NV:
        if (!IsShaderOperation(asEnum))
            return GL_INVALID_ENUM;
        if (!IsShaderOperationAllowed(asEnum, unit))
            return GL_INVALID_OPERATION;
        if (asEnum >= GL_OFFSET_PROJECTIVE_TEXTURE_2D_NV && asEnum <= GL_DOT_PRODUCT_AFFINE_DEPTH_REPLACE_NV && !notedThirdOperations) {
            notedThirdOperations = true;
            debug::output::Print("OpenGL: NV_texture_shader3's operations have no NV2A stage mode; such a stage runs as GL_NONE\n");
        }
        state.operation = asEnum;
        return GL_NO_ERROR;
    case GL_CULL_MODES_NV:
        for (int coordinate = 0; coordinate < 4; coordinate++) {
            auto mode = static_cast<GLenum>(values[coordinate]);
            if (mode != GL_LESS && mode != GL_GEQUAL)
                return GL_INVALID_ENUM;
        }
        for (int coordinate = 0; coordinate < 4; coordinate++)
            state.cullModes[coordinate] = static_cast<GLenum>(values[coordinate]);
        return GL_NO_ERROR;
    case GL_PREVIOUS_TEXTURE_INPUT_NV:
        if (asEnum < GL_TEXTURE0_ARB || asEnum >= GL_TEXTURE0_ARB + TEXTURE_SHADER_UNITS)
            return GL_INVALID_ENUM;
        // Only an earlier unit.
        if (static_cast<int>(asEnum - GL_TEXTURE0_ARB) >= unit)
            return GL_INVALID_OPERATION;
        state.previousInput = asEnum;
        return GL_NO_ERROR;
    case GL_RGBA_UNSIGNED_DOT_PRODUCT_MAPPING_NV:
        if (asEnum != GL_UNSIGNED_IDENTITY_NV && asEnum != GL_EXPAND_NORMAL_NV)
            return GL_INVALID_ENUM;
        state.dotProductMapping = asEnum;
        return GL_NO_ERROR;
    case GL_OFFSET_TEXTURE_MATRIX_NV:
        std::copy(values, values + 4, state.offsetMatrix);
        return GL_NO_ERROR;
    case GL_OFFSET_TEXTURE_SCALE_NV:
        state.offsetScale = values[0];
        return GL_NO_ERROR;
    case GL_OFFSET_TEXTURE_BIAS_NV:
        state.offsetBias = values[0];
        return GL_NO_ERROR;
    case GL_CONST_EYE_NV:
        std::copy(values, values + 3, context.state.textureShaders.constantEye);
        return GL_NO_ERROR;
    default:
        return GL_INVALID_ENUM;
    }
}

bool TextureShaderEnvironmentValue(const Context &context, GLenum name, GLfloat *values)
{
    int unit = context.state.transform.activeTextureUnit;
    const TextureShaderUnitState &state = context.state.textureShaders.units[unit];
    switch (name) {
    case GL_SHADER_OPERATION_NV:
        values[0] = static_cast<GLfloat>(state.operation);
        return true;
    case GL_CULL_MODES_NV:
        for (int coordinate = 0; coordinate < 4; coordinate++)
            values[coordinate] = static_cast<GLfloat>(state.cullModes[coordinate]);
        return true;
    case GL_PREVIOUS_TEXTURE_INPUT_NV:
        values[0] = static_cast<GLfloat>(state.previousInput);
        return true;
    case GL_RGBA_UNSIGNED_DOT_PRODUCT_MAPPING_NV:
        values[0] = static_cast<GLfloat>(state.dotProductMapping);
        return true;
    case GL_OFFSET_TEXTURE_MATRIX_NV:
        std::copy(std::begin(state.offsetMatrix), std::end(state.offsetMatrix), values);
        return true;
    case GL_OFFSET_TEXTURE_SCALE_NV:
        values[0] = state.offsetScale;
        return true;
    case GL_OFFSET_TEXTURE_BIAS_NV:
        values[0] = state.offsetBias;
        return true;
    case GL_CONST_EYE_NV:
        std::copy(std::begin(context.state.textureShaders.constantEye), std::end(context.state.textureShaders.constantEye), values);
        return true;
    case GL_SHADER_CONSISTENT_NV:
        values[0] = ResolveTextureShader(context).stages[unit].consistent ? 1.0f : 0.0f;
        return true;
    default:
        return false;
    }
}

int TextureEnvironmentValueCount(GLenum name)
{
    switch (name) {
    case GL_TEXTURE_ENV_COLOR:
    case GL_CULL_MODES_NV:
    case GL_OFFSET_TEXTURE_MATRIX_NV:
        return 4;
    case GL_CONST_EYE_NV:
        return 3;
    default:
        return 1;
    }
}

}  // namespace xodk::graphics::gl
