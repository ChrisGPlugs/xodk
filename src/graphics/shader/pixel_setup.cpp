// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// shader::PixelSetup's checks and methods (src/graphics/shader/shader.hpp): the register combiners' control words
// (the bit layout of <xodk/graphics/gpu/nv2a_methods.h>; the meaning from NVIDIA's NV_register_combiners and
// NV_register_combiners2 specifications), the texture shader stages (NV_texture_shader; the placement of each mode per
// stage), and the bump-environment matrices. Bind is in gpu_methods.cpp.

#include "graphics/shader/shader_private.h"

#include <cmath>

namespace xodk::graphics::shader {

namespace {

// --- Combiner words

uint32_t InputByte(const CombinerInput &input)
{
    return (static_cast<uint32_t>(input.source) & 0xF) | (input.alpha ? 0x10u : 0u) | (static_cast<uint32_t>(input.mapping) << 5);
}

uint32_t InputWord(const CombinerInput &a, const CombinerInput &b, const CombinerInput &c, const CombinerInput &d)
{
    return (InputByte(a) << 24) | (InputByte(b) << 16) | (InputByte(c) << 8) | InputByte(d);
}

uint32_t OutputWord(const CombinerPortion &portion, bool rgb)
{
    uint32_t word = static_cast<uint32_t>(portion.cdOutput) | (static_cast<uint32_t>(portion.abOutput) << 4)
                    | (static_cast<uint32_t>(portion.sumOutput) << 8) | (portion.mux ? 1u << 14 : 0u) | (static_cast<uint32_t>(portion.scale) << 15);
    if (rgb) {
        word |= (portion.cdDotProduct ? 1u << 12 : 0u) | (portion.abDotProduct ? 1u << 13 : 0u) | (portion.cdBlueToAlpha ? 1u << 18 : 0u)
                | (portion.abBlueToAlpha ? 1u << 19 : 0u);
    }
    return word;
}

// The final combiner's flags in its second word.
constexpr uint32_t FINAL_CLAMP_SUM = 0x80;
constexpr uint32_t FINAL_COMPLEMENT_SPECULAR = 0x40;
constexpr uint32_t FINAL_COMPLEMENT_SPARE_0 = 0x20;

// COMBINER_CONTROL: the mux takes spare 0 alpha's most significant bit (>= 1/2), each stage's own constants.
constexpr uint32_t CONTROL_MUX_MOST_SIGNIFICANT_BIT = 1u << 8;
constexpr uint32_t CONTROL_CONSTANT_0_PER_STAGE = 1u << 12;
constexpr uint32_t CONTROL_CONSTANT_1_PER_STAGE = 1u << 16;

// --- Texture stage modes

// Whether mode can run in stage.
bool ModeAllowed(TextureStageMode mode, uint32_t stage)
{
    uint32_t value = static_cast<uint32_t>(mode);
    if (value <= static_cast<uint32_t>(TextureStageMode::CLIP_PLANE))
        return true;
    switch (mode) {
    case TextureStageMode::BUMP_ENVIRONMENT_MAP:
    case TextureStageMode::BUMP_ENVIRONMENT_MAP_LUMINANCE:
    case TextureStageMode::DEPENDENT_AR:
    case TextureStageMode::DEPENDENT_GB:
        return stage >= 1;
    case TextureStageMode::DOT_PRODUCT:
        return stage == 1 || stage == 2;
    case TextureStageMode::BRDF:
    case TextureStageMode::DOT_ST:
    case TextureStageMode::DOT_ZW:
        return stage >= 2;
    case TextureStageMode::DOT_REFLECT_DIFFUSE:
        return stage == 2;
    case TextureStageMode::DOT_REFLECT_SPECULAR:
    case TextureStageMode::DOT_STR_3D:
    case TextureStageMode::DOT_STR_CUBE:
    case TextureStageMode::DOT_REFLECT_SPECULAR_CONSTANT:
        return stage == 3;
    default:
        return false;
    }
}

bool ReadsInputStage(TextureStageMode mode)
{
    switch (mode) {
    case TextureStageMode::BUMP_ENVIRONMENT_MAP:
    case TextureStageMode::BUMP_ENVIRONMENT_MAP_LUMINANCE:
    case TextureStageMode::DEPENDENT_AR:
    case TextureStageMode::DEPENDENT_GB:
    case TextureStageMode::DOT_PRODUCT:
    case TextureStageMode::DOT_ST:
    case TextureStageMode::DOT_ZW:
    case TextureStageMode::DOT_REFLECT_DIFFUSE:
    case TextureStageMode::DOT_REFLECT_SPECULAR:
    case TextureStageMode::DOT_STR_3D:
    case TextureStageMode::DOT_STR_CUBE:
    case TextureStageMode::DOT_REFLECT_SPECULAR_CONSTANT:
        return true;
    default:
        return false;
    }
}

// What a register can be in a general combiner: read (all but the final combiner's own), written.
bool ReadableInStage(CombinerRegister source)
{
    uint32_t value = static_cast<uint32_t>(source);
    return value <= 0xD && value != 6 && value != 7;
}

bool Writable(CombinerRegister output)
{
    switch (output) {
    case CombinerRegister::ZERO:
    case CombinerRegister::DIFFUSE:
    case CombinerRegister::SPECULAR:
    case CombinerRegister::TEXTURE_0:
    case CombinerRegister::TEXTURE_1:
    case CombinerRegister::TEXTURE_2:
    case CombinerRegister::TEXTURE_3:
    case CombinerRegister::SPARE_0:
    case CombinerRegister::SPARE_1:
        return true;
    default:
        return false;
    }
}

AssembleResult ValidatePortion(const CombinerPortion &portion, bool rgb, uint32_t stage, Diagnostic &diagnostic)
{
    const char *half = rgb ? "RGB" : "alpha";
    for (const CombinerInput *input : {&portion.a, &portion.b, &portion.c, &portion.d}) {
        if (!ReadableInStage(input->source) || static_cast<uint32_t>(input->mapping) > 7)
            return Fail(diagnostic, AssembleResult::INVALID_SETUP, 0, 0, "stage %u's %s inputs: a register a general combiner cannot read", stage, half);
    }
    for (CombinerRegister output : {portion.abOutput, portion.cdOutput, portion.sumOutput}) {
        if (!Writable(output))
            return Fail(diagnostic, AssembleResult::INVALID_SETUP, 0, 0, "stage %u's %s outputs: a register a combiner cannot write", stage, half);
    }
    if (!rgb && (portion.abDotProduct || portion.cdDotProduct || portion.abBlueToAlpha || portion.cdBlueToAlpha))
        return Fail(diagnostic, AssembleResult::INVALID_SETUP, 0, 0, "stage %u: dot products and blue-to-alpha are RGB only", stage);
    uint32_t scale = static_cast<uint32_t>(portion.scale);
    if (scale > 6 || scale == 5)
        return Fail(diagnostic, AssembleResult::INVALID_SETUP, 0, 0, "stage %u's %s output scale is not one the hardware has", stage, half);
    return AssembleResult::SUCCESS;
}

uint32_t ColorChannel(float value)
{
    if (!(value > 0.0f))
        return 0;
    if (value >= 1.0f)
        return 255;
    return static_cast<uint32_t>(std::lround(value * 255.0f));
}

}  // namespace

uint32_t PackCombinerConstant(const float rgba[4])
{
    return (ColorChannel(rgba[3]) << 24) | (ColorChannel(rgba[0]) << 16) | (ColorChannel(rgba[1]) << 8) | ColorChannel(rgba[2]);
}

const Diagnostic &PixelSetup::GetDiagnostic() const
{
    return diagnostic;
}

bool PixelSetup::SetConstant(int registerNumber, const float rgba[4])
{
    if (registerNumber < 0 || registerNumber > 7)
        return false;
    uint32_t color = PackCombinerConstant(rgba);
    for (uint32_t stage = 0; stage < COMBINER_STAGES; stage++) {
        if (constantRegisters[stage][0] == registerNumber + 1)
            stages[stage].constant0 = color;
        if (constantRegisters[stage][1] == registerNumber + 1)
            stages[stage].constant1 = color;
    }
    return true;
}

AssembleResult PixelSetup::Validate()
{
    diagnostic = Diagnostic{};
    if (stageCount < 1 || stageCount > COMBINER_STAGES)
        return Fail(diagnostic, AssembleResult::INVALID_SETUP, 0, 0, "a setup has 1 to %u combiner stages, not %u", COMBINER_STAGES, stageCount);
    for (uint32_t stage = 0; stage < stageCount; stage++) {
        if (ValidatePortion(stages[stage].rgb, true, stage, diagnostic) != AssembleResult::SUCCESS)
            return diagnostic.result;
        if (ValidatePortion(stages[stage].alpha, false, stage, diagnostic) != AssembleResult::SUCCESS)
            return diagnostic.result;
    }
    for (const CombinerInput *input : {&finalCombiner.a, &finalCombiner.b, &finalCombiner.c, &finalCombiner.d, &finalCombiner.e, &finalCombiner.f,
                                       &finalCombiner.g}) {
        bool unsignedMapping = input->mapping == InputMapping::UNSIGNED_IDENTITY || input->mapping == InputMapping::UNSIGNED_INVERT;
        if (!unsignedMapping || static_cast<uint32_t>(input->source) > 0xF || input->source == static_cast<CombinerRegister>(6)
            || input->source == static_cast<CombinerRegister>(7)) {
            return Fail(diagnostic, AssembleResult::INVALID_SETUP, 0, 0,
                        "the final combiner reads registers with UNSIGNED_IDENTITY or UNSIGNED_INVERT only");
        }
    }
    for (uint32_t stage = 0; stage < TEXTURE_SHADER_STAGES; stage++) {
        const TextureStage &texture = textureStages[stage];
        if (!ModeAllowed(texture.mode, stage))
            return Fail(diagnostic, AssembleResult::INVALID_SETUP, 0, 0, "texture stage %u cannot run mode 0x%02X", stage, static_cast<unsigned>(texture.mode));
        if (ReadsInputStage(texture.mode) && stage >= 2 && texture.inputStage >= stage)
            return Fail(diagnostic, AssembleResult::INVALID_SETUP, 0, 0, "texture stage %u reads stage %u: it must read an earlier one", stage,
                        texture.inputStage);
        if (static_cast<uint32_t>(texture.dotMapping) > 7)
            return Fail(diagnostic, AssembleResult::INVALID_SETUP, 0, 0, "texture stage %u's dot mapping is not one the hardware has", stage);
        bool needsDotBefore = texture.mode == TextureStageMode::DOT_ST || texture.mode == TextureStageMode::DOT_ZW;
        if (needsDotBefore && textureStages[stage - 1].mode != TextureStageMode::DOT_PRODUCT)
            return Fail(diagnostic, AssembleResult::INVALID_SETUP, 0, 0, "texture stage %u needs a DOT_PRODUCT stage before it", stage);
        bool needsTwoDots = texture.mode == TextureStageMode::DOT_STR_3D || texture.mode == TextureStageMode::DOT_STR_CUBE
                            || texture.mode == TextureStageMode::DOT_REFLECT_SPECULAR || texture.mode == TextureStageMode::DOT_REFLECT_SPECULAR_CONSTANT;
        // A reflection may take stage 2's diffuse cube map as its second dot product.
        bool reflection = texture.mode == TextureStageMode::DOT_REFLECT_SPECULAR || texture.mode == TextureStageMode::DOT_REFLECT_SPECULAR_CONSTANT;
        TextureStageMode second = textureStages[2].mode;
        bool secondDot = second == TextureStageMode::DOT_PRODUCT || (reflection && second == TextureStageMode::DOT_REFLECT_DIFFUSE);
        if (needsTwoDots && (textureStages[1].mode != TextureStageMode::DOT_PRODUCT || !secondDot))
            return Fail(diagnostic, AssembleResult::INVALID_SETUP, 0, 0, "texture stage 3's mode needs DOT_PRODUCT in stages 1 and 2");
    }
    return AssembleResult::SUCCESS;
}

void PixelSetup::WriteConstants(gpu::PushBuffer &push) const
{
    uint32_t count = stageCount < 1 ? 1 : stageCount > COMBINER_STAGES ? COMBINER_STAGES : stageCount;
    push.Header(NV097_SET_COMBINER_FACTOR0, COMBINER_STAGES);
    for (uint32_t stage = 0; stage < COMBINER_STAGES; stage++)
        push.Word(stage < count ? stages[stage].constant0 : 0);
    push.Header(NV097_SET_COMBINER_FACTOR1, COMBINER_STAGES);
    for (uint32_t stage = 0; stage < COMBINER_STAGES; stage++)
        push.Word(stage < count ? stages[stage].constant1 : 0);
    push.Method(NV097_SET_SPECULAR_FOG_FACTOR, {finalCombiner.constant0, finalCombiner.constant1});
}

void PixelSetup::Write(gpu::PushBuffer &push) const
{
    uint32_t count = stageCount < 1 ? 1 : stageCount > COMBINER_STAGES ? COMBINER_STAGES : stageCount;
    auto stageWords = [&](uint32_t method, auto word) {
        push.Header(method, COMBINER_STAGES);
        for (uint32_t stage = 0; stage < COMBINER_STAGES; stage++)
            push.Word(stage < count ? word(stages[stage]) : 0);
    };
    stageWords(NV097_SET_COMBINER_ALPHA_ICW, [](const CombinerStage &stage) {
        return InputWord(stage.alpha.a, stage.alpha.b, stage.alpha.c, stage.alpha.d);
    });
    stageWords(NV097_SET_COMBINER_COLOR_ICW, [](const CombinerStage &stage) {
        return InputWord(stage.rgb.a, stage.rgb.b, stage.rgb.c, stage.rgb.d);
    });
    stageWords(NV097_SET_COMBINER_ALPHA_OCW, [](const CombinerStage &stage) {
        return OutputWord(stage.alpha, false);
    });
    stageWords(NV097_SET_COMBINER_COLOR_OCW, [](const CombinerStage &stage) {
        return OutputWord(stage.rgb, true);
    });
    stageWords(NV097_SET_COMBINER_FACTOR0, [](const CombinerStage &stage) {
        return stage.constant0;
    });
    stageWords(NV097_SET_COMBINER_FACTOR1, [](const CombinerStage &stage) {
        return stage.constant1;
    });
    uint32_t control = count | CONTROL_MUX_MOST_SIGNIFICANT_BIT;
    if (constantsPerStage)
        control |= CONTROL_CONSTANT_0_PER_STAGE | CONTROL_CONSTANT_1_PER_STAGE;
    uint32_t finalFlags = (finalCombiner.clampSum ? FINAL_CLAMP_SUM : 0) | (finalCombiner.complementSpecular ? FINAL_COMPLEMENT_SPECULAR : 0)
                          | (finalCombiner.complementSpare0 ? FINAL_COMPLEMENT_SPARE_0 : 0);
    const FinalCombiner &combiner = finalCombiner;
    uint32_t finalSecond = (InputByte(combiner.e) << 24) | (InputByte(combiner.f) << 16) | (InputByte(combiner.g) << 8) | finalFlags;
    push.Method(NV097_SET_COMBINER_CONTROL, control)
        .Method(NV097_SET_SPECULAR_FOG_FACTOR, {combiner.constant0, combiner.constant1})
        .Method(NV097_SET_COMBINER_SPECULAR_FOG_CW0, {InputWord(combiner.a, combiner.b, combiner.c, combiner.d), finalSecond});

    uint32_t modes = 0;
    uint32_t dotMappings = 0;
    uint32_t inputs = 0;
    uint32_t clipModes = 0;
    for (uint32_t stage = 0; stage < TEXTURE_SHADER_STAGES; stage++) {
        const TextureStage &texture = textureStages[stage];
        // A mode the stage cannot run is written as NONE (NV_texture_shader's consistency rule).
        TextureStageMode mode = ModeAllowed(texture.mode, stage) ? texture.mode : TextureStageMode::NONE;
        modes |= static_cast<uint32_t>(mode) << (stage * 5);
        clipModes |= static_cast<uint32_t>(texture.killWhenNotNegative & 0xF) << (stage * 4);
        if (stage >= 1)
            dotMappings |= (static_cast<uint32_t>(texture.dotMapping) & 0xF) << ((stage - 1) * 4);
        if (stage >= 2)
            inputs |= (static_cast<uint32_t>(texture.inputStage) & 0xF) << (16 + (stage - 2) * 4);
    }
    push.Method(NV097_SET_SHADER_STAGE_PROGRAM, modes)
        .Method(NV097_SET_DOT_RGBMAPPING, dotMappings)
        .Method(NV097_SET_SHADER_OTHER_STAGE_INPUT, inputs)
        .Method(NV097_SET_SHADER_CLIP_PLANE_MODE, clipModes);
    // The bump matrix's methods take m00, m01, m11, m10 (xemu's NV_PGRAPH_BUMPMAT mapping; unchecked on hardware).
    for (uint32_t stage = 1; stage < TEXTURE_SHADER_STAGES; stage++) {
        const TextureStage &texture = textureStages[stage];
        const float matrix[4] = {texture.bumpMatrix[0], texture.bumpMatrix[1], texture.bumpMatrix[3], texture.bumpMatrix[2]};
        push.SetBumpMatrix(stage, matrix).SetBumpScale(stage, texture.bumpScale).SetBumpOffset(stage, texture.bumpOffset);
    }
}

}  // namespace xodk::graphics::shader
