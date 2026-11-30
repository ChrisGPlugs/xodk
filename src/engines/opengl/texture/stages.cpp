// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Texture targets and units (texture/textures.h): GL's target names, the texture each unit binds, and what each of the
// four texture stages samples for a draw (GL 1.5 §3.8.15: a unit's highest-priority enabled target; an incomplete
// texture turns the unit off; with GL_TEXTURE_SHADER_NV on, the target the unit's shader operation reads instead).

#include "engines/opengl/texture/textures.h"

#include "engines/opengl/state/resources.h"
#include "engines/opengl/texture/texture_shader.h"

namespace xodk::graphics::gl {

namespace {

constexpr GLenum TARGET_NAMES[TEXTURE_TARGETS] = {GL_TEXTURE_1D, GL_TEXTURE_2D, GL_TEXTURE_3D, GL_TEXTURE_RECTANGLE_ARB, GL_TEXTURE_CUBE_MAP};

}  // namespace

std::optional<TextureTarget> FindTextureTarget(GLenum target)
{
    for (int index = 0; index < TEXTURE_TARGETS; index++) {
        if (TARGET_NAMES[index] == target)
            return static_cast<TextureTarget>(index);
    }
    return std::nullopt;
}

GLenum TargetName(TextureTarget target)
{
    return TARGET_NAMES[static_cast<int>(target)];
}

int CubeFaceOf(GLenum target)
{
    if (target >= GL_TEXTURE_CUBE_MAP_POSITIVE_X && target <= GL_TEXTURE_CUBE_MAP_NEGATIVE_Z)
        return static_cast<int>(target - GL_TEXTURE_CUBE_MAP_POSITIVE_X);
    return 0;
}

TextureObject &BoundTexture(Context &context, TextureTarget target)
{
    TextureUnit &unit = context.state.texture.units[context.state.transform.activeTextureUnit];
    return *unit.bound[static_cast<int>(target)];
}

TextureObject *SampleableTexture(const Context &context, int unit, TextureTarget target)
{
    TextureObject *texture = context.state.texture.units[unit].bound[static_cast<int>(target)];
    if (texture == nullptr || !IsComplete(*texture))
        return nullptr;
    // A paletted texture needs its palette.
    if (texture->storage.format == Storage::INDEX8 && PaletteOf(context, *texture).memory == nullptr)
        return nullptr;
    return texture;
}

std::optional<StageTexture> StageTextureOf(const Context &context, int unit)
{
    if (context.state.textureShaders.enabled) {
        const ShaderStage &stage = ResolveTextureShader(context).stages[unit];
        if (stage.texture == nullptr)
            return std::nullopt;
        return StageTexture{stage.texture, stage.target};
    }
    const TextureUnit &state = context.state.texture.units[unit];
    for (int target = TEXTURE_TARGETS - 1; target >= 0; target--) {
        if ((state.enabledTargets & (1u << target)) == 0)
            continue;
        TextureObject *texture = SampleableTexture(context, unit, static_cast<TextureTarget>(target));
        if (texture == nullptr)
            return std::nullopt;
        return StageTexture{texture, static_cast<TextureTarget>(target)};
    }
    return std::nullopt;
}

void MarkTexturesUsed(Context &context)
{
    for (TextureObject *texture : context.objects.stageTextures) {
        if (texture == nullptr)
            continue;
        MarkUsed(context, texture->use);
        if (texture->storage.format != Storage::INDEX8)
            continue;
        if (context.state.texture.sharedPalette && context.objects.sharedPalette.memory != nullptr)
            MarkUsed(context, context.objects.sharedPaletteUse);
        else
            MarkUsed(context, texture->paletteUse);
    }
}

}  // namespace xodk::graphics::gl
