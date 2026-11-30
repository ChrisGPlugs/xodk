// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The ARB_vertex_program front end (src/graphics/shader/shader_private.h): !!ARBvp1.0 text, as the ARB_vertex_program
// specification's grammar (section 2.14.2) and its instruction set (section 2.14.5) describe them, into the
// intermediate form on the NV2A's registers.
//
// The text's temporaries become virtual registers, which get the NV2A's twelve registers (r0-r11) at the end by their
// live ranges (from their first to their last use; an ARB program has no branches). The instructions the NV2A lacks are
// built from its own: SUB as ADD with a negated source, ABS as MAX(x, -x), FLR and FRC from EXP's fraction (y), EX2 and
// LG2 from EXP's and LOG's z (2^x and log2 x at the NV2A's precision, as NV_vertex_program's EXP and LOG give them), POW
// as 2^(y log2 x), XPD as a MUL and a MAD, SWZ as moves of the source and of a constant (0, 1, 0, 0). An instruction that
// reads two different parameters or attributes reads all but the first through a move into a temporary. Parameters
// (PARAM bindings, numbers, state, program.env and program.local) take constant registers from c0 on, the same binding
// once. OPTION ARB_position_invariant computes oPos as the fixed-function pipeline does: the position times its
// transform (viewport included, a parameter of its own), divided by w.

#include "graphics/shader/shader_private.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cstdlib>
#include <cstring>

namespace xodk::graphics::shader {

namespace {

// --- Limits (the values glGetProgramivARB reports, in src/engines/opengl/state/vertex_program.h)

constexpr uint32_t MAX_INSTRUCTIONS = 128;
constexpr uint32_t MAX_TEMPORARIES = 12;
constexpr uint32_t MAX_ADDRESS_REGISTERS = 1;
constexpr int TEXTURE_COORDINATE_SETS = 4;
constexpr int LIGHTS = 8;
constexpr int CLIP_PLANES = 6;
constexpr int PROGRAM_MATRICES = 8;
constexpr int ENVIRONMENT_PARAMETERS = 96;
constexpr int LOCAL_PARAMETERS = 96;
constexpr int GENERIC_ATTRIBUTES = 16;

// The text's temporaries, and the ones the lowering adds, are numbered from here until they get NV2A registers (r12
// keeps its number: it reads oPos).
constexpr int16_t FIRST_VIRTUAL_TEMPORARY = 100;

// The words ARB_vertex_program reserves (section 2.14.2): no name may be one.
constexpr const char *RESERVED_WORDS[] = {"ABS", "ADD", "ADDRESS", "ALIAS", "ARL", "ATTRIB", "DP3", "DP4", "DPH", "DST", "END", "EX2",
                                          "EXP", "FLR", "FRC", "LG2", "LIT", "LOG", "MAD", "MAX", "MIN", "MOV", "MUL", "OPTION",
                                          "OUTPUT", "PARAM", "POW", "RCP", "RSQ", "SGE", "SLT", "SUB", "SWZ", "TEMP", "XPD", "program",
                                          "result", "state", "vertex"};

// --- The instructions

enum class ArbOperation : uint8_t {
    ABS,
    ADD,
    ARL,
    DP3,
    DP4,
    DPH,
    DST,
    EX2,
    EXP,
    FLR,
    FRC,
    LG2,
    LIT,
    LOG,
    MAD,
    MAX,
    MIN,
    MOV,
    MUL,
    POW,
    RCP,
    RSQ,
    SGE,
    SLT,
    SUB,
    SWZ,
    XPD,
};

// What an instruction's operands are: a vector source, one or two scalar sources, two or three vector sources, SWZ's
// source and extended swizzle, ARL's address register and scalar source.
enum class Form : uint8_t {
    VECTOR,
    SCALAR,
    BINARY_SCALAR,
    BINARY,
    TERNARY,
    SWIZZLE,
    ADDRESS,
};

struct Opcode {
    const char *name;
    ArbOperation operation;
    Form form;
};

constexpr Opcode OPCODES[] = {
    {"ABS", ArbOperation::ABS, Form::VECTOR},  {"ADD", ArbOperation::ADD, Form::BINARY},  {"ARL", ArbOperation::ARL, Form::ADDRESS},
    {"DP3", ArbOperation::DP3, Form::BINARY},  {"DP4", ArbOperation::DP4, Form::BINARY},  {"DPH", ArbOperation::DPH, Form::BINARY},
    {"DST", ArbOperation::DST, Form::BINARY},  {"EX2", ArbOperation::EX2, Form::SCALAR},  {"EXP", ArbOperation::EXP, Form::SCALAR},
    {"FLR", ArbOperation::FLR, Form::VECTOR},  {"FRC", ArbOperation::FRC, Form::VECTOR},  {"LG2", ArbOperation::LG2, Form::SCALAR},
    {"LIT", ArbOperation::LIT, Form::VECTOR},  {"LOG", ArbOperation::LOG, Form::SCALAR},  {"MAD", ArbOperation::MAD, Form::TERNARY},
    {"MAX", ArbOperation::MAX, Form::BINARY},  {"MIN", ArbOperation::MIN, Form::BINARY},  {"MOV", ArbOperation::MOV, Form::VECTOR},
    {"MUL", ArbOperation::MUL, Form::BINARY},  {"POW", ArbOperation::POW, Form::BINARY_SCALAR}, {"RCP", ArbOperation::RCP, Form::SCALAR},
    {"RSQ", ArbOperation::RSQ, Form::SCALAR},  {"SGE", ArbOperation::SGE, Form::BINARY},  {"SLT", ArbOperation::SLT, Form::BINARY},
    {"SUB", ArbOperation::SUB, Form::BINARY},  {"SWZ", ArbOperation::SWZ, Form::SWIZZLE}, {"XPD", ArbOperation::XPD, Form::BINARY},
};

// The instructions that are one NV2A operation, and which.
bool NativeOperation(ArbOperation operation, Operation *native)
{
    switch (operation) {
    case ArbOperation::ADD:
        *native = Operation::ADD;
        return true;
    case ArbOperation::ARL:
        *native = Operation::ARL;
        return true;
    case ArbOperation::DP3:
        *native = Operation::DP3;
        return true;
    case ArbOperation::DP4:
        *native = Operation::DP4;
        return true;
    case ArbOperation::DPH:
        *native = Operation::DPH;
        return true;
    case ArbOperation::DST:
        *native = Operation::DST;
        return true;
    case ArbOperation::EXP:
        *native = Operation::EXP;
        return true;
    case ArbOperation::LIT:
        *native = Operation::LIT;
        return true;
    case ArbOperation::LOG:
        *native = Operation::LOG;
        return true;
    case ArbOperation::MAD:
        *native = Operation::MAD;
        return true;
    case ArbOperation::MAX:
        *native = Operation::MAX;
        return true;
    case ArbOperation::MIN:
        *native = Operation::MIN;
        return true;
    case ArbOperation::MOV:
        *native = Operation::MOV;
        return true;
    case ArbOperation::MUL:
        *native = Operation::MUL;
        return true;
    case ArbOperation::RCP:
        *native = Operation::RCP;
        return true;
    case ArbOperation::RSQ:
        *native = Operation::RSQ;
        return true;
    case ArbOperation::SGE:
        *native = Operation::SGE;
        return true;
    case ArbOperation::SLT:
        *native = Operation::SLT;
        return true;
    default:
        return false;
    }
}

// --- Operands

SourceOperand Swizzled(const SourceOperand &source, uint8_t x, uint8_t y, uint8_t z, uint8_t w)
{
    SourceOperand swizzled = source;
    const uint8_t lanes[4] = {x, y, z, w};
    for (int lane = 0; lane < 4; lane++)
        swizzled.swizzle[lane] = source.swizzle[lanes[lane]];
    return swizzled;
}

SourceOperand ReplicatedLane(const SourceOperand &source, uint8_t lane)
{
    return Swizzled(source, lane, lane, lane, lane);
}

SourceOperand Negated(const SourceOperand &source)
{
    SourceOperand negated = source;
    negated.negate = !negated.negate;
    return negated;
}

SourceOperand TemporarySource(int16_t temporary)
{
    SourceOperand source;
    source.file = RegisterFile::TEMPORARY;
    source.index = temporary;
    return source;
}

DestinationOperand TemporaryDestination(int16_t temporary, uint8_t mask)
{
    return DestinationOperand{RegisterFile::TEMPORARY, temporary, mask};
}

DestinationOperand Masked(const DestinationOperand &destination, uint8_t mask)
{
    return DestinationOperand{destination.file, destination.index, mask};
}

uint8_t LaneMask(int lane)
{
    return static_cast<uint8_t>(MASK_X >> lane);
}

bool SameRegister(const DestinationOperand &destination, const SourceOperand &source)
{
    return destination.file == RegisterFile::TEMPORARY && source.file == RegisterFile::TEMPORARY && destination.index == source.index;
}

bool SameParameter(const ProgramParameter &a, const ProgramParameter &b)
{
    if (a.source != b.source)
        return false;
    switch (a.source) {
    case ParameterSource::LITERAL:
        return std::memcmp(a.value, b.value, sizeof(a.value)) == 0;
    case ParameterSource::ENVIRONMENT:
    case ParameterSource::LOCAL:
        return a.index == b.index;
    case ParameterSource::STATE: {
        const StateBinding &x = a.state;
        const StateBinding &y = b.state;
        return x.item == y.item && x.index == y.index && x.back == y.back && x.property == y.property && x.matrix == y.matrix
               && x.modifier == y.modifier && x.row == y.row;
    }
    }
    return false;
}

// --- The parser

enum class NameKind : uint8_t {
    ATTRIBUTE,
    PARAMETER,
    TEMPORARY,
    ADDRESS,
    OUTPUT,
};

// A name the text declares: the attribute or output register, the (first) parameter's constant register, or the
// virtual temporary; count is a parameter array's size (0: one parameter).
struct Name {
    std::string_view text;
    NameKind kind;
    int16_t index;
    uint16_t count;
};

class Parser {
public:
    Parser(std::string_view text, size_t offset, ProgramParameters &parameters, Diagnostic &diagnostic)
        : text(text), parameters(parameters), diagnostic(diagnostic)
    {
        TextReader reader(text, offset + 10, CommentStyle::HASH);
        for (;;) {
            Token token = reader.Next();
            tokens.push_back(token);
            if (token.kind == TokenKind::END)
                break;
        }
    }

    AssembleResult ParseProgram();
    AssembleResult Finish(std::vector<Instruction> &program, ProgramInformation &information);

private:
    // Tokens
    const Token &Peek(size_t ahead = 0) const;
    Token Next();
    bool IsPunctuation(const Token &token, char punctuation) const;
    bool IsWord(const Token &token, std::string_view word) const;
    bool AcceptPunctuation(char punctuation);
    bool AcceptWord(std::string_view word);
    bool PeekSuffix(std::string_view word) const;
    AssembleResult Unexpected(const Token &token, const char *expected);
    AssembleResult Expect(char punctuation, const char *what);
    AssembleResult ExpectWord(std::string_view word);
    AssembleResult ParseIndex(int limit, const char *what, int *value);
    AssembleResult ParseNumber(bool signedNumber, float *value);
    AssembleResult ParseVector(float value[4]);

    // Names and parameters
    const Name *FindName(std::string_view name) const;
    AssembleResult DeclareName(const Token &token, NameKind kind, int16_t index, uint16_t count);
    AssembleResult AddParameter(const ProgramParameter &parameter, bool share, const Token &at, int16_t *registerNumber);
    AssembleResult AddLiteral(const float value[4], const Token &at, int16_t *registerNumber);

    // Bindings
    AssembleResult ParseAttributeBinding(const Token &at, int16_t *attribute);
    AssembleResult ParseResultBinding(int16_t *output);
    void ParseFace(bool *back);
    AssembleResult ParseStateBinding(bool multiple, StateBinding *binding, int *rows);
    AssembleResult ParseMatrixBinding(bool multiple, StateBinding *binding, int *rows);
    AssembleResult ParseProgramBinding(bool multiple, ParameterSource *source, int *first, int *count);
    AssembleResult ParseSingleParameter(bool declaration, int16_t *registerNumber, bool *scalarNumber);
    AssembleResult ParseParameterItems(const Token &at, int *count);

    // Statements
    AssembleResult ParseOption();
    AssembleResult ParseNamingStatement(const Token &keyword);
    AssembleResult ParseInstruction(const Token &opcode);
    AssembleResult ParseSource(bool scalar, SourceOperand &source);
    AssembleResult ParseSourceRegister(SourceOperand &source, bool *scalarNumber);
    AssembleResult ParseSwizzle(SourceOperand &source, bool scalar, bool scalarNumber, const Token &at);
    AssembleResult ParseDestination(DestinationOperand &destination);
    AssembleResult ParseMask(uint8_t *mask);
    AssembleResult ParseExtendedSwizzle(int8_t lanes[4], bool negate[4]);

    // Lowering into the intermediate form
    int16_t NewTemporary();
    void Emit(Operation operation, const DestinationOperand &destination, std::initializer_list<SourceOperand> sources, const Token &at);
    AssembleResult Lower(ArbOperation operation, const DestinationOperand &destination, const SourceOperand *sources, int sourceCount, const Token &at);
    AssembleResult LowerFloorOrFraction(bool floor, const DestinationOperand &destination, SourceOperand source, const Token &at);
    void LowerSwizzle(const DestinationOperand &destination, SourceOperand source, const int8_t lanes[4], const bool negate[4], const Token &at);
    AssembleResult AddPositionInvariance();
    AssembleResult Legalize(std::vector<Instruction> &legal);
    AssembleResult AllocateTemporaries(std::vector<Instruction> &program, uint16_t *registersUsed);

    std::string_view text;
    std::vector<Token> tokens;
    size_t position = 0;
    ProgramParameters &parameters;
    Diagnostic &diagnostic;
    std::vector<Name> names;
    std::vector<Instruction> body;
    int16_t nextTemporary = FIRST_VIRTUAL_TEMPORARY;
    uint32_t declaredTemporaries = 0;
    uint32_t declaredAddressRegisters = 0;
    uint32_t instructionCount = 0;
    // The attributes the text binds as conventional ones (vertex.position, ...) and as generic ones (vertex.attrib[n]),
    // a bit per NV2A attribute: a program may not bind both of one (they are the same attribute).
    uint16_t conventionalAttributes = 0;
    uint16_t genericAttributes = 0;
    bool positionInvariant = false;
    bool writesPosition = false;
    Token positionWrite;
};

// --- Tokens

const Token &Parser::Peek(size_t ahead) const
{
    size_t index = std::min(position + ahead, tokens.size() - 1);
    return tokens[index];
}

Token Parser::Next()
{
    Token token = Peek();
    if (position < tokens.size() - 1)
        position++;
    return token;
}

bool Parser::IsPunctuation(const Token &token, char punctuation) const
{
    return token.kind == TokenKind::PUNCTUATION && token.text[0] == punctuation;
}

// ARB_vertex_program's words are case-sensitive.
bool Parser::IsWord(const Token &token, std::string_view word) const
{
    return token.kind == TokenKind::IDENTIFIER && token.text == word;
}

bool Parser::AcceptPunctuation(char punctuation)
{
    if (!IsPunctuation(Peek(), punctuation))
        return false;
    Next();
    return true;
}

bool Parser::AcceptWord(std::string_view word)
{
    if (!IsWord(Peek(), word))
        return false;
    Next();
    return true;
}

// Whether ".word" comes next.
bool Parser::PeekSuffix(std::string_view word) const
{
    return IsPunctuation(Peek(), '.') && IsWord(Peek(1), word);
}

AssembleResult Parser::Unexpected(const Token &token, const char *expected)
{
    if (token.kind == TokenKind::END)
        return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, token.line, token.column, "the text ends where %s should be", expected);
    return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, token.line, token.column, "\"%.*s\" where %s should be", static_cast<int>(token.text.size()),
                token.text.data(), expected);
}

AssembleResult Parser::Expect(char punctuation, const char *what)
{
    if (AcceptPunctuation(punctuation))
        return AssembleResult::SUCCESS;
    return Unexpected(Peek(), what);
}

AssembleResult Parser::ExpectWord(std::string_view word)
{
    if (AcceptWord(word))
        return AssembleResult::SUCCESS;
    const Token &token = Peek();
    return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, token.line, token.column, "\"%.*s\" where \"%.*s\" should be", static_cast<int>(token.text.size()),
                token.text.data(), static_cast<int>(word.size()), word.data());
}

// "[" N "]" with N below limit.
AssembleResult Parser::ParseIndex(int limit, const char *what, int *value)
{
    if (Expect('[', "'['") != AssembleResult::SUCCESS)
        return diagnostic.result;
    Token number = Next();
    if (number.kind != TokenKind::NUMBER || !ParseInteger(number.text, value))
        return Unexpected(number, "a number");
    if (*value >= limit)
        return Fail(diagnostic, AssembleResult::INVALID_REGISTER, number.line, number.column, "there are %d %s (0 to %d)", limit, what, limit - 1);
    return Expect(']', "']'");
}

// A number as the grammar writes it ("1", "1.", ".5", "1.5e-3"), with a sign when signedNumber. The tokens split a
// number at its dot, so it is read from the text itself.
AssembleResult Parser::ParseNumber(bool signedNumber, float *value)
{
    bool negative = false;
    if (signedNumber) {
        if (AcceptPunctuation('-'))
            negative = true;
        else
            AcceptPunctuation('+');
    }
    const Token &first = Peek();
    bool startsNumber = first.kind == TokenKind::NUMBER || (IsPunctuation(first, '.') && Peek(1).kind == TokenKind::NUMBER);
    if (!startsNumber)
        return Unexpected(first, "a number");
    size_t start = static_cast<size_t>(first.text.data() - text.data());
    char buffer[64];
    size_t length = std::min(text.size() - start, sizeof(buffer) - 1);
    std::memcpy(buffer, text.data() + start, length);
    buffer[length] = '\0';
    // Only digits, a dot and an exponent: strtof would take "0x" and "inf" too.
    size_t accepted = 0;
    while (accepted < length && (std::isdigit(static_cast<unsigned char>(buffer[accepted])) || buffer[accepted] == '.'))
        accepted++;
    if (accepted < length && (buffer[accepted] == 'e' || buffer[accepted] == 'E')) {
        size_t exponent = accepted + 1;
        if (exponent < length && (buffer[exponent] == '+' || buffer[exponent] == '-'))
            exponent++;
        if (exponent < length && std::isdigit(static_cast<unsigned char>(buffer[exponent]))) {
            accepted = exponent;
            while (accepted < length && std::isdigit(static_cast<unsigned char>(buffer[accepted])))
                accepted++;
        }
    }
    // A dot that starts a swizzle ("2.0.x", "1..2") is not the number's.
    size_t dots = 0;
    for (size_t index = 0; index < accepted; index++) {
        if (buffer[index] != '.')
            continue;
        dots++;
        if (dots > 1 || (index + 1 < length && buffer[index + 1] == '.')) {
            accepted = index;
            break;
        }
    }
    buffer[accepted] = '\0';
    char *end = nullptr;
    *value = std::strtof(buffer, &end);
    if (end != buffer + accepted || accepted == 0)
        return Unexpected(first, "a number");
    const char *numberEnd = text.data() + start + accepted;
    while (Peek().kind != TokenKind::END && Peek().text.data() < numberEnd)
        Next();
    if (negative)
        *value = -*value;
    return AssembleResult::SUCCESS;
}

// "{" x [, y [, z [, w]]] "}": y and z default to 0, w to 1.
AssembleResult Parser::ParseVector(float value[4])
{
    value[0] = 0.0f;
    value[1] = 0.0f;
    value[2] = 0.0f;
    value[3] = 1.0f;
    if (Expect('{', "'{'") != AssembleResult::SUCCESS)
        return diagnostic.result;
    for (int component = 0; component < 4; component++) {
        if (ParseNumber(true, &value[component]) != AssembleResult::SUCCESS)
            return diagnostic.result;
        if (!AcceptPunctuation(','))
            break;
    }
    return Expect('}', "'}'");
}

// --- Names and parameters

const Name *Parser::FindName(std::string_view name) const
{
    for (const Name &candidate : names) {
        if (candidate.text == name)
            return &candidate;
    }
    return nullptr;
}

AssembleResult Parser::DeclareName(const Token &token, NameKind kind, int16_t index, uint16_t count)
{
    if (token.kind != TokenKind::IDENTIFIER)
        return Unexpected(token, "a name");
    for (const char *reserved : RESERVED_WORDS) {
        if (token.text == reserved) {
            return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, token.line, token.column, "\"%s\" is a reserved word, not a name", reserved);
        }
    }
    if (FindName(token.text) != nullptr) {
        return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, token.line, token.column, "\"%.*s\" is declared already", static_cast<int>(token.text.size()),
                    token.text.data());
    }
    names.push_back(Name{token.text, kind, index, count});
    return AssembleResult::SUCCESS;
}

// The next constant register for parameter, or (share) the one a parameter with the same binding has already.
AssembleResult Parser::AddParameter(const ProgramParameter &parameter, bool share, const Token &at, int16_t *registerNumber)
{
    if (share) {
        for (uint32_t index = 0; index < parameters.count; index++) {
            if (SameParameter(parameters.entries[index], parameter)) {
                *registerNumber = parameters.entries[index].registerNumber;
                return AssembleResult::SUCCESS;
            }
        }
    }
    if (parameters.count == MAX_PROGRAM_PARAMETERS) {
        return Fail(diagnostic, AssembleResult::TOO_MANY_CONSTANTS, at.line, at.column, "the program has more than %u parameters",
                    MAX_PROGRAM_PARAMETERS);
    }
    ProgramParameter &added = parameters.entries[parameters.count];
    added = parameter;
    added.registerNumber = static_cast<int16_t>(parameters.count);
    parameters.count++;
    *registerNumber = added.registerNumber;
    return AssembleResult::SUCCESS;
}

AssembleResult Parser::AddLiteral(const float value[4], const Token &at, int16_t *registerNumber)
{
    ProgramParameter literal;
    literal.source = ParameterSource::LITERAL;
    std::copy(value, value + 4, literal.value);
    return AddParameter(literal, true, at, registerNumber);
}

// --- Bindings

// After "vertex": .position, .weight[0], .normal, .color[.primary|.secondary], .fogcoord, .texcoord[n], .attrib[n].
AssembleResult Parser::ParseAttributeBinding(const Token &at, int16_t *attribute)
{
    if (Expect('.', "'.'") != AssembleResult::SUCCESS)
        return diagnostic.result;
    Token item = Next();
    bool generic = false;
    int index = 0;
    if (IsWord(item, "position")) {
        *attribute = 0;
    } else if (IsWord(item, "weight")) {
        if (IsPunctuation(Peek(), '[') && ParseIndex(1, "weights without ARB_vertex_blend", &index) != AssembleResult::SUCCESS)
            return diagnostic.result;
        *attribute = 1;
    } else if (IsWord(item, "normal")) {
        *attribute = 2;
    } else if (IsWord(item, "color")) {
        *attribute = 3;
        if (PeekSuffix("primary")) {
            Next();
            Next();
        } else if (PeekSuffix("secondary")) {
            Next();
            Next();
            *attribute = 4;
        }
    } else if (IsWord(item, "fogcoord")) {
        *attribute = 5;
    } else if (IsWord(item, "texcoord")) {
        if (IsPunctuation(Peek(), '[') && ParseIndex(TEXTURE_COORDINATE_SETS, "texture coordinate sets", &index) != AssembleResult::SUCCESS)
            return diagnostic.result;
        *attribute = GENERIC_ATTRIBUTE_REGISTERS[8 + index];
    } else if (IsWord(item, "attrib")) {
        if (ParseIndex(GENERIC_ATTRIBUTES, "generic attributes", &index) != AssembleResult::SUCCESS)
            return diagnostic.result;
        *attribute = GENERIC_ATTRIBUTE_REGISTERS[index];
        generic = true;
    } else if (IsWord(item, "matrixindex")) {
        return Fail(diagnostic, AssembleResult::UNSUPPORTED, item.line, item.column, "vertex.matrixindex needs ARB_matrix_palette, which the NV2A lacks");
    } else {
        return Unexpected(item, "a vertex attribute (position, weight, normal, color, fogcoord, texcoord, attrib)");
    }
    uint16_t bit = static_cast<uint16_t>(1u << *attribute);
    if (generic)
        genericAttributes |= bit;
    else
        conventionalAttributes |= bit;
    if ((genericAttributes & conventionalAttributes & bit) != 0) {
        return Fail(diagnostic, AssembleResult::INVALID_REGISTER, at.line, at.column,
                    "the program binds a generic attribute and the conventional one it is the same as");
    }
    return AssembleResult::SUCCESS;
}

// After "result": .position, .fogcoord, .pointsize, .texcoord[n], .color[.front|.back][.primary|.secondary].
AssembleResult Parser::ParseResultBinding(int16_t *output)
{
    if (Expect('.', "'.'") != AssembleResult::SUCCESS)
        return diagnostic.result;
    Token item = Next();
    int index = 0;
    if (IsWord(item, "position")) {
        *output = OUTPUT_POSITION;
        if (!writesPosition)
            positionWrite = item;
        writesPosition = true;
    } else if (IsWord(item, "fogcoord")) {
        *output = OUTPUT_FOG;
    } else if (IsWord(item, "pointsize")) {
        *output = OUTPUT_POINT_SIZE;
    } else if (IsWord(item, "texcoord")) {
        if (IsPunctuation(Peek(), '[') && ParseIndex(TEXTURE_COORDINATE_SETS, "texture coordinate sets", &index) != AssembleResult::SUCCESS)
            return diagnostic.result;
        *output = static_cast<int16_t>(OUTPUT_TEXTURE_0 + index);
    } else if (IsWord(item, "color")) {
        bool back = false;
        if (PeekSuffix("front")) {
            Next();
            Next();
        } else if (PeekSuffix("back")) {
            Next();
            Next();
            back = true;
        }
        bool secondary = false;
        if (PeekSuffix("primary")) {
            Next();
            Next();
        } else if (PeekSuffix("secondary")) {
            Next();
            Next();
            secondary = true;
        }
        if (back)
            *output = secondary ? OUTPUT_BACK_SPECULAR : OUTPUT_BACK_DIFFUSE;
        else
            *output = secondary ? OUTPUT_SPECULAR : OUTPUT_DIFFUSE;
    } else {
        return Unexpected(item, "a result (position, color, fogcoord, pointsize, texcoord)");
    }
    return AssembleResult::SUCCESS;
}

// [.front|.back]
void Parser::ParseFace(bool *back)
{
    *back = false;
    if (PeekSuffix("front")) {
        Next();
        Next();
    } else if (PeekSuffix("back")) {
        Next();
        Next();
        *back = true;
    }
}

// After "state.matrix": the matrix, its modifier and its rows (.row[a] in a single binding; .row[a..b] or all four
// rows in an array's).
AssembleResult Parser::ParseMatrixBinding(bool multiple, StateBinding *binding, int *rows)
{
    binding->item = StateItem::MATRIX_ROW;
    if (Expect('.', "'.'") != AssembleResult::SUCCESS)
        return diagnostic.result;
    Token name = Next();
    int index = 0;
    if (IsWord(name, "modelview")) {
        binding->matrix = StateMatrix::MODEL_VIEW;
        if (IsPunctuation(Peek(), '[') && ParseIndex(1, "model-view matrices without ARB_vertex_blend", &index) != AssembleResult::SUCCESS)
            return diagnostic.result;
    } else if (IsWord(name, "projection")) {
        binding->matrix = StateMatrix::PROJECTION;
    } else if (IsWord(name, "mvp")) {
        binding->matrix = StateMatrix::MODEL_VIEW_PROJECTION;
    } else if (IsWord(name, "texture")) {
        binding->matrix = StateMatrix::TEXTURE;
        if (IsPunctuation(Peek(), '[') && ParseIndex(TEXTURE_COORDINATE_SETS, "texture matrices", &index) != AssembleResult::SUCCESS)
            return diagnostic.result;
    } else if (IsWord(name, "program")) {
        binding->matrix = StateMatrix::PROGRAM;
        if (ParseIndex(PROGRAM_MATRICES, "program matrices", &index) != AssembleResult::SUCCESS)
            return diagnostic.result;
    } else if (IsWord(name, "palette")) {
        return Fail(diagnostic, AssembleResult::UNSUPPORTED, name.line, name.column, "state.matrix.palette needs ARB_matrix_palette, which the NV2A lacks");
    } else {
        return Unexpected(name, "a matrix (modelview, projection, mvp, texture, program)");
    }
    binding->index = static_cast<uint8_t>(index);
    if (PeekSuffix("inverse")) {
        binding->modifier = MatrixModifier::INVERSE;
    } else if (PeekSuffix("transpose")) {
        binding->modifier = MatrixModifier::TRANSPOSE;
    } else if (PeekSuffix("invtrans")) {
        binding->modifier = MatrixModifier::INVERSE_TRANSPOSE;
    }
    if (binding->modifier != MatrixModifier::NONE) {
        Next();
        Next();
    }
    if (!PeekSuffix("row")) {
        if (!multiple)
            return Unexpected(Peek(), "a matrix row (.row[n])");
        binding->row = 0;
        *rows = 4;
        return AssembleResult::SUCCESS;
    }
    Next();
    Next();
    if (Expect('[', "'['") != AssembleResult::SUCCESS)
        return diagnostic.result;
    Token first = Next();
    int firstRow = 0;
    if (first.kind != TokenKind::NUMBER || !ParseInteger(first.text, &firstRow) || firstRow > 3)
        return Fail(diagnostic, AssembleResult::INVALID_REGISTER, first.line, first.column, "a matrix has rows 0 to 3");
    int lastRow = firstRow;
    if (multiple && IsPunctuation(Peek(), '.') && IsPunctuation(Peek(1), '.')) {
        Next();
        Next();
        Token last = Next();
        if (last.kind != TokenKind::NUMBER || !ParseInteger(last.text, &lastRow) || lastRow > 3 || lastRow < firstRow)
            return Fail(diagnostic, AssembleResult::INVALID_REGISTER, last.line, last.column, "a row range is a..b with a <= b <= 3");
    }
    binding->row = static_cast<uint8_t>(firstRow);
    *rows = lastRow - firstRow + 1;
    return Expect(']', "']'");
}

// After "state": one item of table 2.17ff; rows is how many parameters the binding makes (matrix rows; 1 for others).
AssembleResult Parser::ParseStateBinding(bool multiple, StateBinding *binding, int *rows)
{
    *rows = 1;
    if (Expect('.', "'.'") != AssembleResult::SUCCESS)
        return diagnostic.result;
    Token item = Next();
    int index = 0;
    auto property = [this](std::initializer_list<std::pair<const char *, StateProperty>> choices, StateProperty *chosen, const char *expected) {
        if (Expect('.', "'.'") != AssembleResult::SUCCESS)
            return diagnostic.result;
        Token word = Next();
        for (const auto &[name, value] : choices) {
            if (IsWord(word, name)) {
                *chosen = value;
                return AssembleResult::SUCCESS;
            }
        }
        return Unexpected(word, expected);
    };
    if (IsWord(item, "material")) {
        binding->item = StateItem::MATERIAL;
        ParseFace(&binding->back);
        return property({{"ambient", StateProperty::AMBIENT},
                         {"diffuse", StateProperty::DIFFUSE},
                         {"specular", StateProperty::SPECULAR},
                         {"emission", StateProperty::EMISSION},
                         {"shininess", StateProperty::SHININESS}},
                        &binding->property, "a material property");
    }
    if (IsWord(item, "light")) {
        binding->item = StateItem::LIGHT;
        if (ParseIndex(LIGHTS, "lights", &index) != AssembleResult::SUCCESS)
            return diagnostic.result;
        binding->index = static_cast<uint8_t>(index);
        if (IsPunctuation(Peek(), '.') && IsWord(Peek(1), "spot")) {
            Next();
            Next();
            if (Expect('.', "'.'") != AssembleResult::SUCCESS || ExpectWord("direction") != AssembleResult::SUCCESS)
                return diagnostic.result;
            binding->property = StateProperty::SPOT_DIRECTION;
            return AssembleResult::SUCCESS;
        }
        return property({{"ambient", StateProperty::AMBIENT},
                         {"diffuse", StateProperty::DIFFUSE},
                         {"specular", StateProperty::SPECULAR},
                         {"position", StateProperty::POSITION},
                         {"attenuation", StateProperty::ATTENUATION},
                         {"half", StateProperty::HALF}},
                        &binding->property, "a light property");
    }
    if (IsWord(item, "lightmodel")) {
        if (PeekSuffix("ambient")) {
            Next();
            Next();
            binding->item = StateItem::LIGHT_MODEL_AMBIENT;
            return AssembleResult::SUCCESS;
        }
        binding->item = StateItem::LIGHT_MODEL_SCENE_COLOR;
        ParseFace(&binding->back);
        if (Expect('.', "'.'") != AssembleResult::SUCCESS)
            return diagnostic.result;
        return ExpectWord("scenecolor");
    }
    if (IsWord(item, "lightprod")) {
        binding->item = StateItem::LIGHT_PRODUCT;
        if (ParseIndex(LIGHTS, "lights", &index) != AssembleResult::SUCCESS)
            return diagnostic.result;
        binding->index = static_cast<uint8_t>(index);
        ParseFace(&binding->back);
        return property({{"ambient", StateProperty::AMBIENT}, {"diffuse", StateProperty::DIFFUSE}, {"specular", StateProperty::SPECULAR}},
                        &binding->property, "a light product (ambient, diffuse, specular)");
    }
    if (IsWord(item, "texgen")) {
        binding->item = StateItem::TEXTURE_GENERATION;
        if (IsPunctuation(Peek(), '[') && ParseIndex(TEXTURE_COORDINATE_SETS, "texture units", &index) != AssembleResult::SUCCESS)
            return diagnostic.result;
        binding->index = static_cast<uint8_t>(index);
        if (property({{"eye", StateProperty::EYE_PLANE}, {"object", StateProperty::OBJECT_PLANE}}, &binding->property, "eye or object")
            != AssembleResult::SUCCESS) {
            return diagnostic.result;
        }
        if (Expect('.', "'.'") != AssembleResult::SUCCESS)
            return diagnostic.result;
        Token coordinate = Next();
        constexpr const char *COORDINATES[] = {"s", "t", "r", "q"};
        for (uint8_t candidate = 0; candidate < 4; candidate++) {
            if (IsWord(coordinate, COORDINATES[candidate])) {
                binding->row = candidate;
                return AssembleResult::SUCCESS;
            }
        }
        return Unexpected(coordinate, "s, t, r or q");
    }
    if (IsWord(item, "fog")) {
        if (Expect('.', "'.'") != AssembleResult::SUCCESS)
            return diagnostic.result;
        Token which = Next();
        if (IsWord(which, "color"))
            binding->item = StateItem::FOG_COLOR;
        else if (IsWord(which, "params"))
            binding->item = StateItem::FOG_PARAMETERS;
        else
            return Unexpected(which, "color or params");
        return AssembleResult::SUCCESS;
    }
    if (IsWord(item, "clip")) {
        binding->item = StateItem::CLIP_PLANE;
        if (ParseIndex(CLIP_PLANES, "clip planes", &index) != AssembleResult::SUCCESS)
            return diagnostic.result;
        binding->index = static_cast<uint8_t>(index);
        if (Expect('.', "'.'") != AssembleResult::SUCCESS)
            return diagnostic.result;
        return ExpectWord("plane");
    }
    if (IsWord(item, "point")) {
        if (Expect('.', "'.'") != AssembleResult::SUCCESS)
            return diagnostic.result;
        Token which = Next();
        if (IsWord(which, "size"))
            binding->item = StateItem::POINT_SIZE;
        else if (IsWord(which, "attenuation"))
            binding->item = StateItem::POINT_ATTENUATION;
        else
            return Unexpected(which, "size or attenuation");
        return AssembleResult::SUCCESS;
    }
    if (IsWord(item, "matrix"))
        return ParseMatrixBinding(multiple, binding, rows);
    return Unexpected(item, "a state item (material, light, lightmodel, lightprod, texgen, fog, clip, point, matrix)");
}

// After "program": .env[a] or .local[a], and in an array's binding [a..b] (count parameters from first on).
AssembleResult Parser::ParseProgramBinding(bool multiple, ParameterSource *source, int *first, int *count)
{
    if (Expect('.', "'.'") != AssembleResult::SUCCESS)
        return diagnostic.result;
    Token kind = Next();
    int limit = 0;
    if (IsWord(kind, "env")) {
        *source = ParameterSource::ENVIRONMENT;
        limit = ENVIRONMENT_PARAMETERS;
    } else if (IsWord(kind, "local")) {
        *source = ParameterSource::LOCAL;
        limit = LOCAL_PARAMETERS;
    } else {
        return Unexpected(kind, "env or local");
    }
    if (Expect('[', "'['") != AssembleResult::SUCCESS)
        return diagnostic.result;
    Token number = Next();
    if (number.kind != TokenKind::NUMBER || !ParseInteger(number.text, first) || *first >= limit)
        return Fail(diagnostic, AssembleResult::INVALID_REGISTER, number.line, number.column, "program parameters are 0 to %d", limit - 1);
    int last = *first;
    if (multiple && IsPunctuation(Peek(), '.') && IsPunctuation(Peek(1), '.')) {
        Next();
        Next();
        Token end = Next();
        if (end.kind != TokenKind::NUMBER || !ParseInteger(end.text, &last) || last >= limit || last < *first)
            return Fail(diagnostic, AssembleResult::INVALID_REGISTER, end.line, end.column, "a range is a..b with a <= b < %d", limit);
    }
    *count = last - *first + 1;
    return Expect(']', "']'");
}

// One parameter written in place (an instruction's operand, or a single PARAM's binding): state, program.env/local, a
// vector or a scalar number (signed in a declaration). scalarNumber says it was a scalar number.
AssembleResult Parser::ParseSingleParameter(bool declaration, int16_t *registerNumber, bool *scalarNumber)
{
    const Token &at = Peek();
    *scalarNumber = false;
    if (AcceptWord("state")) {
        ProgramParameter parameter;
        parameter.source = ParameterSource::STATE;
        int rows = 1;
        if (ParseStateBinding(false, &parameter.state, &rows) != AssembleResult::SUCCESS)
            return diagnostic.result;
        return AddParameter(parameter, true, at, registerNumber);
    }
    if (AcceptWord("program")) {
        ProgramParameter parameter;
        int first = 0;
        int count = 0;
        if (ParseProgramBinding(false, &parameter.source, &first, &count) != AssembleResult::SUCCESS)
            return diagnostic.result;
        parameter.index = static_cast<uint16_t>(first);
        return AddParameter(parameter, true, at, registerNumber);
    }
    float value[4];
    if (IsPunctuation(at, '{')) {
        if (ParseVector(value) != AssembleResult::SUCCESS)
            return diagnostic.result;
        return AddLiteral(value, at, registerNumber);
    }
    if (ParseNumber(declaration, &value[0]) != AssembleResult::SUCCESS)
        return diagnostic.result;
    value[1] = value[0];
    value[2] = value[0];
    value[3] = value[0];
    *scalarNumber = true;
    return AddLiteral(value, at, registerNumber);
}

// "{" item, item, ... "}" of an array's PARAM: each a state binding (matrix rows: one parameter each), a program.env or
// .local range, or a number; *count parameters in consecutive registers.
AssembleResult Parser::ParseParameterItems(const Token &at, int *count)
{
    *count = 0;
    if (Expect('{', "'{'") != AssembleResult::SUCCESS)
        return diagnostic.result;
    for (;;) {
        const Token &item = Peek();
        int16_t registerNumber = 0;
        if (AcceptWord("state")) {
            ProgramParameter parameter;
            parameter.source = ParameterSource::STATE;
            int rows = 1;
            if (ParseStateBinding(true, &parameter.state, &rows) != AssembleResult::SUCCESS)
                return diagnostic.result;
            uint8_t firstRow = parameter.state.row;
            for (int row = 0; row < rows; row++) {
                parameter.state.row = static_cast<uint8_t>(firstRow + row);
                if (AddParameter(parameter, false, item, &registerNumber) != AssembleResult::SUCCESS)
                    return diagnostic.result;
            }
            *count += rows;
        } else if (AcceptWord("program")) {
            ProgramParameter parameter;
            int first = 0;
            int range = 0;
            if (ParseProgramBinding(true, &parameter.source, &first, &range) != AssembleResult::SUCCESS)
                return diagnostic.result;
            for (int index = 0; index < range; index++) {
                parameter.index = static_cast<uint16_t>(first + index);
                if (AddParameter(parameter, false, item, &registerNumber) != AssembleResult::SUCCESS)
                    return diagnostic.result;
            }
            *count += range;
        } else {
            ProgramParameter literal;
            literal.source = ParameterSource::LITERAL;
            if (IsPunctuation(item, '{')) {
                if (ParseVector(literal.value) != AssembleResult::SUCCESS)
                    return diagnostic.result;
            } else {
                if (ParseNumber(true, &literal.value[0]) != AssembleResult::SUCCESS)
                    return diagnostic.result;
                std::fill(literal.value + 1, literal.value + 4, literal.value[0]);
            }
            if (AddParameter(literal, false, item, &registerNumber) != AssembleResult::SUCCESS)
                return diagnostic.result;
            *count += 1;
        }
        if (!AcceptPunctuation(','))
            break;
    }
    if (*count == 0)
        return Unexpected(at, "parameters");
    return Expect('}', "'}'");
}

// --- Statements

// OPTION ARB_position_invariant; (the only option ARB_vertex_program has)
AssembleResult Parser::ParseOption()
{
    Token option = Next();
    if (!IsWord(option, "ARB_position_invariant"))
        return Fail(diagnostic, AssembleResult::UNSUPPORTED, option.line, option.column, "the only option is ARB_position_invariant");
    positionInvariant = true;
    return Expect(';', "';'");
}

// ATTRIB, PARAM, TEMP, ADDRESS, OUTPUT and ALIAS statements.
AssembleResult Parser::ParseNamingStatement(const Token &keyword)
{
    if (IsWord(keyword, "TEMP") || IsWord(keyword, "ADDRESS")) {
        bool temporary = IsWord(keyword, "TEMP");
        do {
            Token name = Next();
            uint32_t &declared = temporary ? declaredTemporaries : declaredAddressRegisters;
            uint32_t limit = temporary ? MAX_TEMPORARIES : MAX_ADDRESS_REGISTERS;
            if (declared == limit) {
                return Fail(diagnostic, AssembleResult::NO_FREE_TEMPORARY, name.line, name.column, "a program has at most %u %s", limit,
                            temporary ? "temporaries" : "address register");
            }
            declared++;
            int16_t index = temporary ? NewTemporary() : 0;
            if (DeclareName(name, temporary ? NameKind::TEMPORARY : NameKind::ADDRESS, index, 0) != AssembleResult::SUCCESS)
                return diagnostic.result;
        } while (AcceptPunctuation(','));
        return Expect(';', "';'");
    }
    Token name = Next();
    if (IsWord(keyword, "PARAM")) {
        if (AcceptPunctuation('[')) {
            int size = -1;
            if (Peek().kind == TokenKind::NUMBER) {
                Token number = Next();
                if (!ParseInteger(number.text, &size) || size == 0)
                    return Unexpected(number, "an array size");
            }
            if (Expect(']', "']'") != AssembleResult::SUCCESS || Expect('=', "'='") != AssembleResult::SUCCESS)
                return diagnostic.result;
            auto first = static_cast<int16_t>(parameters.count);
            int count = 0;
            if (ParseParameterItems(name, &count) != AssembleResult::SUCCESS)
                return diagnostic.result;
            if (size >= 0 && size != count) {
                return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, name.line, name.column, "the array has %d parameters, not the %d it declares", count,
                            size);
            }
            if (DeclareName(name, NameKind::PARAMETER, first, static_cast<uint16_t>(count)) != AssembleResult::SUCCESS)
                return diagnostic.result;
            return Expect(';', "';'");
        }
        if (Expect('=', "'='") != AssembleResult::SUCCESS)
            return diagnostic.result;
        int16_t registerNumber = 0;
        bool scalarNumber = false;
        if (ParseSingleParameter(true, &registerNumber, &scalarNumber) != AssembleResult::SUCCESS)
            return diagnostic.result;
        if (DeclareName(name, NameKind::PARAMETER, registerNumber, 0) != AssembleResult::SUCCESS)
            return diagnostic.result;
        return Expect(';', "';'");
    }
    if (Expect('=', "'='") != AssembleResult::SUCCESS)
        return diagnostic.result;
    if (IsWord(keyword, "ATTRIB")) {
        Token at = Peek();
        int16_t attribute = 0;
        if (ExpectWord("vertex") != AssembleResult::SUCCESS || ParseAttributeBinding(at, &attribute) != AssembleResult::SUCCESS)
            return diagnostic.result;
        if (DeclareName(name, NameKind::ATTRIBUTE, attribute, 0) != AssembleResult::SUCCESS)
            return diagnostic.result;
    } else if (IsWord(keyword, "OUTPUT")) {
        int16_t output = 0;
        if (ExpectWord("result") != AssembleResult::SUCCESS || ParseResultBinding(&output) != AssembleResult::SUCCESS)
            return diagnostic.result;
        if (DeclareName(name, NameKind::OUTPUT, output, 0) != AssembleResult::SUCCESS)
            return diagnostic.result;
    } else {
        Token target = Next();
        const Name *aliased = FindName(target.text);
        if (target.kind != TokenKind::IDENTIFIER || aliased == nullptr)
            return Unexpected(target, "a declared name");
        Name copy = *aliased;
        if (DeclareName(name, copy.kind, copy.index, copy.count) != AssembleResult::SUCCESS)
            return diagnostic.result;
    }
    return Expect(';', "';'");
}

// The register of a source, before its swizzle.
AssembleResult Parser::ParseSourceRegister(SourceOperand &source, bool *scalarNumber)
{
    *scalarNumber = false;
    Token at = Peek();
    if (at.kind == TokenKind::NUMBER || IsPunctuation(at, '.') || IsPunctuation(at, '{') || IsWord(at, "state") || IsWord(at, "program")) {
        source.file = RegisterFile::CONSTANT;
        return ParseSingleParameter(false, &source.index, scalarNumber);
    }
    if (IsWord(at, "vertex")) {
        Next();
        source.file = RegisterFile::ATTRIBUTE;
        return ParseAttributeBinding(at, &source.index);
    }
    if (IsWord(at, "result"))
        return Fail(diagnostic, AssembleResult::INVALID_REGISTER, at.line, at.column, "a program cannot read its results");
    Token name = Next();
    if (name.kind != TokenKind::IDENTIFIER)
        return Unexpected(name, "a source register");
    const Name *declared = FindName(name.text);
    if (declared == nullptr) {
        return Fail(diagnostic, AssembleResult::INVALID_REGISTER, name.line, name.column, "\"%.*s\" is not declared", static_cast<int>(name.text.size()),
                    name.text.data());
    }
    switch (declared->kind) {
    case NameKind::ATTRIBUTE:
        source.file = RegisterFile::ATTRIBUTE;
        source.index = declared->index;
        return AssembleResult::SUCCESS;
    case NameKind::TEMPORARY:
        source.file = RegisterFile::TEMPORARY;
        source.index = declared->index;
        return AssembleResult::SUCCESS;
    case NameKind::PARAMETER:
        break;
    default:
        return Fail(diagnostic, AssembleResult::INVALID_REGISTER, name.line, name.column, "\"%.*s\" cannot be read", static_cast<int>(name.text.size()),
                    name.text.data());
    }
    source.file = RegisterFile::CONSTANT;
    source.index = declared->index;
    if (declared->count == 0)
        return AssembleResult::SUCCESS;
    // An array: name[N] or name[A0.x +- N].
    if (Expect('[', "'[' (the parameter is an array)") != AssembleResult::SUCCESS)
        return diagnostic.result;
    Token element = Next();
    int offset = 0;
    if (element.kind == TokenKind::NUMBER) {
        if (!ParseInteger(element.text, &offset) || offset >= declared->count) {
            return Fail(diagnostic, AssembleResult::INVALID_REGISTER, element.line, element.column, "the array has elements 0 to %d", declared->count - 1);
        }
    } else {
        const Name *address = element.kind == TokenKind::IDENTIFIER ? FindName(element.text) : nullptr;
        if (address == nullptr || address->kind != NameKind::ADDRESS)
            return Unexpected(element, "an element number or the address register");
        if (Expect('.', "'.x'") != AssembleResult::SUCCESS || ExpectWord("x") != AssembleResult::SUCCESS)
            return diagnostic.result;
        source.relative = true;
        bool minus = IsPunctuation(Peek(), '-');
        if (minus || IsPunctuation(Peek(), '+')) {
            Next();
            Token number = Next();
            if (number.kind != TokenKind::NUMBER || !ParseInteger(number.text, &offset) || offset > (minus ? 64 : 63))
                return Fail(diagnostic, AssembleResult::INVALID_REGISTER, number.line, number.column, "a relative offset is -64 to 63");
            if (minus)
                offset = -offset;
        }
    }
    source.index = static_cast<int16_t>(declared->index + offset);
    return Expect(']', "']'");
}

// ".x" (one component, replicated) or ".xyzw"; scalar sources take one component (a scalar number needs none).
AssembleResult Parser::ParseSwizzle(SourceOperand &source, bool scalar, bool scalarNumber, const Token &at)
{
    if (!(IsPunctuation(Peek(), '.') && Peek(1).kind == TokenKind::IDENTIFIER)) {
        if (scalar && !scalarNumber) {
            return Fail(diagnostic, AssembleResult::INVALID_SWIZZLE, at.line, at.column,
                        "this instruction reads one component: write it (.x, .y, .z or .w)");
        }
        // A scalar number is the same in every component: its x.
        if (scalar)
            source = ReplicatedLane(source, 0);
        return AssembleResult::SUCCESS;
    }
    Next();
    Token letters = Next();
    if (letters.text.size() != 1 && (letters.text.size() != 4 || scalar)) {
        return Fail(diagnostic, AssembleResult::INVALID_SWIZZLE, letters.line, letters.column,
                    scalar ? "a scalar source takes one component" : "a swizzle is one or four of x, y, z and w");
    }
    uint8_t lanes[4];
    for (size_t index = 0; index < 4; index++) {
        char letter = letters.text[std::min(index, letters.text.size() - 1)];
        const char *found = std::strchr("xyzw", letter);
        if (found == nullptr || letter == '\0')
            return Fail(diagnostic, AssembleResult::INVALID_SWIZZLE, letters.line, letters.column, "a swizzle is one or four of x, y, z and w");
        lanes[index] = static_cast<uint8_t>(found - "xyzw");
    }
    source = Swizzled(source, lanes[0], lanes[1], lanes[2], lanes[3]);
    return AssembleResult::SUCCESS;
}

AssembleResult Parser::ParseSource(bool scalar, SourceOperand &source)
{
    bool negate = false;
    if (AcceptPunctuation('-'))
        negate = true;
    else
        AcceptPunctuation('+');
    Token at = Peek();
    bool scalarNumber = false;
    if (ParseSourceRegister(source, &scalarNumber) != AssembleResult::SUCCESS)
        return diagnostic.result;
    if (ParseSwizzle(source, scalar, scalarNumber, at) != AssembleResult::SUCCESS)
        return diagnostic.result;
    source.negate = negate;
    return AssembleResult::SUCCESS;
}

AssembleResult Parser::ParseMask(uint8_t *mask)
{
    *mask = MASK_XYZW;
    if (!(IsPunctuation(Peek(), '.') && Peek(1).kind == TokenKind::IDENTIFIER))
        return AssembleResult::SUCCESS;
    Next();
    Token letters = Next();
    *mask = 0;
    int previous = -1;
    for (char letter : letters.text) {
        const char *found = std::strchr("xyzw", letter);
        int lane = found != nullptr ? static_cast<int>(found - "xyzw") : -1;
        if (lane <= previous || letters.text.size() > 4)
            return Fail(diagnostic, AssembleResult::INVALID_SWIZZLE, letters.line, letters.column, "a write mask is x, y, z and w in that order");
        previous = lane;
        *mask = static_cast<uint8_t>(*mask | LaneMask(lane));
    }
    return AssembleResult::SUCCESS;
}

AssembleResult Parser::ParseDestination(DestinationOperand &destination)
{
    Token name = Peek();
    if (AcceptWord("result")) {
        destination.file = RegisterFile::OUTPUT;
        if (ParseResultBinding(&destination.index) != AssembleResult::SUCCESS)
            return diagnostic.result;
        return ParseMask(&destination.mask);
    }
    Next();
    const Name *declared = name.kind == TokenKind::IDENTIFIER ? FindName(name.text) : nullptr;
    if (declared == nullptr || (declared->kind != NameKind::TEMPORARY && declared->kind != NameKind::OUTPUT)) {
        return Fail(diagnostic, AssembleResult::INVALID_REGISTER, name.line, name.column, "\"%.*s\" is not a temporary or a result",
                    static_cast<int>(name.text.size()), name.text.data());
    }
    destination.file = declared->kind == NameKind::TEMPORARY ? RegisterFile::TEMPORARY : RegisterFile::OUTPUT;
    destination.index = declared->index;
    if (destination.file == RegisterFile::OUTPUT && destination.index == OUTPUT_POSITION) {
        if (!writesPosition)
            positionWrite = name;
        writesPosition = true;
    }
    return ParseMask(&destination.mask);
}

// SWZ's four components: each [-]0, [-]1, or [-]x, y, z, w (lanes: -1 for 0, -2 for 1, else the component).
AssembleResult Parser::ParseExtendedSwizzle(int8_t lanes[4], bool negate[4])
{
    for (int lane = 0; lane < 4; lane++) {
        if (lane > 0 && Expect(',', "','") != AssembleResult::SUCCESS)
            return diagnostic.result;
        negate[lane] = false;
        if (AcceptPunctuation('-'))
            negate[lane] = true;
        else
            AcceptPunctuation('+');
        Token component = Next();
        if (component.text == "0" && component.kind == TokenKind::NUMBER) {
            lanes[lane] = -1;
        } else if (component.text == "1" && component.kind == TokenKind::NUMBER) {
            lanes[lane] = -2;
        } else if (component.kind == TokenKind::IDENTIFIER && component.text.size() == 1 && std::strchr("xyzw", component.text[0]) != nullptr) {
            lanes[lane] = static_cast<int8_t>(std::strchr("xyzw", component.text[0]) - "xyzw");
        } else {
            return Unexpected(component, "0, 1, x, y, z or w");
        }
    }
    return AssembleResult::SUCCESS;
}

AssembleResult Parser::ParseInstruction(const Token &opcode)
{
    const Opcode *found = nullptr;
    for (const Opcode &candidate : OPCODES) {
        if (IsWord(opcode, candidate.name))
            found = &candidate;
    }
    if (found == nullptr) {
        return Fail(diagnostic, AssembleResult::UNKNOWN_INSTRUCTION, opcode.line, opcode.column, "\"%.*s\" is not an ARB_vertex_program instruction",
                    static_cast<int>(opcode.text.size()), opcode.text.data());
    }
    instructionCount++;
    if (instructionCount > MAX_INSTRUCTIONS) {
        return Fail(diagnostic, AssembleResult::TOO_MANY_INSTRUCTIONS, opcode.line, opcode.column, "a program has at most %u instructions",
                    MAX_INSTRUCTIONS);
    }
    DestinationOperand destination;
    SourceOperand sources[3];
    if (found->form == Form::ADDRESS) {
        Token name = Next();
        const Name *address = name.kind == TokenKind::IDENTIFIER ? FindName(name.text) : nullptr;
        if (address == nullptr || address->kind != NameKind::ADDRESS)
            return Unexpected(name, "the address register");
        if (Expect('.', "'.x'") != AssembleResult::SUCCESS || ExpectWord("x") != AssembleResult::SUCCESS)
            return diagnostic.result;
        destination = DestinationOperand{RegisterFile::ADDRESS, 0, MASK_X};
    } else if (ParseDestination(destination) != AssembleResult::SUCCESS) {
        return diagnostic.result;
    }
    if (Expect(',', "','") != AssembleResult::SUCCESS)
        return diagnostic.result;
    if (found->form == Form::SWIZZLE) {
        bool scalarNumber = false;
        if (ParseSourceRegister(sources[0], &scalarNumber) != AssembleResult::SUCCESS || Expect(',', "','") != AssembleResult::SUCCESS)
            return diagnostic.result;
        int8_t lanes[4];
        bool negate[4];
        if (ParseExtendedSwizzle(lanes, negate) != AssembleResult::SUCCESS)
            return diagnostic.result;
        LowerSwizzle(destination, sources[0], lanes, negate, opcode);
        return Expect(';', "';'");
    }
    int sourceCount = 1;
    bool scalar = false;
    switch (found->form) {
    case Form::SCALAR:
    case Form::ADDRESS:
        scalar = true;
        break;
    case Form::BINARY_SCALAR:
        scalar = true;
        sourceCount = 2;
        break;
    case Form::BINARY:
        sourceCount = 2;
        break;
    case Form::TERNARY:
        sourceCount = 3;
        break;
    default:
        break;
    }
    for (int index = 0; index < sourceCount; index++) {
        if (index > 0 && Expect(',', "','") != AssembleResult::SUCCESS)
            return diagnostic.result;
        if (ParseSource(scalar, sources[index]) != AssembleResult::SUCCESS)
            return diagnostic.result;
    }
    if (Expect(';', "';'") != AssembleResult::SUCCESS)
        return diagnostic.result;
    return Lower(found->operation, destination, sources, sourceCount, opcode);
}

AssembleResult Parser::ParseProgram()
{
    while (IsWord(Peek(), "OPTION")) {
        Next();
        if (ParseOption() != AssembleResult::SUCCESS)
            return diagnostic.result;
    }
    for (;;) {
        Token token = Next();
        if (token.kind == TokenKind::END)
            return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, token.line, token.column, "the program has no END");
        if (IsWord(token, "END"))
            break;
        if (token.kind != TokenKind::IDENTIFIER)
            return Unexpected(token, "an instruction or a declaration");
        bool naming = IsWord(token, "ATTRIB") || IsWord(token, "PARAM") || IsWord(token, "TEMP") || IsWord(token, "ADDRESS") || IsWord(token, "OUTPUT")
                      || IsWord(token, "ALIAS");
        AssembleResult result = naming ? ParseNamingStatement(token) : ParseInstruction(token);
        if (result != AssembleResult::SUCCESS)
            return result;
    }
    if (positionInvariant && writesPosition) {
        return Fail(diagnostic, AssembleResult::INVALID_REGISTER, positionWrite.line, positionWrite.column,
                    "a position-invariant program does not write result.position");
    }
    if (!positionInvariant && !writesPosition)
        return Fail(diagnostic, AssembleResult::POSITION_NOT_WRITTEN, 0, 0, "the program never writes result.position");
    return AssembleResult::SUCCESS;
}

// --- Lowering

int16_t Parser::NewTemporary()
{
    return nextTemporary++;
}

void Parser::Emit(Operation operation, const DestinationOperand &destination, std::initializer_list<SourceOperand> sources, const Token &at)
{
    Instruction instruction;
    instruction.operation = operation;
    instruction.destination = destination;
    instruction.sourceCount = static_cast<uint8_t>(sources.size());
    uint32_t index = 0;
    for (const SourceOperand &source : sources)
        instruction.sources[index++] = source;
    instruction.line = at.line;
    instruction.column = at.column;
    body.push_back(instruction);
}

// FLR and FRC, one component at a time: EXP's y is the fraction of its scalar; FLR subtracts it from the component. A
// destination that is the source is read through a copy, as the components are written one by one.
AssembleResult Parser::LowerFloorOrFraction(bool floor, const DestinationOperand &destination, SourceOperand source, const Token &at)
{
    if (SameRegister(destination, source)) {
        int16_t copy = NewTemporary();
        Emit(Operation::MOV, TemporaryDestination(copy, MASK_XYZW), {source}, at);
        source = TemporarySource(copy);
    }
    int16_t fraction = NewTemporary();
    for (int lane = 0; lane < 4; lane++) {
        uint8_t mask = LaneMask(lane);
        if ((destination.mask & mask) == 0)
            continue;
        SourceOperand component = ReplicatedLane(source, static_cast<uint8_t>(lane));
        if (!floor && lane == 1) {
            Emit(Operation::EXP, Masked(destination, MASK_Y), {component}, at);
            continue;
        }
        Emit(Operation::EXP, TemporaryDestination(fraction, MASK_Y), {component}, at);
        SourceOperand fractionY = ReplicatedLane(TemporarySource(fraction), 1);
        if (floor)
            Emit(Operation::ADD, Masked(destination, mask), {component, Negated(fractionY)}, at);
        else
            Emit(Operation::MOV, Masked(destination, mask), {fractionY}, at);
    }
    return AssembleResult::SUCCESS;
}

// SWZ: the components that read the source with a plus sign in one move, those with a minus in another, and 0 and 1
// from the constant (0, 1, 0, 0) the same way.
void Parser::LowerSwizzle(const DestinationOperand &destination, SourceOperand source, const int8_t lanes[4], const bool negate[4], const Token &at)
{
    bool readsPlus = false;
    bool readsMinus = false;
    for (int lane = 0; lane < 4; lane++) {
        if ((destination.mask & LaneMask(lane)) == 0 || lanes[lane] < 0)
            continue;
        if (negate[lane])
            readsMinus = true;
        else
            readsPlus = true;
    }
    if (readsPlus && readsMinus && SameRegister(destination, source)) {
        int16_t copy = NewTemporary();
        Emit(Operation::MOV, TemporaryDestination(copy, MASK_XYZW), {source}, at);
        source = TemporarySource(copy);
    }
    int16_t constant = -1;
    for (int group = 0; group < 4; group++) {
        bool fromSource = group < 2;
        bool minus = group % 2 == 1;
        uint8_t mask = 0;
        uint8_t swizzle[4] = {0, 0, 0, 0};
        for (int lane = 0; lane < 4; lane++) {
            if ((destination.mask & LaneMask(lane)) == 0 || negate[lane] != minus || (lanes[lane] >= 0) != fromSource)
                continue;
            mask = static_cast<uint8_t>(mask | LaneMask(lane));
            // The constant's x is 0 and its y is 1.
            swizzle[lane] = static_cast<uint8_t>(fromSource ? lanes[lane] : (lanes[lane] == -1 ? 0 : 1));
        }
        if (mask == 0)
            continue;
        SourceOperand read = source;
        if (!fromSource) {
            if (constant < 0) {
                const float value[4] = {0.0f, 1.0f, 0.0f, 0.0f};
                static_cast<void>(AddLiteral(value, at, &constant));
            }
            read = SourceOperand{};
            read.file = RegisterFile::CONSTANT;
            read.index = constant;
        }
        SourceOperand moved = Swizzled(read, swizzle[0], swizzle[1], swizzle[2], swizzle[3]);
        moved.negate = minus;
        Emit(Operation::MOV, Masked(destination, mask), {moved}, at);
    }
}

AssembleResult Parser::Lower(ArbOperation operation, const DestinationOperand &destination, const SourceOperand *sources, int sourceCount, const Token &at)
{
    Operation native = Operation::NOP;
    if (NativeOperation(operation, &native)) {
        if (sourceCount == 1)
            Emit(native, destination, {sources[0]}, at);
        else if (sourceCount == 2)
            Emit(native, destination, {sources[0], sources[1]}, at);
        else
            Emit(native, destination, {sources[0], sources[1], sources[2]}, at);
        return AssembleResult::SUCCESS;
    }
    switch (operation) {
    case ArbOperation::SUB:
        Emit(Operation::ADD, destination, {sources[0], Negated(sources[1])}, at);
        return AssembleResult::SUCCESS;
    case ArbOperation::ABS:
        Emit(Operation::MAX, destination, {sources[0], Negated(sources[0])}, at);
        return AssembleResult::SUCCESS;
    case ArbOperation::FLR:
        return LowerFloorOrFraction(true, destination, sources[0], at);
    case ArbOperation::FRC:
        return LowerFloorOrFraction(false, destination, sources[0], at);
    case ArbOperation::EX2:
    case ArbOperation::LG2: {
        int16_t result = NewTemporary();
        Emit(operation == ArbOperation::EX2 ? Operation::EXP : Operation::LOG, TemporaryDestination(result, MASK_Z), {sources[0]}, at);
        Emit(Operation::MOV, destination, {ReplicatedLane(TemporarySource(result), 2)}, at);
        return AssembleResult::SUCCESS;
    }
    case ArbOperation::POW: {
        // x^y = 2^(y log2 x).
        int16_t result = NewTemporary();
        SourceOperand resultZ = ReplicatedLane(TemporarySource(result), 2);
        Emit(Operation::LOG, TemporaryDestination(result, MASK_Z), {sources[0]}, at);
        Emit(Operation::MUL, TemporaryDestination(result, MASK_Z), {resultZ, sources[1]}, at);
        Emit(Operation::EXP, TemporaryDestination(result, MASK_Z), {resultZ}, at);
        Emit(Operation::MOV, destination, {resultZ}, at);
        return AssembleResult::SUCCESS;
    }
    case ArbOperation::XPD: {
        // a x b = a.yzx * b.zxy - a.zxy * b.yzx; w is not written (the specification leaves it undefined).
        uint8_t mask = destination.mask & (MASK_X | MASK_Y | MASK_Z);
        if (mask == 0)
            return AssembleResult::SUCCESS;
        int16_t product = NewTemporary();
        Emit(Operation::MUL, TemporaryDestination(product, MASK_X | MASK_Y | MASK_Z), {Swizzled(sources[0], 2, 0, 1, 3), Swizzled(sources[1], 1, 2, 0, 3)},
             at);
        Emit(Operation::MAD, Masked(destination, mask),
             {Swizzled(sources[0], 1, 2, 0, 3), Swizzled(sources[1], 2, 0, 1, 3), Negated(TemporarySource(product))}, at);
        return AssembleResult::SUCCESS;
    }
    default:
        return Fail(diagnostic, AssembleResult::UNKNOWN_INSTRUCTION, at.line, at.column, "the instruction has no NV2A form");
    }
}

// OPTION ARB_position_invariant: before the program, oPos = the position times the fixed-function pipeline's transform
// (a parameter of four rows, viewport included), then divided by w as the fixed-function pipeline divides it.
AssembleResult Parser::AddPositionInvariance()
{
    Token at = tokens.front();
    std::vector<Instruction> program;
    program.swap(body);
    SourceOperand position;
    position.file = RegisterFile::ATTRIBUTE;
    position.index = 0;
    conventionalAttributes |= 1;
    if ((genericAttributes & 1) != 0) {
        return Fail(diagnostic, AssembleResult::INVALID_REGISTER, at.line, at.column,
                    "a position-invariant program reads the position: it cannot bind vertex.attrib[0]");
    }
    for (uint8_t row = 0; row < 4; row++) {
        ProgramParameter parameter;
        parameter.source = ParameterSource::STATE;
        parameter.state.item = StateItem::POSITION_ROW;
        parameter.state.row = row;
        SourceOperand transform;
        transform.file = RegisterFile::CONSTANT;
        if (AddParameter(parameter, true, at, &transform.index) != AssembleResult::SUCCESS)
            return diagnostic.result;
        Emit(Operation::DP4, DestinationOperand{RegisterFile::OUTPUT, OUTPUT_POSITION, LaneMask(row)}, {position, transform}, at);
    }
    int16_t reciprocal = NewTemporary();
    SourceOperand screen;
    screen.file = RegisterFile::TEMPORARY;
    screen.index = POSITION_TEMPORARY;
    Emit(Operation::RCC, TemporaryDestination(reciprocal, MASK_X), {ReplicatedLane(screen, 3)}, at);
    Emit(Operation::MUL, DestinationOperand{RegisterFile::OUTPUT, OUTPUT_POSITION, MASK_X | MASK_Y | MASK_Z},
         {screen, ReplicatedLane(TemporarySource(reciprocal), 0)}, at);
    body.insert(body.end(), program.begin(), program.end());
    return AssembleResult::SUCCESS;
}

// The NV2A reads one constant and one attribute per instruction: the others go through moves into temporaries first.
AssembleResult Parser::Legalize(std::vector<Instruction> &legal)
{
    legal.reserve(body.size() * 2);
    for (Instruction instruction : body) {
        for (RegisterFile file : {RegisterFile::CONSTANT, RegisterFile::ATTRIBUTE}) {
            const SourceOperand *first = nullptr;
            for (uint32_t index = 0; index < instruction.sourceCount; index++) {
                SourceOperand &source = instruction.sources[index];
                if (source.file != file)
                    continue;
                if (first == nullptr) {
                    first = &source;
                    continue;
                }
                if (source.index == first->index && source.relative == first->relative)
                    continue;
                int16_t copy = NewTemporary();
                SourceOperand whole = source;
                whole.negate = false;
                for (uint8_t lane = 0; lane < 4; lane++)
                    whole.swizzle[lane] = lane;
                Instruction move;
                move.operation = Operation::MOV;
                move.destination = TemporaryDestination(copy, MASK_XYZW);
                move.sources[0] = whole;
                move.sourceCount = 1;
                move.line = instruction.line;
                move.column = instruction.column;
                legal.push_back(move);
                source.file = RegisterFile::TEMPORARY;
                source.index = copy;
                source.relative = false;
            }
        }
        legal.push_back(instruction);
    }
    return AssembleResult::SUCCESS;
}

// The virtual temporaries onto r0-r11 by their live ranges (first to last use, in program order): a register is free
// again after its temporary's last use, and may be written by the instruction that last reads it.
AssembleResult Parser::AllocateTemporaries(std::vector<Instruction> &program, uint16_t *registersUsed)
{
    size_t count = static_cast<size_t>(nextTemporary - FIRST_VIRTUAL_TEMPORARY);
    std::vector<int> first(count, -1);
    std::vector<int> last(count, -1);
    auto note = [&](RegisterFile file, int16_t index, int position) {
        if (file != RegisterFile::TEMPORARY || index < FIRST_VIRTUAL_TEMPORARY)
            return;
        size_t slot = static_cast<size_t>(index - FIRST_VIRTUAL_TEMPORARY);
        if (first[slot] < 0)
            first[slot] = position;
        last[slot] = position;
    };
    for (size_t position = 0; position < program.size(); position++) {
        const Instruction &instruction = program[position];
        for (uint32_t index = 0; index < instruction.sourceCount; index++)
            note(instruction.sources[index].file, instruction.sources[index].index, static_cast<int>(position));
        note(instruction.destination.file, instruction.destination.index, static_cast<int>(position));
    }
    std::vector<size_t> order;
    for (size_t slot = 0; slot < count; slot++) {
        if (first[slot] >= 0)
            order.push_back(slot);
    }
    std::sort(order.begin(), order.end(), [&first](size_t a, size_t b) {
        return first[a] < first[b];
    });
    std::vector<int16_t> assigned(count, -1);
    int busyUntil[TEMPORARY_REGISTERS];
    std::fill(std::begin(busyUntil), std::end(busyUntil), -1);
    bool everUsed[TEMPORARY_REGISTERS] = {};
    for (size_t slot : order) {
        int chosen = -1;
        for (int candidate = 0; candidate < static_cast<int>(TEMPORARY_REGISTERS) && chosen < 0; candidate++) {
            if (busyUntil[candidate] <= first[slot])
                chosen = candidate;
        }
        if (chosen < 0) {
            const Instruction &where = program[static_cast<size_t>(first[slot])];
            return Fail(diagnostic, AssembleResult::NO_FREE_TEMPORARY, where.line, where.column,
                        "the program needs more than %u temporary registers at once here", TEMPORARY_REGISTERS);
        }
        assigned[slot] = static_cast<int16_t>(chosen);
        busyUntil[chosen] = last[slot];
        everUsed[chosen] = true;
    }
    auto rename = [&](RegisterFile file, int16_t &index) {
        if (file == RegisterFile::TEMPORARY && index >= FIRST_VIRTUAL_TEMPORARY)
            index = assigned[static_cast<size_t>(index - FIRST_VIRTUAL_TEMPORARY)];
    };
    for (Instruction &instruction : program) {
        for (uint32_t index = 0; index < instruction.sourceCount; index++)
            rename(instruction.sources[index].file, instruction.sources[index].index);
        rename(instruction.destination.file, instruction.destination.index);
    }
    *registersUsed = 0;
    for (bool used : everUsed) {
        if (used)
            (*registersUsed)++;
    }
    return AssembleResult::SUCCESS;
}

AssembleResult Parser::Finish(std::vector<Instruction> &program, ProgramInformation &information)
{
    if (positionInvariant && AddPositionInvariance() != AssembleResult::SUCCESS)
        return diagnostic.result;
    if (Legalize(program) != AssembleResult::SUCCESS)
        return diagnostic.result;
    uint16_t registersUsed = 0;
    if (AllocateTemporaries(program, &registersUsed) != AssembleResult::SUCCESS)
        return diagnostic.result;
    uint16_t attributes = conventionalAttributes | genericAttributes;
    information.instructions = static_cast<uint16_t>(instructionCount);
    information.temporaries = static_cast<uint16_t>(declaredTemporaries);
    information.nativeTemporaries = registersUsed;
    information.attributes = static_cast<uint16_t>(std::popcount(attributes));
    information.addressRegisters = static_cast<uint16_t>(declaredAddressRegisters);
    information.attributesRead = attributes;
    information.positionInvariant = positionInvariant;
    return AssembleResult::SUCCESS;
}

}  // namespace

AssembleResult ParseArbVertexProgram(std::string_view text, size_t offset, std::vector<Instruction> &program, ProgramParameters &parameters,
                                     ProgramInformation &information, Diagnostic &diagnostic)
{
    Parser parser(text, offset, parameters, diagnostic);
    if (parser.ParseProgram() != AssembleResult::SUCCESS)
        return diagnostic.result;
    return parser.Finish(program, information);
}

}  // namespace xodk::graphics::shader
