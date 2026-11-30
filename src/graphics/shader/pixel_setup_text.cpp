// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The ps.1.x front end (src/graphics/shader/shader.hpp): Direct3D 8's public pixel shader instruction set
// (ps.1.0 - ps.1.3), the part of it the NV2A runs as it is, mapped onto texture shader stages (one per texture
// instruction) and general combiner stages (one per arithmetic instruction, or per co-issued pair); r0 goes out
// through the final combiner. docs/shaders.md lists the subset and how each instruction maps.

#include "graphics/shader/shader_private.h"

#include <cstring>

namespace xodk::graphics::shader {

namespace {

// --- Registers

enum class RegisterKind : uint8_t {
    TEMPORARY,  // r0, r1
    TEXTURE,    // t0-t3
    COLOR,      // v0, v1
    CONSTANT,   // c0-c7
};

struct PixelRegister {
    RegisterKind kind = RegisterKind::TEMPORARY;
    uint8_t index = 0;
};

enum class SourceModifier : uint8_t {
    NONE,
    BIAS,  // _bias: x - 1/2
    BX2,   // _bx2: 2x - 1
};

struct PixelSource {
    PixelRegister reg;
    bool negate = false;
    bool invert = false;  // 1 - x
    SourceModifier modifier = SourceModifier::NONE;
    char channel = '\0';  // 'a' alpha, 'b' blue, or the portion's own
    uint32_t line = 0;
    uint32_t column = 0;
};

enum class PixelOperation : uint8_t {
    MOV,
    ADD,
    SUB,
    MUL,
    MAD,
    LRP,
    DP3,
    CND,
};

struct PixelOperationName {
    const char *name;
    PixelOperation operation;
    uint8_t sourceCount;
};

constexpr PixelOperationName PIXEL_OPERATIONS[] = {
    {"mov", PixelOperation::MOV, 1}, {"add", PixelOperation::ADD, 2}, {"sub", PixelOperation::SUB, 2}, {"mul", PixelOperation::MUL, 2},
    {"mad", PixelOperation::MAD, 3}, {"lrp", PixelOperation::LRP, 3}, {"dp3", PixelOperation::DP3, 2}, {"cnd", PixelOperation::CND, 3},
};

enum class TextureOperation : uint8_t {
    TEX,
    TEXCOORD,
    TEXKILL,
    TEXBEM,
    TEXBEML,
    TEXREG2AR,
    TEXREG2GB,
    TEXM3X2PAD,
    TEXM3X2TEX,
    TEXM3X3PAD,
    TEXM3X3TEX,
    TEXM3X3VSPEC,
};

struct TextureOperationName {
    const char *name;
    TextureOperation operation;
    bool readsStage;  // tN, tM
};

constexpr TextureOperationName TEXTURE_OPERATIONS[] = {
    {"tex", TextureOperation::TEX, false},
    {"texcoord", TextureOperation::TEXCOORD, false},
    {"texkill", TextureOperation::TEXKILL, false},
    {"texbem", TextureOperation::TEXBEM, true},
    {"texbeml", TextureOperation::TEXBEML, true},
    {"texreg2ar", TextureOperation::TEXREG2AR, true},
    {"texreg2gb", TextureOperation::TEXREG2GB, true},
    {"texm3x2pad", TextureOperation::TEXM3X2PAD, true},
    {"texm3x2tex", TextureOperation::TEXM3X2TEX, true},
    {"texm3x3pad", TextureOperation::TEXM3X3PAD, true},
    {"texm3x3tex", TextureOperation::TEXM3X3TEX, true},
    {"texm3x3vspec", TextureOperation::TEXM3X3VSPEC, true},
};

// Instructions the NV2A runs differently or not at all, with the reason.
struct Unsupported {
    const char *name;
    const char *reason;
};

constexpr Unsupported UNSUPPORTED_INSTRUCTIONS[] = {
    {"texm3x3spec", "its eye vector comes from a constant; use texm3x3vspec"},
    {"texm3x3", "it is ps.1.2's; the NV2A has no texture stage that returns the vector"},
    {"texdp3", "it is ps.1.2's"},
    {"texdp3tex", "it is ps.1.2's"},
    {"texreg2rgb", "it is ps.1.2's"},
    {"texm3x2depth", "it is ps.1.3's"},
    {"dp4", "it is ps.1.2's; the combiners have no four-component dot product"},
    {"cmp", "it is ps.1.2's"},
    {"bem", "it is ps.1.4's"},
    {"phase", "it is ps.1.4's"},
    {"texld", "it is ps.1.4's"},
    {"texcrd", "it is ps.1.4's"},
    {"xmma", "it is the Xbox assembler's own"},
    {"xmmc", "it is the Xbox assembler's own"},
    {"xdm", "it is the Xbox assembler's own"},
    {"xdd", "it is the Xbox assembler's own"},
    {"xfc", "it is the Xbox assembler's own; set finalCombiner in code"},
};

struct Masks {
    bool rgb = true;
    bool alpha = true;
};

// --- The parser

class PixelParser {
public:
    PixelParser(std::string_view text, size_t offset, const PixelSetupOptions &options, PixelSetup &setup,
                std::array<std::array<uint8_t, 2>, COMBINER_STAGES> &constantRegisters, Diagnostic &diagnostic)
        : reader(text, offset, CommentStyle::DIRECT3D), options(options), setup(setup), constantRegisters(constantRegisters), diagnostic(diagnostic)
    {
    }

    AssembleResult Run();

private:
    AssembleResult ParseLine(Token first);
    AssembleResult ParseDefinition();
    AssembleResult ParseTextureInstruction(const TextureOperationName &operation, const Token &at);
    AssembleResult ParseArithmetic(Token opcode, bool coissued);
    AssembleResult ParseRegisterWord(const Token &word, PixelRegister &reg, SourceModifier *modifier);
    AssembleResult ParseSource(PixelSource &source);
    AssembleResult ParseTextureRegister(int *stage, SourceModifier *modifier);
    AssembleResult ParseMasks(Masks &masks);
    AssembleResult ExpectEnd();
    AssembleResult Unexpected(const Token &token, const char *expected);

    AssembleResult InputOf(const PixelSource &source, bool rgb, uint32_t stage, CombinerInput &input);
    AssembleResult Complement(const PixelSource &source, bool rgb, uint32_t stage, CombinerInput &input);
    AssembleResult FillPortion(PixelOperation operation, const PixelSource *sources, bool rgb, bool alphaToo, uint32_t stage, CombinerRegister output,
                               OutputScale scale, const Token &at);

    TextReader reader;
    const PixelSetupOptions &options;
    PixelSetup &setup;
    std::array<std::array<uint8_t, 2>, COMBINER_STAGES> &constantRegisters;
    Diagnostic &diagnostic;

    float constants[8][4] = {};
    bool arithmeticSeen = false;
    int lastTextureStage = -1;
    TextureOperation lastTextureOperation = TextureOperation::TEX;
    uint32_t stageCount = 0;
    // The last arithmetic instruction wrote RGB only (so '+' may add an alpha one to its stage).
    bool lastWroteRgbOnly = false;
    bool spare0Written = false;
    // Registers written with _sat, per RGB and alpha: read back without their sign.
    bool saturated[2][16] = {};
};

AssembleResult PixelParser::Unexpected(const Token &token, const char *expected)
{
    if (token.kind == TokenKind::END || token.kind == TokenKind::NEWLINE)
        return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, token.line, token.column, "the line ends where %s should be", expected);
    return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, token.line, token.column, "\"%.*s\" where %s should be", static_cast<int>(token.text.size()),
                token.text.data(), expected);
}

AssembleResult PixelParser::ExpectEnd()
{
    Token end = reader.Peek();
    if (end.kind != TokenKind::NEWLINE && end.kind != TokenKind::END)
        return Unexpected(end, "the end of the line");
    return AssembleResult::SUCCESS;
}

CombinerRegister CombinerRegisterOf(const PixelRegister &reg)
{
    switch (reg.kind) {
    case RegisterKind::TEMPORARY:
        return reg.index == 0 ? CombinerRegister::SPARE_0 : CombinerRegister::SPARE_1;
    case RegisterKind::TEXTURE:
        return static_cast<CombinerRegister>(static_cast<uint8_t>(CombinerRegister::TEXTURE_0) + reg.index);
    case RegisterKind::COLOR:
        return reg.index == 0 ? CombinerRegister::DIFFUSE : CombinerRegister::SPECULAR;
    default:
        return CombinerRegister::ZERO;
    }
}

// "r0", "t2_bx2", "c5_bias": the register and the modifier after it.
AssembleResult PixelParser::ParseRegisterWord(const Token &word, PixelRegister &reg, SourceModifier *modifier)
{
    std::string_view text = word.text;
    size_t underscore = text.find('_');
    std::string_view name = text.substr(0, underscore);
    *modifier = SourceModifier::NONE;
    if (underscore != std::string_view::npos) {
        std::string_view suffix = text.substr(underscore);
        if (SameWord(suffix, "_bias"))
            *modifier = SourceModifier::BIAS;
        else if (SameWord(suffix, "_bx2"))
            *modifier = SourceModifier::BX2;
        else
            return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, word.line, word.column, "a source modifier is _bias or _bx2");
    }
    int index = -1;
    if (name.size() == 2 && name[1] >= '0' && name[1] <= '9')
        index = name[1] - '0';
    char letter = static_cast<char>(name.empty() ? '\0' : (name[0] | 0x20));
    struct Limit {
        char letter;
        RegisterKind kind;
        int count;
    };
    constexpr Limit LIMITS[] = {
        {'r', RegisterKind::TEMPORARY, 2},
        {'t', RegisterKind::TEXTURE, 4},
        {'v', RegisterKind::COLOR, 2},
        {'c', RegisterKind::CONSTANT, 8},
    };
    for (const Limit &limit : LIMITS) {
        if (letter == limit.letter && index >= 0 && index < limit.count) {
            reg.kind = limit.kind;
            reg.index = static_cast<uint8_t>(index);
            return AssembleResult::SUCCESS;
        }
    }
    return Fail(diagnostic, AssembleResult::INVALID_REGISTER, word.line, word.column, "\"%.*s\" is not a register (r0-r1, t0-t3, v0-v1, c0-c7)",
                static_cast<int>(name.size()), name.data());
}

AssembleResult PixelParser::ParseSource(PixelSource &source)
{
    Token first = reader.Peek();
    source.line = first.line;
    source.column = first.column;
    if (reader.Accept('-')) {
        source.negate = true;
    } else if (first.kind == TokenKind::NUMBER && first.text == "1") {
        reader.Next();
        if (!reader.Accept('-'))
            return Unexpected(reader.Peek(), "'-' (1 - register)");
        source.invert = true;
    }
    Token word = reader.Next();
    if (word.kind != TokenKind::IDENTIFIER)
        return Unexpected(word, "a register");
    if (ParseRegisterWord(word, source.reg, &source.modifier) != AssembleResult::SUCCESS)
        return diagnostic.result;
    if (reader.Accept('.')) {
        Token channel = reader.Next();
        if (channel.kind == TokenKind::IDENTIFIER && channel.text.size() == 1 && (SameWord(channel.text, "a") || SameWord(channel.text, "w")))
            source.channel = 'a';
        else if (channel.kind == TokenKind::IDENTIFIER && channel.text.size() == 1 && (SameWord(channel.text, "b") || SameWord(channel.text, "z")))
            source.channel = 'b';
        else
            return Fail(diagnostic, AssembleResult::INVALID_SWIZZLE, channel.line, channel.column, "a source selects .a (alpha) or .b (blue)");
    }
    if (source.invert && (source.negate || source.modifier != SourceModifier::NONE))
        return Fail(diagnostic, AssembleResult::INVALID_SWIZZLE, source.line, source.column, "1 - x takes no other modifier");
    return AssembleResult::SUCCESS;
}

AssembleResult PixelParser::ParseMasks(Masks &masks)
{
    masks = Masks{};
    if (!reader.Accept('.'))
        return AssembleResult::SUCCESS;
    Token letters = reader.Next();
    std::string_view text = letters.text;
    if (SameWord(text, "rgb") || SameWord(text, "xyz")) {
        masks.alpha = false;
    } else if (SameWord(text, "a") || SameWord(text, "w")) {
        masks.rgb = false;
    } else if (!SameWord(text, "rgba") && !SameWord(text, "xyzw")) {
        return Fail(diagnostic, AssembleResult::INVALID_SWIZZLE, letters.line, letters.column, "a write mask is .rgb, .a or .rgba");
    }
    return AssembleResult::SUCCESS;
}

// --- Combiner inputs

AssembleResult PixelParser::InputOf(const PixelSource &source, bool rgb, uint32_t stage, CombinerInput &input)
{
    if (source.reg.kind == RegisterKind::CONSTANT) {
        uint8_t wanted = static_cast<uint8_t>(source.reg.index + 1);
        std::array<uint8_t, 2> &slots = constantRegisters[stage];
        int slot = slots[0] == wanted ? 0 : slots[1] == wanted ? 1 : -1;
        if (slot < 0) {
            slot = slots[0] == 0 ? 0 : slots[1] == 0 ? 1 : -1;
            if (slot < 0) {
                return Fail(diagnostic, AssembleResult::TOO_MANY_CONSTANTS, source.line, source.column,
                            "a combiner stage reads at most two constants (a co-issued pair shares them)");
            }
            slots[slot] = wanted;
        }
        input.source = slot == 0 ? CombinerRegister::CONSTANT_0 : CombinerRegister::CONSTANT_1;
    } else {
        input.source = CombinerRegisterOf(source.reg);
        if (source.reg.kind == RegisterKind::TEXTURE && setup.textureStages[source.reg.index].mode == TextureStageMode::NONE) {
            return Fail(diagnostic, AssembleResult::INVALID_REGISTER, source.line, source.column, "t%u is read but no texture instruction sets it",
                        source.reg.index);
        }
    }
    if (rgb) {
        if (source.channel == 'b')
            return Fail(diagnostic, AssembleResult::INVALID_SWIZZLE, source.line, source.column, ".b selects blue in alpha instructions only");
        input.alpha = source.channel == 'a';
    } else {
        input.alpha = source.channel != 'b';
    }
    bool unsignedValue = saturated[input.alpha ? 1 : 0][static_cast<uint8_t>(input.source)] || source.reg.kind == RegisterKind::CONSTANT;
    if (source.invert) {
        input.mapping = InputMapping::UNSIGNED_INVERT;
    } else if (source.modifier == SourceModifier::BIAS) {
        input.mapping = source.negate ? InputMapping::HALF_BIAS_NEGATE : InputMapping::HALF_BIAS_NORMAL;
    } else if (source.modifier == SourceModifier::BX2) {
        input.mapping = source.negate ? InputMapping::EXPAND_NEGATE : InputMapping::EXPAND_NORMAL;
    } else if (source.negate) {
        input.mapping = InputMapping::SIGNED_NEGATE;
    } else {
        input.mapping = unsignedValue ? InputMapping::UNSIGNED_IDENTITY : InputMapping::SIGNED_IDENTITY;
    }
    return AssembleResult::SUCCESS;
}

// 1 - source, for lrp: the source as it is, complemented.
AssembleResult PixelParser::Complement(const PixelSource &source, bool rgb, uint32_t stage, CombinerInput &input)
{
    if (source.negate || source.invert || source.modifier != SourceModifier::NONE)
        return Fail(diagnostic, AssembleResult::INVALID_SWIZZLE, source.line, source.column, "lrp's first source takes no modifier");
    if (InputOf(source, rgb, stage, input) != AssembleResult::SUCCESS)
        return diagnostic.result;
    input.mapping = InputMapping::UNSIGNED_INVERT;
    return AssembleResult::SUCCESS;
}

AssembleResult PixelParser::FillPortion(PixelOperation operation, const PixelSource *sources, bool rgb, bool alphaToo, uint32_t stage, CombinerRegister output,
                                        OutputScale scale, const Token &at)
{
    CombinerPortion &portion = rgb ? setup.stages[stage].rgb : setup.stages[stage].alpha;
    portion = CombinerPortion{};
    portion.scale = scale;
    auto input = [&](const PixelSource &source, CombinerInput &target) {
        return InputOf(source, rgb, stage, target);
    };
    AssembleResult result = AssembleResult::SUCCESS;
    switch (operation) {
    case PixelOperation::MOV:
        result = input(sources[0], portion.a);
        portion.b = ONE;
        portion.abOutput = output;
        break;
    case PixelOperation::MUL:
        if ((result = input(sources[0], portion.a)) == AssembleResult::SUCCESS)
            result = input(sources[1], portion.b);
        portion.abOutput = output;
        break;
    case PixelOperation::ADD:
    case PixelOperation::SUB:
        if ((result = input(sources[0], portion.a)) == AssembleResult::SUCCESS)
            result = input(sources[1], portion.c);
        portion.b = ONE;
        portion.d = operation == PixelOperation::ADD ? ONE : MINUS_ONE;
        portion.sumOutput = output;
        break;
    case PixelOperation::MAD:
        if ((result = input(sources[0], portion.a)) == AssembleResult::SUCCESS && (result = input(sources[1], portion.b)) == AssembleResult::SUCCESS)
            result = input(sources[2], portion.c);
        portion.d = ONE;
        portion.sumOutput = output;
        break;
    case PixelOperation::LRP:
        if ((result = input(sources[0], portion.a)) == AssembleResult::SUCCESS && (result = input(sources[1], portion.b)) == AssembleResult::SUCCESS
            && (result = Complement(sources[0], rgb, stage, portion.c)) == AssembleResult::SUCCESS)
            result = input(sources[2], portion.d);
        portion.sumOutput = output;
        break;
    case PixelOperation::DP3:
        if (!rgb)
            return Fail(diagnostic, AssembleResult::INVALID_SWIZZLE, at.line, at.column, "dp3 writes .rgb or .rgba, not .a alone");
        if ((result = input(sources[0], portion.a)) == AssembleResult::SUCCESS)
            result = input(sources[1], portion.b);
        portion.abDotProduct = true;
        portion.abBlueToAlpha = alphaToo;
        portion.abOutput = output;
        break;
    case PixelOperation::CND: {
        const PixelSource &condition = sources[0];
        bool spare0Alpha = condition.reg.kind == RegisterKind::TEMPORARY && condition.reg.index == 0 && condition.channel == 'a' && !condition.negate
                           && !condition.invert && condition.modifier == SourceModifier::NONE;
        if (!spare0Alpha)
            return Fail(diagnostic, AssembleResult::INVALID_REGISTER, condition.line, condition.column, "cnd's condition is r0.a");
        if ((result = input(sources[2], portion.a)) == AssembleResult::SUCCESS)
            result = input(sources[1], portion.c);
        portion.b = ONE;
        portion.d = ONE;
        portion.mux = true;
        portion.sumOutput = output;
        break;
    }
    }
    return result;
}

// --- Instructions

AssembleResult PixelParser::ParseDefinition()
{
    Token word = reader.Next();
    PixelRegister reg;
    SourceModifier modifier = SourceModifier::NONE;
    if (word.kind != TokenKind::IDENTIFIER || ParseRegisterWord(word, reg, &modifier) != AssembleResult::SUCCESS || reg.kind != RegisterKind::CONSTANT
        || modifier != SourceModifier::NONE) {
        return Fail(diagnostic, AssembleResult::INVALID_REGISTER, word.line, word.column, "def sets a constant: def cN, r, g, b, a");
    }
    for (float &component : constants[reg.index]) {
        if (!reader.Accept(','))
            return Unexpected(reader.Peek(), "','");
        bool negative = reader.Accept('-');
        Token number = reader.Next();
        if (number.kind != TokenKind::NUMBER || !ParseFloat(number.text, &component))
            return Unexpected(number, "a number");
        if (negative && component != 0.0f) {
            return Fail(diagnostic, AssembleResult::UNSUPPORTED, number.line, number.column,
                        "the NV2A's combiner constants are 0 to 1: read a negative one as -cN or cN_bx2");
        }
    }
    return ExpectEnd();
}

// tN, or tN_bx2 where a dot product reads it.
AssembleResult PixelParser::ParseTextureRegister(int *stage, SourceModifier *modifier)
{
    Token word = reader.Next();
    PixelRegister reg;
    if (word.kind != TokenKind::IDENTIFIER || ParseRegisterWord(word, reg, modifier) != AssembleResult::SUCCESS || reg.kind != RegisterKind::TEXTURE)
        return Fail(diagnostic, AssembleResult::INVALID_REGISTER, word.line, word.column, "texture instructions take texture registers t0-t3");
    *stage = reg.index;
    return AssembleResult::SUCCESS;
}

AssembleResult PixelParser::ParseTextureInstruction(const TextureOperationName &operation, const Token &at)
{
    if (arithmeticSeen)
        return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, at.line, at.column, "texture instructions come before the arithmetic ones");
    int stage = 0;
    SourceModifier modifier = SourceModifier::NONE;
    if (ParseTextureRegister(&stage, &modifier) != AssembleResult::SUCCESS)
        return diagnostic.result;
    if (modifier != SourceModifier::NONE)
        return Fail(diagnostic, AssembleResult::INVALID_SWIZZLE, at.line, at.column, "a texture instruction's destination takes no modifier");
    if (stage <= lastTextureStage)
        return Fail(diagnostic, AssembleResult::INVALID_REGISTER, at.line, at.column, "texture instructions set t0 to t3 once each, in order");
    int input = 0;
    SourceModifier inputModifier = SourceModifier::NONE;
    if (operation.readsStage) {
        if (!reader.Accept(','))
            return Unexpected(reader.Peek(), "','");
        if (ParseTextureRegister(&input, &inputModifier) != AssembleResult::SUCCESS)
            return diagnostic.result;
        if (input >= stage)
            return Fail(diagnostic, AssembleResult::INVALID_REGISTER, at.line, at.column, "t%d reads t%d: it must read an earlier stage", stage, input);
        if (stage == 1 && input != 0)
            return Fail(diagnostic, AssembleResult::INVALID_REGISTER, at.line, at.column, "stage 1 always reads stage 0");
    }
    TextureKind kind = options.textures[stage];
    TextureStage &texture = setup.textureStages[stage];
    texture = TextureStage{};
    texture.inputStage = static_cast<uint8_t>(input);
    texture.dotMapping = inputModifier == SourceModifier::BX2 ? DotMapping::MINUS_ONE_TO_ONE_D3D : DotMapping::ZERO_TO_ONE;
    bool previousPad = lastTextureStage == stage - 1;
    switch (operation.operation) {
    case TextureOperation::TEX:
        texture.mode = kind == TextureKind::THREE_D ? TextureStageMode::PROJECT_3D
                       : kind == TextureKind::CUBE_MAP ? TextureStageMode::CUBE_MAP
                                                       : TextureStageMode::PROJECT_2D;
        break;
    case TextureOperation::TEXCOORD:
        texture.mode = TextureStageMode::PASS_THROUGH;
        break;
    case TextureOperation::TEXKILL:
        texture.mode = TextureStageMode::CLIP_PLANE;
        break;
    case TextureOperation::TEXBEM:
        texture.mode = TextureStageMode::BUMP_ENVIRONMENT_MAP;
        break;
    case TextureOperation::TEXBEML:
        texture.mode = TextureStageMode::BUMP_ENVIRONMENT_MAP_LUMINANCE;
        break;
    case TextureOperation::TEXREG2AR:
        texture.mode = TextureStageMode::DEPENDENT_AR;
        break;
    case TextureOperation::TEXREG2GB:
        texture.mode = TextureStageMode::DEPENDENT_GB;
        break;
    case TextureOperation::TEXM3X2PAD:
    case TextureOperation::TEXM3X3PAD:
        texture.mode = TextureStageMode::DOT_PRODUCT;
        break;
    case TextureOperation::TEXM3X2TEX:
        if (!previousPad || lastTextureOperation != TextureOperation::TEXM3X2PAD)
            return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, at.line, at.column, "texm3x2tex follows texm3x2pad in the stage before");
        texture.mode = TextureStageMode::DOT_ST;
        break;
    case TextureOperation::TEXM3X3TEX:
    case TextureOperation::TEXM3X3VSPEC: {
        bool twoPads = previousPad && lastTextureOperation == TextureOperation::TEXM3X3PAD && stage == 3
                       && setup.textureStages[1].mode == TextureStageMode::DOT_PRODUCT;
        if (!twoPads)
            return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, at.line, at.column, "the NV2A runs texm3x3pad t1, texm3x3pad t2, then this in t3");
        if (operation.operation == TextureOperation::TEXM3X3VSPEC) {
            texture.mode = TextureStageMode::DOT_REFLECT_SPECULAR;
        } else if (kind == TextureKind::TWO_D) {
            return Fail(diagnostic, AssembleResult::INVALID_REGISTER, at.line, at.column, "texm3x3tex samples a cube map or a 3D texture");
        } else {
            texture.mode = kind == TextureKind::THREE_D ? TextureStageMode::DOT_STR_3D : TextureStageMode::DOT_STR_CUBE;
        }
        break;
    }
    }
    if (operation.operation == TextureOperation::TEXM3X3PAD && stage == 3)
        return Fail(diagnostic, AssembleResult::INVALID_REGISTER, at.line, at.column, "texm3x3pad runs in t1 and t2");
    if (operation.operation == TextureOperation::TEXM3X2PAD && stage == 3)
        return Fail(diagnostic, AssembleResult::INVALID_REGISTER, at.line, at.column, "texm3x2pad runs in t1 or t2, before texm3x2tex");
    bool allowedHere = texture.mode != TextureStageMode::BUMP_ENVIRONMENT_MAP && texture.mode != TextureStageMode::BUMP_ENVIRONMENT_MAP_LUMINANCE
                       && texture.mode != TextureStageMode::DEPENDENT_AR && texture.mode != TextureStageMode::DEPENDENT_GB
                       && texture.mode != TextureStageMode::DOT_PRODUCT;
    if (!allowedHere && stage == 0)
        return Fail(diagnostic, AssembleResult::INVALID_REGISTER, at.line, at.column, "%s cannot run in t0", operation.name);
    lastTextureStage = stage;
    lastTextureOperation = operation.operation;
    return ExpectEnd();
}

AssembleResult PixelParser::ParseArithmetic(Token opcode, bool coissued)
{
    std::string_view text = opcode.text;
    size_t underscore = text.find('_');
    std::string_view name = text.substr(0, underscore);
    const PixelOperationName *operation = nullptr;
    for (const PixelOperationName &candidate : PIXEL_OPERATIONS) {
        if (SameWord(name, candidate.name))
            operation = &candidate;
    }
    if (operation == nullptr) {
        for (const Unsupported &unsupported : UNSUPPORTED_INSTRUCTIONS) {
            if (SameWord(name, unsupported.name)) {
                return Fail(diagnostic, AssembleResult::UNSUPPORTED, opcode.line, opcode.column, "%s is not supported: %s", unsupported.name,
                            unsupported.reason);
            }
        }
        return Fail(diagnostic, AssembleResult::UNKNOWN_INSTRUCTION, opcode.line, opcode.column, "\"%.*s\" is not a ps.1.1 instruction",
                    static_cast<int>(name.size()), name.data());
    }

    // The instruction modifiers: _x2, _x4, _d2, _bias (and _bx2 for _bias_x2), _sat.
    bool times2 = false;
    bool times4 = false;
    bool half = false;
    bool bias = false;
    bool saturate = false;
    while (underscore != std::string_view::npos) {
        size_t next = text.find('_', underscore + 1);
        std::string_view modifier = text.substr(underscore, next == std::string_view::npos ? std::string_view::npos : next - underscore);
        if (SameWord(modifier, "_x2")) {
            times2 = true;
        } else if (SameWord(modifier, "_x4")) {
            times4 = true;
        } else if (SameWord(modifier, "_d2")) {
            half = true;
        } else if (SameWord(modifier, "_bias")) {
            bias = true;
        } else if (SameWord(modifier, "_bx2")) {
            bias = true;
            times2 = true;
        } else if (SameWord(modifier, "_sat")) {
            saturate = true;
        } else {
            return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, opcode.line, opcode.column, "an instruction modifier is _x2, _x4, _d2, _bias or _sat");
        }
        underscore = next;
    }
    int scales = (times2 ? 1 : 0) + (times4 ? 1 : 0) + (half ? 1 : 0);
    if (scales > 1 || (bias && (times4 || half))) {
        return Fail(diagnostic, AssembleResult::UNSUPPORTED, opcode.line, opcode.column,
                    "the combiners scale by one of x2, x4 or 1/2, with a bias only before x2");
    }
    OutputScale scale = times2 ? (bias ? OutputScale::MINUS_HALF_TIMES_TWO : OutputScale::TIMES_TWO)
                        : times4 ? OutputScale::TIMES_FOUR
                        : half   ? OutputScale::HALF
                        : bias   ? OutputScale::MINUS_HALF
                                 : OutputScale::NONE;

    Token destinationWord = reader.Next();
    PixelRegister destination;
    SourceModifier destinationModifier = SourceModifier::NONE;
    if (destinationWord.kind != TokenKind::IDENTIFIER)
        return Unexpected(destinationWord, "a destination register");
    if (ParseRegisterWord(destinationWord, destination, &destinationModifier) != AssembleResult::SUCCESS)
        return diagnostic.result;
    if (destination.kind == RegisterKind::CONSTANT || destinationModifier != SourceModifier::NONE)
        return Fail(diagnostic, AssembleResult::INVALID_REGISTER, destinationWord.line, destinationWord.column, "the destination is r0-r1, t0-t3 or v0-v1");
    Masks masks;
    if (ParseMasks(masks) != AssembleResult::SUCCESS)
        return diagnostic.result;
    PixelSource sources[3];
    for (uint32_t index = 0; index < operation->sourceCount; index++) {
        if (!reader.Accept(','))
            return Unexpected(reader.Peek(), "','");
        if (ParseSource(sources[index]) != AssembleResult::SUCCESS)
            return diagnostic.result;
    }
    if (ExpectEnd() != AssembleResult::SUCCESS)
        return diagnostic.result;

    uint32_t stage = stageCount;
    if (coissued) {
        if (!lastWroteRgbOnly || masks.rgb || !masks.alpha) {
            return Fail(diagnostic, AssembleResult::PAIRING_IMPOSSIBLE, opcode.line, opcode.column,
                        "'+' co-issues an .a instruction with an .rgb instruction before it");
        }
        stage = stageCount - 1;
    } else {
        if (stageCount == COMBINER_STAGES)
            return Fail(diagnostic, AssembleResult::TOO_MANY_INSTRUCTIONS, opcode.line, opcode.column, "the NV2A has 8 combiner stages");
        setup.stages[stage] = CombinerStage{};
        constantRegisters[stage] = {0, 0};
        stageCount++;
    }
    arithmeticSeen = true;
    CombinerRegister output = CombinerRegisterOf(destination);
    bool dotProduct = operation->operation == PixelOperation::DP3;
    if (masks.rgb) {
        if (FillPortion(operation->operation, sources, true, dotProduct && masks.alpha, stage, output, scale, opcode) != AssembleResult::SUCCESS)
            return diagnostic.result;
    }
    if (masks.alpha && !(dotProduct && masks.rgb)) {
        if (FillPortion(operation->operation, sources, false, false, stage, output, scale, opcode) != AssembleResult::SUCCESS)
            return diagnostic.result;
    }
    uint8_t written = static_cast<uint8_t>(output);
    if (masks.rgb)
        saturated[0][written] = saturate;
    if (masks.alpha)
        saturated[1][written] = saturate;
    if (output == CombinerRegister::SPARE_0)
        spare0Written = true;
    lastWroteRgbOnly = masks.rgb && !masks.alpha && !coissued;
    return AssembleResult::SUCCESS;
}

AssembleResult PixelParser::ParseLine(Token first)
{
    bool coissued = false;
    if (first.kind == TokenKind::PUNCTUATION && first.text == "+") {
        coissued = true;
        first = reader.Next();
    }
    if (first.kind != TokenKind::IDENTIFIER)
        return Unexpected(first, "an instruction");
    if (!coissued && SameWord(first.text, "def"))
        return ParseDefinition();
    if (!coissued && SameWord(first.text, "nop"))
        return ExpectEnd();
    if (!coissued) {
        for (const TextureOperationName &operation : TEXTURE_OPERATIONS) {
            if (SameWord(first.text, operation.name))
                return ParseTextureInstruction(operation, first);
        }
    }
    return ParseArithmetic(first, coissued);
}

AssembleResult PixelParser::Run()
{
    for (;;) {
        Token token = reader.Next();
        if (token.kind == TokenKind::NEWLINE)
            continue;
        if (token.kind == TokenKind::END)
            break;
        if (ParseLine(token) != AssembleResult::SUCCESS)
            return diagnostic.result;
    }
    if (!spare0Written)
        return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, 0, 0, "the shader never writes r0, its result");
    setup.stageCount = stageCount;
    setup.constantsPerStage = true;
    for (uint32_t stage = 0; stage < stageCount; stage++) {
        if (constantRegisters[stage][0] != 0)
            setup.stages[stage].constant0 = PackCombinerConstant(constants[constantRegisters[stage][0] - 1]);
        if (constantRegisters[stage][1] != 0)
            setup.stages[stage].constant1 = PackCombinerConstant(constants[constantRegisters[stage][1] - 1]);
    }
    // r0 out: RGB = 0 * 0 + 1 * 0 + r0 (D), alpha = r0's (G).
    setup.finalCombiner = FinalCombiner{};
    setup.finalCombiner.d = CombinerInput{CombinerRegister::SPARE_0, false, InputMapping::UNSIGNED_IDENTITY};
    setup.finalCombiner.g = CombinerInput{CombinerRegister::SPARE_0, true, InputMapping::UNSIGNED_IDENTITY};
    return AssembleResult::SUCCESS;
}

bool StartsWithWord(std::string_view text, std::string_view prefix)
{
    if (text.size() < prefix.size() || !SameWord(text.substr(0, prefix.size()), prefix))
        return false;
    return text.size() == prefix.size() || text[prefix.size()] == '\n' || text[prefix.size()] == '\r' || text[prefix.size()] == ' '
           || text[prefix.size()] == '\t' || text[prefix.size()] == ';';
}

}  // namespace

AssembleResult PixelSetup::Assemble(std::string_view text, const PixelSetupOptions &options)
{
    diagnostic = Diagnostic{};
    size_t start = SkipLeadingComments(text);
    std::string_view rest = text.substr(start);
    size_t versionLength = 0;
    for (std::string_view version : {"ps.1.0", "ps.1.1", "ps.1.2", "ps.1.3", "xps.1.1", "ps_1_0", "ps_1_1", "ps_1_2", "ps_1_3"}) {
        if (StartsWithWord(rest, version))
            versionLength = version.size();
    }
    if (versionLength == 0) {
        uint32_t line = 0;
        uint32_t column = 0;
        LocateOffset(text, start, &line, &column);
        if (rest.starts_with("ps.") || rest.starts_with("ps_"))
            return Fail(diagnostic, AssembleResult::UNSUPPORTED, line, column, "the NV2A runs ps.1.0 to ps.1.3 pixel shaders");
        return Fail(diagnostic, AssembleResult::NO_VERSION, line, column, "a pixel shader starts with ps.1.1 (or ps.1.0, ps.1.2, ps.1.3)");
    }
    PixelSetup assembled;
    std::array<std::array<uint8_t, 2>, COMBINER_STAGES> registers{};
    PixelParser parser(text, start + versionLength, options, assembled, registers, diagnostic);
    if (parser.Run() != AssembleResult::SUCCESS)
        return diagnostic.result;
    Diagnostic kept = diagnostic;
    *this = assembled;
    constantRegisters = registers;
    diagnostic = kept;
    return AssembleResult::SUCCESS;
}

}  // namespace xodk::graphics::shader
