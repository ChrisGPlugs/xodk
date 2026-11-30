// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The vertex program front ends (src/graphics/shader/shader_private.h): NV_vertex_program 1.0 and 1.1 text (the NVIDIA
// extension specifications NV_vertex_program and NV_vertex_program1_1) and Direct3D 8's vs.1.1 instruction set (its
// public documentation), with the NV2A's extras (r12, rcc, dph, oB0/oB1, '+' pairing), both into the intermediate form.

#include "graphics/shader/shader_private.h"

#include <cstring>

namespace xodk::graphics::shader {

namespace {

// --- What the two syntaxes share

enum class Syntax : uint8_t {
    NV_1_0,
    NV_1_1,
    DIRECT3D,
};

struct OperationName {
    const char *name;
    Operation operation;
    uint8_t sourceCount;
    bool scalarSource;  // reads one component (rcp, rsq, ...)
    bool nv11Only;      // NV_vertex_program1_1 only
};

constexpr OperationName NV_OPERATIONS[] = {
    {"ARL", Operation::ARL, 1, true, false},  {"MOV", Operation::MOV, 1, false, false}, {"MUL", Operation::MUL, 2, false, false},
    {"ADD", Operation::ADD, 2, false, false}, {"MAD", Operation::MAD, 3, false, false}, {"RCP", Operation::RCP, 1, true, false},
    {"RSQ", Operation::RSQ, 1, true, false},  {"DP3", Operation::DP3, 2, false, false}, {"DP4", Operation::DP4, 2, false, false},
    {"DST", Operation::DST, 2, false, false}, {"LIT", Operation::LIT, 1, false, false}, {"MIN", Operation::MIN, 2, false, false},
    {"MAX", Operation::MAX, 2, false, false}, {"SLT", Operation::SLT, 2, false, false}, {"SGE", Operation::SGE, 2, false, false},
    {"EXP", Operation::EXP, 1, true, false},  {"LOG", Operation::LOG, 1, true, false},  {"DPH", Operation::DPH, 2, false, true},
    {"RCC", Operation::RCC, 1, true, true},   {"SUB", Operation::SUB, 2, false, true},  {"ABS", Operation::ABS, 1, false, true},
};

constexpr OperationName DIRECT3D_OPERATIONS[] = {
    {"nop", Operation::NOP, 0, false, false},
    {"mov", Operation::MOV, 1, false, false},
    {"add", Operation::ADD, 2, false, false},
    {"sub", Operation::SUB, 2, false, false},
    {"mad", Operation::MAD, 3, false, false},
    {"mul", Operation::MUL, 2, false, false},
    {"rcp", Operation::RCP, 1, true, false},
    {"rcc", Operation::RCC, 1, true, false},
    {"rsq", Operation::RSQ, 1, true, false},
    {"dp3", Operation::DP3, 2, false, false},
    {"dp4", Operation::DP4, 2, false, false},
    {"dph", Operation::DPH, 2, false, false},
    {"dst", Operation::DST, 2, false, false},
    {"lit", Operation::LIT, 1, false, false},
    {"min", Operation::MIN, 2, false, false},
    {"max", Operation::MAX, 2, false, false},
    {"slt", Operation::SLT, 2, false, false},
    {"sge", Operation::SGE, 2, false, false},
    {"expp", Operation::EXP, 1, true, false},
    {"logp", Operation::LOG, 1, true, false},
    {"exp", Operation::EXPONENT_FULL, 1, true, false},
    {"log", Operation::LOGARITHM_FULL, 1, true, false},
    {"frc", Operation::FRACTION, 1, false, false},
    {"m4x4", Operation::MATRIX_4X4, 2, false, false},
    {"m4x3", Operation::MATRIX_4X3, 2, false, false},
    {"m3x4", Operation::MATRIX_3X4, 2, false, false},
    {"m3x3", Operation::MATRIX_3X3, 2, false, false},
    {"m3x2", Operation::MATRIX_3X2, 2, false, false},
};

// NV_vertex_program's attribute names (v[0] to v[15]); the NV2A numbers them differently from v[8] on.
constexpr const char *NV_ATTRIBUTE_NAMES[] = {"OPOS", "WGHT", "NRML", "COL0", "COL1", "FOGC", "", "", "TEX0", "TEX1", "TEX2", "TEX3",
                                              "TEX4", "TEX5", "TEX6", "TEX7"};

struct OutputName {
    const char *name;
    int16_t output;
};

constexpr OutputName NV_OUTPUT_NAMES[] = {
    {"HPOS", OUTPUT_POSITION}, {"COL0", OUTPUT_DIFFUSE},          {"COL1", OUTPUT_SPECULAR},          {"BFC0", OUTPUT_BACK_DIFFUSE},
    {"BFC1", OUTPUT_BACK_SPECULAR}, {"FOGC", OUTPUT_FOG},          {"PSIZ", OUTPUT_POINT_SIZE},        {"TEX0", OUTPUT_TEXTURE_0},
    {"TEX1", OUTPUT_TEXTURE_0 + 1}, {"TEX2", OUTPUT_TEXTURE_0 + 2}, {"TEX3", OUTPUT_TEXTURE_0 + 3},
};

constexpr OutputName DIRECT3D_OUTPUT_NAMES[] = {
    {"oPos", OUTPUT_POSITION},    {"oD0", OUTPUT_DIFFUSE},           {"oD1", OUTPUT_SPECULAR},          {"oB0", OUTPUT_BACK_DIFFUSE},
    {"oB1", OUTPUT_BACK_SPECULAR}, {"oFog", OUTPUT_FOG},              {"oPts", OUTPUT_POINT_SIZE},       {"oT0", OUTPUT_TEXTURE_0},
    {"oT1", OUTPUT_TEXTURE_0 + 1}, {"oT2", OUTPUT_TEXTURE_0 + 2},     {"oT3", OUTPUT_TEXTURE_0 + 3},
};

class Parser {
public:
    Parser(std::string_view text, size_t offset, Syntax syntax, Diagnostic &diagnostic)
        : reader(text, offset, syntax == Syntax::DIRECT3D ? CommentStyle::DIRECT3D : CommentStyle::HASH), syntax(syntax), diagnostic(diagnostic)
    {
    }

    AssembleResult ParseProgram(std::vector<Instruction> &program, ConstantSymbols &symbols);

private:
    AssembleResult ParseNvStatement(const Token &opcode, std::vector<Instruction> &program);
    AssembleResult ParseDirect3DLine(Token opcode, std::vector<Instruction> &program, ConstantSymbols &symbols);
    AssembleResult ParseDefinition(const Token &opcode, ConstantSymbols &symbols);
    AssembleResult ParseOperands(const OperationName &operation, const Token &opcode, Instruction &instruction);
    AssembleResult ParseDestination(DestinationOperand &destination, bool addressRegister);
    AssembleResult ParseSource(SourceOperand &source, bool scalar);
    AssembleResult ParseRegister(SourceOperand &source, const Token &name);
    AssembleResult ParseConstantIndex(SourceOperand &source, const Token &at);
    AssembleResult ParseSwizzle(uint8_t swizzle[4], bool scalar, const Token &at);
    AssembleResult ParseMask(uint8_t *mask);
    AssembleResult Expect(char punctuation, const char *what);
    AssembleResult Unexpected(const Token &token, const char *expected);

    TextReader reader;
    Syntax syntax;
    Diagnostic &diagnostic;
};

// The register number written after a letter prefix ("R11" -> 11), or -1.
int NumberAfter(std::string_view word, size_t prefix)
{
    int value = 0;
    if (word.size() <= prefix || !ParseInteger(word.substr(prefix), &value))
        return -1;
    return value;
}

int ComponentOf(char letter)
{
    switch (letter) {
    case 'x':
    case 'X':
        return 0;
    case 'y':
    case 'Y':
        return 1;
    case 'z':
    case 'Z':
        return 2;
    case 'w':
    case 'W':
        return 3;
    default:
        return -1;
    }
}

AssembleResult Parser::Unexpected(const Token &token, const char *expected)
{
    if (token.kind == TokenKind::END)
        return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, token.line, token.column, "the text ends where %s should be", expected);
    if (token.kind == TokenKind::NEWLINE)
        return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, token.line, token.column, "the line ends where %s should be", expected);
    return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, token.line, token.column, "\"%.*s\" where %s should be", static_cast<int>(token.text.size()),
                token.text.data(), expected);
}

AssembleResult Parser::Expect(char punctuation, const char *what)
{
    if (reader.Accept(punctuation))
        return AssembleResult::SUCCESS;
    return Unexpected(reader.Peek(), what);
}

// --- Swizzles and masks

AssembleResult Parser::ParseSwizzle(uint8_t swizzle[4], bool scalar, const Token &at)
{
    if (!reader.Accept('.')) {
        if (scalar) {
            return Fail(diagnostic, AssembleResult::INVALID_SWIZZLE, at.line, at.column,
                        "this instruction reads one component: write it (.x, .y, .z or .w)");
        }
        return AssembleResult::SUCCESS;
    }
    Token letters = reader.Next();
    if (letters.kind != TokenKind::IDENTIFIER || letters.text.size() > 4)
        return Fail(diagnostic, AssembleResult::INVALID_SWIZZLE, letters.line, letters.column, "a swizzle is one to four of x, y, z and w");
    for (size_t index = 0; index < 4; index++) {
        int component = ComponentOf(letters.text[index < letters.text.size() ? index : letters.text.size() - 1]);
        if (component < 0)
            return Fail(diagnostic, AssembleResult::INVALID_SWIZZLE, letters.line, letters.column, "a swizzle is one to four of x, y, z and w");
        swizzle[index] = static_cast<uint8_t>(component);
    }
    if (scalar && letters.text.size() != 1) {
        return Fail(diagnostic, AssembleResult::INVALID_SWIZZLE, letters.line, letters.column,
                    "this instruction reads one component: write one (.x, .y, .z or .w)");
    }
    return AssembleResult::SUCCESS;
}

AssembleResult Parser::ParseMask(uint8_t *mask)
{
    *mask = MASK_XYZW;
    if (!reader.Accept('.'))
        return AssembleResult::SUCCESS;
    Token letters = reader.Next();
    if (letters.kind != TokenKind::IDENTIFIER || letters.text.size() > 4)
        return Fail(diagnostic, AssembleResult::INVALID_SWIZZLE, letters.line, letters.column, "a write mask is x, y, z and w in that order");
    *mask = 0;
    int previous = -1;
    for (char letter : letters.text) {
        int component = ComponentOf(letter);
        if (component <= previous)
            return Fail(diagnostic, AssembleResult::INVALID_SWIZZLE, letters.line, letters.column, "a write mask is x, y, z and w in that order");
        previous = component;
        *mask |= static_cast<uint8_t>(MASK_X >> component);
    }
    return AssembleResult::SUCCESS;
}

// --- Registers

// c[N], c[A0.x], c[A0.x + N], c[A0.x - N] and (vs.1.1) c[N + a0.x], after the '['.
AssembleResult Parser::ParseConstantIndex(SourceOperand &source, const Token &at)
{
    source.file = RegisterFile::CONSTANT;
    int offset = 0;
    bool negative = reader.Accept('-');
    Token first = reader.Next();
    if (first.kind == TokenKind::NUMBER) {
        if (!ParseInteger(first.text, &offset))
            return Unexpected(first, "a constant number");
        if (negative)
            offset = -offset;
        if (reader.Accept('+')) {
            Token address = reader.Next();
            if (address.kind != TokenKind::IDENTIFIER || !SameWord(address.text, "a0") || syntax != Syntax::DIRECT3D)
                return Unexpected(address, "a0.x");
            if (Expect('.', "a0.x") != AssembleResult::SUCCESS || !reader.AcceptWord("x"))
                return Unexpected(reader.Peek(), "a0.x");
            source.relative = true;
        }
    } else if (!negative && first.kind == TokenKind::IDENTIFIER && SameWord(first.text, "a0")) {
        if (Expect('.', "A0.x") != AssembleResult::SUCCESS)
            return diagnostic.result;
        if (!reader.AcceptWord("x"))
            return Unexpected(reader.Peek(), "A0.x");
        source.relative = true;
        if (reader.Accept('+') || reader.Peek().text == "-") {
            bool minus = reader.Accept('-');
            Token number = reader.Next();
            if (number.kind != TokenKind::NUMBER || !ParseInteger(number.text, &offset))
                return Unexpected(number, "an offset");
            if (minus)
                offset = -offset;
        }
    } else {
        return Unexpected(first, "a constant number or A0.x");
    }
    if (Expect(']', "']'") != AssembleResult::SUCCESS)
        return diagnostic.result;
    if (offset < FIRST_CONSTANT_REGISTER || offset > LAST_CONSTANT_REGISTER) {
        return Fail(diagnostic, AssembleResult::INVALID_REGISTER, at.line, at.column, "c[%d] is outside c[%d] to c[%d]", offset,
                    FIRST_CONSTANT_REGISTER, LAST_CONSTANT_REGISTER);
    }
    source.index = static_cast<int16_t>(offset);
    return AssembleResult::SUCCESS;
}

// A source register starting at name.
AssembleResult Parser::ParseRegister(SourceOperand &source, const Token &name)
{
    std::string_view word = name.text;
    if (syntax == Syntax::DIRECT3D) {
        if ((word[0] == 'r' || word[0] == 'R') && NumberAfter(word, 1) >= 0) {
            int index = NumberAfter(word, 1);
            if (index > POSITION_TEMPORARY)
                return Fail(diagnostic, AssembleResult::INVALID_REGISTER, name.line, name.column, "there are temporaries r0 to r11 (and r12, oPos)");
            source.file = RegisterFile::TEMPORARY;
            source.index = static_cast<int16_t>(index);
            return AssembleResult::SUCCESS;
        }
        if ((word[0] == 'v' || word[0] == 'V') && NumberAfter(word, 1) >= 0) {
            int index = NumberAfter(word, 1);
            if (index > 15)
                return Fail(diagnostic, AssembleResult::INVALID_REGISTER, name.line, name.column, "there are attributes v0 to v15");
            source.file = RegisterFile::ATTRIBUTE;
            source.index = static_cast<int16_t>(index);
            return AssembleResult::SUCCESS;
        }
        if (word == "c" || word == "C") {
            if (reader.Accept('['))
                return ParseConstantIndex(source, name);
            if (!reader.Accept('-'))
                return Unexpected(reader.Peek(), "a constant number");
            Token number = reader.Next();
            int index = 0;
            if (number.kind != TokenKind::NUMBER || !ParseInteger(number.text, &index) || -index < FIRST_CONSTANT_REGISTER)
                return Fail(diagnostic, AssembleResult::INVALID_REGISTER, name.line, name.column, "constants are c-96 to c95");
            source.file = RegisterFile::CONSTANT;
            source.index = static_cast<int16_t>(-index);
            return AssembleResult::SUCCESS;
        }
        if ((word[0] == 'c' || word[0] == 'C') && NumberAfter(word, 1) >= 0) {
            int index = NumberAfter(word, 1);
            if (index > LAST_CONSTANT_REGISTER)
                return Fail(diagnostic, AssembleResult::INVALID_REGISTER, name.line, name.column, "constants are c-96 to c95");
            source.file = RegisterFile::CONSTANT;
            source.index = static_cast<int16_t>(index);
            return AssembleResult::SUCCESS;
        }
        return Fail(diagnostic, AssembleResult::INVALID_REGISTER, name.line, name.column, "\"%.*s\" is not a register a vertex shader reads",
                    static_cast<int>(word.size()), word.data());
    }

    if (word[0] == 'R' && NumberAfter(word, 1) >= 0) {
        int index = NumberAfter(word, 1);
        if (index > POSITION_TEMPORARY)
            return Fail(diagnostic, AssembleResult::INVALID_REGISTER, name.line, name.column, "there are temporaries R0 to R11 (and R12, oPos)");
        source.file = RegisterFile::TEMPORARY;
        source.index = static_cast<int16_t>(index);
        return AssembleResult::SUCCESS;
    }
    if (word == "v") {
        if (Expect('[', "'['") != AssembleResult::SUCCESS)
            return diagnostic.result;
        Token attribute = reader.Next();
        int index = -1;
        if (attribute.kind == TokenKind::NUMBER) {
            if (!ParseInteger(attribute.text, &index) || index > 15)
                index = -1;
        } else if (attribute.kind == TokenKind::IDENTIFIER) {
            for (int candidate = 0; candidate < 16; candidate++) {
                if (NV_ATTRIBUTE_NAMES[candidate][0] != '\0' && attribute.text == NV_ATTRIBUTE_NAMES[candidate])
                    index = candidate;
            }
        }
        if (index < 0)
            return Fail(diagnostic, AssembleResult::INVALID_REGISTER, attribute.line, attribute.column, "attributes are v[0] to v[15] or v[OPOS] and the like");
        // TEX0-TEX6 (v[8] to v[14]) are the NV2A's attributes 9 to 15, v[15] (TEX7) its attribute 8, as OpenGL's generic
        // attributes are.
        source.file = RegisterFile::ATTRIBUTE;
        source.index = GENERIC_ATTRIBUTE_REGISTERS[index];
        return Expect(']', "']'");
    }
    if (word == "c") {
        if (Expect('[', "'['") != AssembleResult::SUCCESS)
            return diagnostic.result;
        return ParseConstantIndex(source, name);
    }
    return Fail(diagnostic, AssembleResult::INVALID_REGISTER, name.line, name.column, "\"%.*s\" is not a register a vertex program reads",
                static_cast<int>(word.size()), word.data());
}

AssembleResult Parser::ParseSource(SourceOperand &source, bool scalar)
{
    source.negate = reader.Accept('-');
    Token name = reader.Next();
    if (name.kind != TokenKind::IDENTIFIER)
        return Unexpected(name, "a register");
    if (ParseRegister(source, name) != AssembleResult::SUCCESS)
        return diagnostic.result;
    return ParseSwizzle(source.swizzle, scalar, name);
}

AssembleResult Parser::ParseDestination(DestinationOperand &destination, bool addressRegister)
{
    Token name = reader.Next();
    if (name.kind != TokenKind::IDENTIFIER)
        return Unexpected(name, "a register");
    std::string_view word = name.text;
    if (SameWord(word, "a0")) {
        if (!addressRegister) {
            return Fail(diagnostic, AssembleResult::INVALID_REGISTER, name.line, name.column,
                        syntax == Syntax::DIRECT3D ? "only mov writes a0.x" : "only ARL writes A0.x");
        }
        destination.file = RegisterFile::ADDRESS;
        destination.index = 0;
        if (ParseMask(&destination.mask) != AssembleResult::SUCCESS)
            return diagnostic.result;
        if (destination.mask != MASK_X)
            return Fail(diagnostic, AssembleResult::INVALID_SWIZZLE, name.line, name.column, "the address register is a0.x");
        return AssembleResult::SUCCESS;
    }
    if (addressRegister && syntax != Syntax::DIRECT3D)
        return Fail(diagnostic, AssembleResult::INVALID_REGISTER, name.line, name.column, "ARL writes A0.x");

    char temporaryLetter = syntax == Syntax::DIRECT3D ? 'r' : 'R';
    if ((word[0] == temporaryLetter || (syntax == Syntax::DIRECT3D && word[0] == 'R')) && NumberAfter(word, 1) >= 0) {
        int index = NumberAfter(word, 1);
        if (index >= static_cast<int>(TEMPORARY_REGISTERS)) {
            return Fail(diagnostic, AssembleResult::INVALID_REGISTER, name.line, name.column, "the writable temporaries are %c0 to %c11", temporaryLetter,
                        temporaryLetter);
        }
        destination.file = RegisterFile::TEMPORARY;
        destination.index = static_cast<int16_t>(index);
        return ParseMask(&destination.mask);
    }

    int16_t output = -1;
    if (syntax == Syntax::DIRECT3D) {
        for (const OutputName &candidate : DIRECT3D_OUTPUT_NAMES) {
            if (SameWord(word, candidate.name))
                output = candidate.output;
        }
    } else if (word == "o") {
        if (Expect('[', "'['") != AssembleResult::SUCCESS)
            return diagnostic.result;
        Token outputName = reader.Next();
        for (const OutputName &candidate : NV_OUTPUT_NAMES) {
            if (outputName.text == candidate.name)
                output = candidate.output;
        }
        if (output < 0) {
            return Fail(diagnostic, AssembleResult::INVALID_REGISTER, outputName.line, outputName.column,
                        "outputs are o[HPOS], o[COL0], o[COL1], o[BFC0], o[BFC1], o[FOGC], o[PSIZ] and o[TEX0] to o[TEX3]");
        }
        if (Expect(']', "']'") != AssembleResult::SUCCESS)
            return diagnostic.result;
    }
    if (output < 0) {
        return Fail(diagnostic, AssembleResult::INVALID_REGISTER, name.line, name.column, "\"%.*s\" is not a register a vertex program writes",
                    static_cast<int>(word.size()), word.data());
    }
    destination.file = RegisterFile::OUTPUT;
    destination.index = output;
    return ParseMask(&destination.mask);
}

AssembleResult Parser::ParseOperands(const OperationName &operation, const Token &opcode, Instruction &instruction)
{
    instruction.operation = operation.operation;
    instruction.sourceCount = operation.sourceCount;
    instruction.line = opcode.line;
    instruction.column = opcode.column;
    if (operation.sourceCount == 0)
        return AssembleResult::SUCCESS;
    bool addressRegister = operation.operation == Operation::ARL || (syntax == Syntax::DIRECT3D && operation.operation == Operation::MOV);
    if (ParseDestination(instruction.destination, addressRegister) != AssembleResult::SUCCESS)
        return diagnostic.result;
    bool scalar = operation.scalarSource;
    if (instruction.destination.file == RegisterFile::ADDRESS) {
        instruction.operation = Operation::ARL;
        scalar = true;
    }
    for (uint32_t index = 0; index < operation.sourceCount; index++) {
        if (Expect(',', "','") != AssembleResult::SUCCESS)
            return diagnostic.result;
        if (ParseSource(instruction.sources[index], scalar) != AssembleResult::SUCCESS)
            return diagnostic.result;
    }
    return AssembleResult::SUCCESS;
}

// --- NV_vertex_program

AssembleResult Parser::ParseNvStatement(const Token &opcode, std::vector<Instruction> &program)
{
    const OperationName *operation = nullptr;
    for (const OperationName &candidate : NV_OPERATIONS) {
        if (opcode.text == candidate.name)
            operation = &candidate;
    }
    if (operation == nullptr) {
        return Fail(diagnostic, AssembleResult::UNKNOWN_INSTRUCTION, opcode.line, opcode.column, "\"%.*s\" is not an NV_vertex_program instruction",
                    static_cast<int>(opcode.text.size()), opcode.text.data());
    }
    if (operation->nv11Only && syntax == Syntax::NV_1_0) {
        return Fail(diagnostic, AssembleResult::UNKNOWN_INSTRUCTION, opcode.line, opcode.column, "%s needs !!VP1.1", operation->name);
    }
    Instruction instruction;
    if (ParseOperands(*operation, opcode, instruction) != AssembleResult::SUCCESS)
        return diagnostic.result;
    if (Expect(';', "';'") != AssembleResult::SUCCESS)
        return diagnostic.result;
    program.push_back(instruction);
    return AssembleResult::SUCCESS;
}

// --- vs.1.1

// def cN, x, y, z, w
AssembleResult Parser::ParseDefinition(const Token &opcode, ConstantSymbols &symbols)
{
    SourceOperand target;
    Token name = reader.Next();
    if (name.kind != TokenKind::IDENTIFIER || ParseRegister(target, name) != AssembleResult::SUCCESS || target.file != RegisterFile::CONSTANT
        || target.relative) {
        return Fail(diagnostic, AssembleResult::INVALID_REGISTER, name.line, name.column, "def sets a constant register: def cN, x, y, z, w");
    }
    float value[4];
    for (float &component : value) {
        if (Expect(',', "','") != AssembleResult::SUCCESS)
            return diagnostic.result;
        bool negative = reader.Accept('-');
        Token number = reader.Next();
        if (number.kind != TokenKind::NUMBER || !ParseFloat(number.text, &component))
            return Unexpected(number, "a number");
        if (negative)
            component = -component;
    }
    return AddDefinedConstant(symbols, target.index, value, opcode.line, opcode.column, diagnostic);
}

AssembleResult Parser::ParseDirect3DLine(Token opcode, std::vector<Instruction> &program, ConstantSymbols &symbols)
{
    bool paired = false;
    if (opcode.kind == TokenKind::PUNCTUATION && opcode.text == "+") {
        paired = true;
        opcode = reader.Next();
    }
    if (opcode.kind != TokenKind::IDENTIFIER)
        return Unexpected(opcode, "an instruction");
    if (SameWord(opcode.text, "def"))
        return ParseDefinition(opcode, symbols);
    // Direct3D 9's declarations (dcl_position v0) say nothing the NV2A needs: the title binds the attributes.
    if (opcode.text.size() > 4 && SameWord(opcode.text.substr(0, 4), "dcl_")) {
        while (reader.Peek().kind != TokenKind::NEWLINE && reader.Peek().kind != TokenKind::END)
            reader.Next();
        return AssembleResult::SUCCESS;
    }
    const OperationName *operation = nullptr;
    for (const OperationName &candidate : DIRECT3D_OPERATIONS) {
        if (SameWord(opcode.text, candidate.name))
            operation = &candidate;
    }
    if (operation == nullptr) {
        return Fail(diagnostic, AssembleResult::UNKNOWN_INSTRUCTION, opcode.line, opcode.column, "\"%.*s\" is not a vs.1.1 instruction",
                    static_cast<int>(opcode.text.size()), opcode.text.data());
    }
    Instruction instruction;
    if (ParseOperands(*operation, opcode, instruction) != AssembleResult::SUCCESS)
        return diagnostic.result;
    Token end = reader.Peek();
    if (end.kind != TokenKind::NEWLINE && end.kind != TokenKind::END)
        return Unexpected(end, "the end of the line");
    instruction.pairWithPrevious = paired;
    if (paired && program.empty())
        return Fail(diagnostic, AssembleResult::PAIRING_IMPOSSIBLE, opcode.line, opcode.column, "'+' pairs with the instruction before: there is none");
    if (operation->operation != Operation::NOP)
        program.push_back(instruction);
    return AssembleResult::SUCCESS;
}

AssembleResult Parser::ParseProgram(std::vector<Instruction> &program, ConstantSymbols &symbols)
{
    for (;;) {
        Token token = reader.Next();
        if (token.kind == TokenKind::NEWLINE)
            continue;
        if (token.kind == TokenKind::END) {
            if (syntax != Syntax::DIRECT3D)
                return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, token.line, token.column, "the program has no END");
            break;
        }
        if (syntax != Syntax::DIRECT3D) {
            if (token.kind == TokenKind::IDENTIFIER && token.text == "END")
                break;
            if (token.kind == TokenKind::IDENTIFIER && token.text == "OPTION") {
                return Fail(diagnostic, AssembleResult::UNSUPPORTED, token.line, token.column,
                            "NV_position_invariant is not supported: compute oPos in the program");
            }
            if (token.kind != TokenKind::IDENTIFIER)
                return Unexpected(token, "an instruction");
            if (ParseNvStatement(token, program) != AssembleResult::SUCCESS)
                return diagnostic.result;
        } else if (ParseDirect3DLine(token, program, symbols) != AssembleResult::SUCCESS) {
            return diagnostic.result;
        }
    }
    return ReadConstantDirectives(reader.GetComments(), symbols, diagnostic);
}

}  // namespace

AssembleResult ParseNvVertexProgram(std::string_view text, size_t offset, std::vector<Instruction> &program, ConstantSymbols &symbols,
                                    Diagnostic &diagnostic)
{
    bool version11 = text.substr(offset, 7) == "!!VP1.1";
    Parser parser(text, offset + 7, version11 ? Syntax::NV_1_1 : Syntax::NV_1_0, diagnostic);
    return parser.ParseProgram(program, symbols);
}

AssembleResult ParseDirect3DVertexShader(std::string_view text, size_t offset, std::vector<Instruction> &program, ConstantSymbols &symbols,
                                         Diagnostic &diagnostic)
{
    // The version line: vs.1.0, vs.1.1, xvs.1.1 or vs_1_1.
    size_t end = offset;
    while (end < text.size() && text[end] != '\n' && text[end] != ';' && text[end] != ' ' && text[end] != '\t' && text[end] != '\r')
        end++;
    Parser parser(text, end, Syntax::DIRECT3D, diagnostic);
    return parser.ParseProgram(program, symbols);
}

}  // namespace xodk::graphics::shader
