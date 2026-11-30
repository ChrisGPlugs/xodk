// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// NV_texture_shader and NV_texture_shader2 resolved for a draw (texture/texture_shader.cpp): each texture unit's shader
// operation checked for consistency (the extension's tables 3.A and 3.B: a stage that is not consistent runs as NONE)
// and turned into the NV2A's texture stage mode, the texture it samples, its dot product mapping and its input stage.
// The texture stages (texture/stages.cpp), the texture environments (texture/environment.cpp) and the pixel pipeline's
// emission (emit/emit_combiners.cpp) use it while GL_TEXTURE_SHADER_NV is on.

#pragma once

#include "engines/opengl/texture/textures.h"

namespace xodk::graphics::gl {

// One texture unit's stage as the hardware runs it.
struct ShaderStage {
    GLenum operation = GL_NONE;  // the unit's GL_SHADER_OPERATION_NV
    bool consistent = true;      // GL_SHADER_CONSISTENT_NV
    shader::TextureStageMode mode = shader::TextureStageMode::NONE;
    // The texture the operation samples (null: none, or the stage runs as NONE), and the target it is bound to.
    TextureObject *texture = nullptr;
    TextureTarget target = TextureTarget::TWO_D;
    // The stage runs without sampling a texture (pass-through, cull, dot product, depth replace): the NV2A runs it only
    // while it is enabled with a texture.
    bool runsWithoutTexture = false;
    // Its texture unit RGBA result feeds the texture environment (false: the environment acts as GL_NONE).
    bool producesColor = false;
    // What later stages read of it (valid: it has a shader result) and its type.
    bool resultValid = false;
    ShaderResultType result = ShaderResultType::UNSIGNED_RGBA;
    // The earlier stage a dependent, offset or dot product operation reads, and how a dot product reads it.
    uint8_t inputStage = 0;
    shader::DotMapping dotMapping = shader::DotMapping::ZERO_TO_ONE;
};

struct ResolvedTextureShader {
    ShaderStage stages[TEXTURE_SHADER_UNITS];
    // A stage uses GL_CONST_EYE_NV (DOT_PRODUCT_CONST_EYE_REFLECT_CUBE_MAP_NV).
    bool usesConstantEye = false;
};

// The texture shader stages for the context's state (whether or not GL_TEXTURE_SHADER_NV is on).
[[nodiscard]] ResolvedTextureShader ResolveTextureShader(const Context &context);

// Whether operation is one GL_SHADER_OPERATION_NV takes (NV_texture_shader, NV_texture_shader2 and the operations of
// NV_texture_shader3, which the NV2A has no stage mode for and which always run as NONE).
[[nodiscard]] bool IsShaderOperation(GLenum operation);

// Whether operation may be given to texture unit unit (NV_texture_shader §3.8.13.2; GL_INVALID_OPERATION otherwise).
[[nodiscard]] bool IsShaderOperationAllowed(GLenum operation, int unit);

}  // namespace xodk::graphics::gl
