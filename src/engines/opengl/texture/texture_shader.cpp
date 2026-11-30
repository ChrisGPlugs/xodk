// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// NV_texture_shader and NV_texture_shader2 on the NV2A's texture stage modes (texture/texture_shader.h; the extensions'
// §3.8.13 and tables 3.A to 3.D; the modes of shader::TextureStageMode):
//   TEXTURE_1D, _2D, _RECTANGLE_NV   PROJECT_2D (1D textures are N x 1, rectangle ones linear)
//   TEXTURE_3D                       PROJECT_3D            TEXTURE_CUBE_MAP_ARB         CUBE_MAP
//   PASS_THROUGH_NV                  PASS_THROUGH          CULL_FRAGMENT_NV             CLIP_PLANE (the cull modes)
//   OFFSET_TEXTURE_2D_NV (_RECT.)    BUMP_ENVIRONMENT_MAP  OFFSET_TEXTURE_2D_SCALE_NV   BUMP_ENVIRONMENT_MAP_LUMINANCE
//   DEPENDENT_AR/GB_TEXTURE_2D_NV    DEPENDENT_AR/GB       DOT_PRODUCT_NV               DOT_PRODUCT
//   DOT_PRODUCT_TEXTURE_2D_NV        DOT_ST                DOT_PRODUCT_DEPTH_REPLACE_NV DOT_ZW
//   DOT_PRODUCT_TEXTURE_CUBE_MAP_NV  DOT_STR_CUBE          DOT_PRODUCT_TEXTURE_3D_NV    DOT_STR_3D
//   DOT_PRODUCT_DIFFUSE_CUBE_MAP_NV  DOT_REFLECT_DIFFUSE   DOT_PRODUCT_REFLECT_CUBE_MAP_NV  DOT_REFLECT_SPECULAR
//   DOT_PRODUCT_CONST_EYE_REFLECT_CUBE_MAP_NV                DOT_REFLECT_SPECULAR_CONSTANT
// Every placement the extension allows on four units is one the NV2A has (dot products on stages 1 and 2, the
// three-dot-product modes on stage 3, the diffuse cube map on stage 2). A dot product reads its input as the input's
// type says: unsigned colours with the unit's GL_RGBA_UNSIGNED_DOT_PRODUCT_MAPPING_NV (identity, or 2x - 1 as the
// hardware's MINUS_ONE_TO_ONE_D3D mapping), signed colours as two's complement with GL's (2c + 1) / 255
// (MINUS_ONE_TO_ONE_GL), HILO pairs as (hi, lo, 1) or, signed, with the hemisphere's z (HILO_ONE, HILO_HEMISPHERE_GL).

#include "engines/opengl/texture/texture_shader.h"

namespace xodk::graphics::gl {

namespace {

// What an operation needs, from table 3.A to 3.C.
struct OperationTraits {
    shader::TextureStageMode mode;
    bool samples;            // it reads a texture target
    TextureTarget target;    // which one
    bool readsInput;         // it reads PREVIOUS_TEXTURE_INPUT_NV's result
    bool producesColor;      // its texture unit RGBA result is the texel
    bool resultValid;        // it has a shader result later stages can read
};

using Mode = shader::TextureStageMode;

std::optional<OperationTraits> TraitsOf(GLenum operation)
{
    switch (operation) {
    case GL_NONE:
        return OperationTraits{Mode::NONE, false, TextureTarget::TWO_D, false, false, false};
    case GL_TEXTURE_1D:
        return OperationTraits{Mode::PROJECT_2D, true, TextureTarget::ONE_D, false, true, true};
    case GL_TEXTURE_2D:
        return OperationTraits{Mode::PROJECT_2D, true, TextureTarget::TWO_D, false, true, true};
    case GL_TEXTURE_RECTANGLE_NV:
        return OperationTraits{Mode::PROJECT_2D, true, TextureTarget::RECTANGLE, false, true, true};
    case GL_TEXTURE_3D:
        return OperationTraits{Mode::PROJECT_3D, true, TextureTarget::THREE_D, false, true, true};
    case GL_TEXTURE_CUBE_MAP_ARB:
        return OperationTraits{Mode::CUBE_MAP, true, TextureTarget::CUBE_MAP, false, true, true};
    case GL_PASS_THROUGH_NV:
        return OperationTraits{Mode::PASS_THROUGH, false, TextureTarget::TWO_D, false, true, true};
    case GL_CULL_FRAGMENT_NV:
        return OperationTraits{Mode::CLIP_PLANE, false, TextureTarget::TWO_D, false, false, false};
    case GL_OFFSET_TEXTURE_2D_NV:
        return OperationTraits{Mode::BUMP_ENVIRONMENT_MAP, true, TextureTarget::TWO_D, true, true, true};
    case GL_OFFSET_TEXTURE_2D_SCALE_NV:
        return OperationTraits{Mode::BUMP_ENVIRONMENT_MAP_LUMINANCE, true, TextureTarget::TWO_D, true, true, true};
    case GL_OFFSET_TEXTURE_RECTANGLE_NV:
        return OperationTraits{Mode::BUMP_ENVIRONMENT_MAP, true, TextureTarget::RECTANGLE, true, true, true};
    case GL_OFFSET_TEXTURE_RECTANGLE_SCALE_NV:
        return OperationTraits{Mode::BUMP_ENVIRONMENT_MAP_LUMINANCE, true, TextureTarget::RECTANGLE, true, true, true};
    case GL_DEPENDENT_AR_TEXTURE_2D_NV:
        return OperationTraits{Mode::DEPENDENT_AR, true, TextureTarget::TWO_D, true, true, true};
    case GL_DEPENDENT_GB_TEXTURE_2D_NV:
        return OperationTraits{Mode::DEPENDENT_GB, true, TextureTarget::TWO_D, true, true, true};
    case GL_DOT_PRODUCT_NV:
        return OperationTraits{Mode::DOT_PRODUCT, false, TextureTarget::TWO_D, true, false, false};
    case GL_DOT_PRODUCT_DEPTH_REPLACE_NV:
        return OperationTraits{Mode::DOT_ZW, false, TextureTarget::TWO_D, true, false, false};
    case GL_DOT_PRODUCT_TEXTURE_2D_NV:
        return OperationTraits{Mode::DOT_ST, true, TextureTarget::TWO_D, true, true, true};
    case GL_DOT_PRODUCT_TEXTURE_RECTANGLE_NV:
        return OperationTraits{Mode::DOT_ST, true, TextureTarget::RECTANGLE, true, true, true};
    case GL_DOT_PRODUCT_TEXTURE_CUBE_MAP_NV:
        return OperationTraits{Mode::DOT_STR_CUBE, true, TextureTarget::CUBE_MAP, true, true, true};
    case GL_DOT_PRODUCT_TEXTURE_3D_NV:
        return OperationTraits{Mode::DOT_STR_3D, true, TextureTarget::THREE_D, true, true, true};
    case GL_DOT_PRODUCT_DIFFUSE_CUBE_MAP_NV:
        return OperationTraits{Mode::DOT_REFLECT_DIFFUSE, true, TextureTarget::CUBE_MAP, true, true, true};
    case GL_DOT_PRODUCT_REFLECT_CUBE_MAP_NV:
        return OperationTraits{Mode::DOT_REFLECT_SPECULAR, true, TextureTarget::CUBE_MAP, true, true, true};
    case GL_DOT_PRODUCT_CONST_EYE_REFLECT_CUBE_MAP_NV:
        return OperationTraits{Mode::DOT_REFLECT_SPECULAR_CONSTANT, true, TextureTarget::CUBE_MAP, true, true, true};
    default:
        return std::nullopt;
    }
}

bool IsTextureShaderThreeOperation(GLenum operation)
{
    return operation >= GL_OFFSET_PROJECTIVE_TEXTURE_2D_NV && operation <= GL_DOT_PRODUCT_AFFINE_DEPTH_REPLACE_NV;
}

bool IsOffsetType(ShaderResultType type)
{
    return type == ShaderResultType::DSDT || type == ShaderResultType::DSDT_MAG || type == ShaderResultType::DSDT_MAG_INTENSITY;
}

// The dot products' input types: signed or unsigned HILO, all-signed or all-unsigned colours.
bool IsDotInputType(ShaderResultType type)
{
    return type == ShaderResultType::UNSIGNED_RGBA || type == ShaderResultType::SIGNED_RGBA || type == ShaderResultType::UNSIGNED_HILO
           || type == ShaderResultType::SIGNED_HILO;
}

shader::DotMapping DotMappingOf(ShaderResultType input, GLenum unsignedMapping)
{
    switch (input) {
    case ShaderResultType::SIGNED_RGBA:
        return shader::DotMapping::MINUS_ONE_TO_ONE_GL;
    case ShaderResultType::UNSIGNED_HILO:
        return shader::DotMapping::HILO_ONE;
    case ShaderResultType::SIGNED_HILO:
        return shader::DotMapping::HILO_HEMISPHERE_GL;
    default:
        return unsignedMapping == GL_EXPAND_NORMAL_NV ? shader::DotMapping::MINUS_ONE_TO_ONE_D3D : shader::DotMapping::ZERO_TO_ONE;
    }
}

bool IsOperation(const ResolvedTextureShader &resolved, int unit, std::initializer_list<GLenum> operations)
{
    if (unit < 0 || unit >= TEXTURE_SHADER_UNITS || !resolved.stages[unit].consistent)
        return false;
    for (GLenum operation : operations) {
        if (resolved.stages[unit].operation == operation)
            return true;
    }
    return false;
}

// Whether unit's operation is consistent given the stages before it (tables 3.A and 3.B); fills stage's input.
bool CheckStage(const Context &context, const ResolvedTextureShader &resolved, int unit, const OperationTraits &traits, ShaderStage &stage)
{
    const TextureShaderUnitState &state = context.state.textureShaders.units[unit];
    GLenum operation = state.operation;
    if (traits.samples) {
        stage.texture = SampleableTexture(context, unit, traits.target);
        stage.target = traits.target;
        if (stage.texture == nullptr)
            return false;
        stage.result = ShaderResultTypeOf(stage.texture->storage.format);
    }
    if (!traits.readsInput)
        return true;
    auto input = static_cast<int>(state.previousInput - GL_TEXTURE0_ARB);
    if (input < 0 || input >= unit)
        return false;
    stage.inputStage = static_cast<uint8_t>(input);
    const ShaderStage &previous = resolved.stages[input];
    if (!previous.consistent || !previous.resultValid || previous.operation == GL_DOT_PRODUCT_NV)
        return false;
    stage.dotMapping = DotMappingOf(previous.result, state.dotProductMapping);
    switch (operation) {
    case GL_OFFSET_TEXTURE_2D_NV:
    case GL_OFFSET_TEXTURE_RECTANGLE_NV:
        return IsOffsetType(previous.result);
    case GL_OFFSET_TEXTURE_2D_SCALE_NV:
    case GL_OFFSET_TEXTURE_RECTANGLE_SCALE_NV:
        // The scaled texture is an unsigned colour; the magnitude comes from the input.
        return (previous.result == ShaderResultType::DSDT_MAG || previous.result == ShaderResultType::DSDT_MAG_INTENSITY)
               && stage.result == ShaderResultType::UNSIGNED_RGBA;
    case GL_DEPENDENT_AR_TEXTURE_2D_NV:
    case GL_DEPENDENT_GB_TEXTURE_2D_NV:
        return previous.result == ShaderResultType::UNSIGNED_RGBA;
    default:
        break;
    }
    if (!IsDotInputType(previous.result))
        return false;
    switch (operation) {
    case GL_DOT_PRODUCT_TEXTURE_2D_NV:
    case GL_DOT_PRODUCT_TEXTURE_RECTANGLE_NV:
    case GL_DOT_PRODUCT_DEPTH_REPLACE_NV:
        return IsOperation(resolved, unit - 1, {GL_DOT_PRODUCT_NV});
    case GL_DOT_PRODUCT_TEXTURE_CUBE_MAP_NV:
    case GL_DOT_PRODUCT_TEXTURE_3D_NV:
        return IsOperation(resolved, unit - 1, {GL_DOT_PRODUCT_NV}) && IsOperation(resolved, unit - 2, {GL_DOT_PRODUCT_NV});
    case GL_DOT_PRODUCT_REFLECT_CUBE_MAP_NV:
    case GL_DOT_PRODUCT_CONST_EYE_REFLECT_CUBE_MAP_NV:
        if (operation == GL_DOT_PRODUCT_REFLECT_CUBE_MAP_NV && (input == unit - 1 || input == unit - 2))
            return false;
        return IsOperation(resolved, unit - 1, {GL_DOT_PRODUCT_NV, GL_DOT_PRODUCT_DIFFUSE_CUBE_MAP_NV}) && IsOperation(resolved, unit - 2, {GL_DOT_PRODUCT_NV});
    case GL_DOT_PRODUCT_DIFFUSE_CUBE_MAP_NV: {
        // It also needs a reflection in the next stage (checked again once that stage is resolved).
        GLenum next = unit + 1 < TEXTURE_SHADER_UNITS ? context.state.textureShaders.units[unit + 1].operation : GL_NONE;
        bool reflectionNext = next == GL_DOT_PRODUCT_REFLECT_CUBE_MAP_NV || next == GL_DOT_PRODUCT_CONST_EYE_REFLECT_CUBE_MAP_NV;
        return reflectionNext && IsOperation(resolved, unit - 1, {GL_DOT_PRODUCT_NV});
    }
    default:
        // GL_DOT_PRODUCT_NV.
        return true;
    }
}

}  // namespace

bool IsShaderOperation(GLenum operation)
{
    return TraitsOf(operation).has_value() || IsTextureShaderThreeOperation(operation);
}

bool IsShaderOperationAllowed(GLenum operation, int unit)
{
    std::optional<OperationTraits> traits = TraitsOf(operation);
    if (!traits)
        return true;
    bool needsTwoBefore = operation == GL_DOT_PRODUCT_DEPTH_REPLACE_NV || operation == GL_DOT_PRODUCT_TEXTURE_2D_NV
                          || operation == GL_DOT_PRODUCT_TEXTURE_RECTANGLE_NV || operation == GL_DOT_PRODUCT_DIFFUSE_CUBE_MAP_NV;
    bool needsThreeBefore = operation == GL_DOT_PRODUCT_TEXTURE_CUBE_MAP_NV || operation == GL_DOT_PRODUCT_TEXTURE_3D_NV
                            || operation == GL_DOT_PRODUCT_REFLECT_CUBE_MAP_NV || operation == GL_DOT_PRODUCT_CONST_EYE_REFLECT_CUBE_MAP_NV;
    if (traits->readsInput && unit == 0)
        return false;
    if ((needsTwoBefore || needsThreeBefore) && unit == 1)
        return false;
    if (needsThreeBefore && unit == 2)
        return false;
    // A dot product only feeds a later stage, and the diffuse cube map needs a reflection after it.
    bool lastUnit = unit == TEXTURE_SHADER_UNITS - 1;
    return !(lastUnit && (operation == GL_DOT_PRODUCT_NV || operation == GL_DOT_PRODUCT_DIFFUSE_CUBE_MAP_NV));
}

ResolvedTextureShader ResolveTextureShader(const Context &context)
{
    ResolvedTextureShader resolved;
    const TextureShaderState &shaders = context.state.textureShaders;
    for (int unit = 0; unit < TEXTURE_SHADER_UNITS; unit++) {
        ShaderStage &stage = resolved.stages[unit];
        stage.operation = shaders.units[unit].operation;
        std::optional<OperationTraits> traits = TraitsOf(stage.operation);
        // NV_texture_shader3's operations have no NV2A mode: they are never consistent.
        stage.consistent = traits && CheckStage(context, resolved, unit, *traits, stage);
        if (!stage.consistent || !traits) {
            stage = ShaderStage{};
            stage.operation = shaders.units[unit].operation;
            stage.consistent = false;
            continue;
        }
        stage.mode = traits->mode;
        stage.runsWithoutTexture = !traits->samples && traits->mode != Mode::NONE;
        // HILO and texture offset texels are no colour for the environment (NV_texture_shader §3.8.9).
        bool colorResult = stage.result == ShaderResultType::UNSIGNED_RGBA || stage.result == ShaderResultType::SIGNED_RGBA
                           || stage.result == ShaderResultType::MIXED_RGBA || stage.result == ShaderResultType::DSDT_MAG_INTENSITY;
        stage.producesColor = traits->producesColor && colorResult;
        stage.resultValid = traits->resultValid;
        if (stage.mode == Mode::DOT_REFLECT_SPECULAR_CONSTANT)
            resolved.usesConstantEye = true;
    }
    // A diffuse cube map whose reflection turned out inconsistent is not consistent either.
    for (int unit = 0; unit + 1 < TEXTURE_SHADER_UNITS; unit++) {
        if (resolved.stages[unit].mode == Mode::DOT_REFLECT_DIFFUSE && !resolved.stages[unit + 1].consistent) {
            GLenum operation = resolved.stages[unit].operation;
            resolved.stages[unit] = ShaderStage{};
            resolved.stages[unit].operation = operation;
            resolved.stages[unit].consistent = false;
        }
    }
    return resolved;
}

}  // namespace xodk::graphics::gl
