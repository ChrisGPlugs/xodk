// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The shader assemblers' insides (src/graphics/shader/shader.hpp): a reader that splits shader text into tokens, the
// vertex programs' intermediate form that the text front ends (NV_vertex_program, vs.1.1; later ARB_vertex_program)
// produce and the NV2A back end turns into microcode, and the diagnostics they share. Everything here runs on the build
// machine as well (tests/shader_host). Private.

#pragma once

#include <cstdarg>
#include <cstdint>
#include <xodk/graphics/shader.hpp>
#include <string_view>
#include <vector>

namespace xodk::graphics::shader {

// --- Diagnostics

// Fills diagnostic with result and a message at line and column (0: no place), printf-style; returns result.
AssembleResult Fail(Diagnostic &diagnostic, AssembleResult result, uint32_t line, uint32_t column, const char *format, ...)
    __attribute__((format(printf, 5, 6)));

// --- Reading text

enum class TokenKind : uint8_t {
    END,
    NEWLINE,
    IDENTIFIER,   // letters, digits and '_', starting with a letter or '_'
    NUMBER,       // digits with an optional fraction and exponent (no sign)
    PUNCTUATION,  // one character: [ ] . , ; + - = ( ) and the like
};

struct Token {
    TokenKind kind = TokenKind::END;
    std::string_view text;
    uint32_t line = 0;
    uint32_t column = 0;
};

// Which comments a text has: NV_vertex_program's '#' (';' ends a statement), or Direct3D's ';' and '//' (and '#').
enum class CommentStyle : uint8_t {
    HASH,
    DIRECT3D,
};

// A comment's text after its marker, for the directives comments carry (# constant NAME cN COUNT, cgc's #var lines).
struct Comment {
    std::string_view text;
    uint32_t line;
    uint32_t column;
};

class TextReader {
public:
    // Reads text from offset on; line and column count from the start of text.
    TextReader(std::string_view text, size_t offset, CommentStyle style);

    // The next token, and the one after it without taking it.
    Token Next();
    Token Peek();

    // Takes the next token when it is the punctuation character, or an identifier spelled as word (ignoring case).
    bool Accept(char punctuation);
    bool AcceptWord(std::string_view word);

    // The comments read so far.
    [[nodiscard]] const std::vector<Comment> &GetComments() const;

private:
    Token Scan();

    std::string_view text;
    size_t position;
    uint32_t line = 1;
    uint32_t column = 1;
    CommentStyle style;
    bool peeked = false;
    Token peekedToken;
    std::vector<Comment> comments;
};

// Whether a and b are the same word, ignoring case.
[[nodiscard]] bool SameWord(std::string_view a, std::string_view b);

// The number token as a float (false when it is not one).
[[nodiscard]] bool ParseFloat(std::string_view text, float *value);
[[nodiscard]] bool ParseInteger(std::string_view text, int *value);

// Skips spaces, line ends and comment lines from the start of text; returns the offset of the first other character.
[[nodiscard]] size_t SkipLeadingComments(std::string_view text);

// The line and column of offset in text.
void LocateOffset(std::string_view text, size_t offset, uint32_t *line, uint32_t *column);

// --- Vertex programs' intermediate form

// Operations: the NV2A's MAC and ILU operations, then the ones the back end builds from them.
enum class Operation : uint8_t {
    NOP,
    // MAC
    MOV,
    MUL,
    ADD,
    MAD,
    DP3,
    DPH,
    DP4,
    DST,
    MIN,
    MAX,
    SLT,
    SGE,
    ARL,
    // ILU
    RCP,
    RCC,
    RSQ,
    EXP,
    LOG,
    LIT,
    // Lowered by the back end
    SUB,
    ABS,
    FRACTION,
    EXPONENT_FULL,
    LOGARITHM_FULL,
    MATRIX_4X4,
    MATRIX_4X3,
    MATRIX_3X4,
    MATRIX_3X3,
    MATRIX_3X2,
};

enum class RegisterFile : uint8_t {
    NONE,
    TEMPORARY,  // r0-r11, and r12 (reads oPos)
    ATTRIBUTE,  // v0-v15, the NV2A's numbering
    CONSTANT,   // c-96 to c95 (index is the register number)
    OUTPUT,     // the NV2A's output numbers (OUTPUT_* below)
    ADDRESS,    // a0.x
};

// The NV2A's output registers.
inline constexpr int16_t OUTPUT_POSITION = 0;
inline constexpr int16_t OUTPUT_DIFFUSE = 3;
inline constexpr int16_t OUTPUT_SPECULAR = 4;
inline constexpr int16_t OUTPUT_FOG = 5;
inline constexpr int16_t OUTPUT_POINT_SIZE = 6;
inline constexpr int16_t OUTPUT_BACK_DIFFUSE = 7;
inline constexpr int16_t OUTPUT_BACK_SPECULAR = 8;
inline constexpr int16_t OUTPUT_TEXTURE_0 = 9;
inline constexpr int16_t OUTPUT_TEXTURES = 4;

// The temporary register that reads back oPos.
inline constexpr int16_t POSITION_TEMPORARY = 12;

// Write masks as the hardware has them: x is bit 3, w bit 0.
inline constexpr uint8_t MASK_X = 8;
inline constexpr uint8_t MASK_Y = 4;
inline constexpr uint8_t MASK_Z = 2;
inline constexpr uint8_t MASK_W = 1;
inline constexpr uint8_t MASK_XYZW = 15;

struct SourceOperand {
    RegisterFile file = RegisterFile::NONE;
    int16_t index = 0;
    bool relative = false;  // constants only: c[a0.x + index]
    bool negate = false;
    uint8_t swizzle[4] = {0, 1, 2, 3};  // the component (0 x to 3 w) each of x, y, z, w reads
};

struct DestinationOperand {
    RegisterFile file = RegisterFile::NONE;
    int16_t index = 0;
    uint8_t mask = MASK_XYZW;
};

struct Instruction {
    Operation operation = Operation::NOP;
    DestinationOperand destination;
    SourceOperand sources[3];
    uint8_t sourceCount = 0;
    bool pairWithPrevious = false;  // written with '+': must share the previous instruction's slot
    uint32_t line = 0;
    uint32_t column = 0;
};

// The two front ends: text from offset (after the version line) into instructions and symbols.
AssembleResult ParseNvVertexProgram(std::string_view text, size_t offset, std::vector<Instruction> &program, ConstantSymbols &symbols,
                                    Diagnostic &diagnostic);
AssembleResult ParseDirect3DVertexShader(std::string_view text, size_t offset, std::vector<Instruction> &program, ConstantSymbols &symbols,
                                         Diagnostic &diagnostic);

// The ARB_vertex_program front end (vertex_program_arb.cpp): text from offset (at !!ARBvp1.0) into instructions on the
// NV2A's registers (its macros lowered, its temporaries allocated, the one-constant and one-attribute rules met by
// moves), its parameters (from c0 on) and what it uses. A position-invariant program computes oPos itself, screen
// position included: the back end then appends no viewport transform.
AssembleResult ParseArbVertexProgram(std::string_view text, size_t offset, std::vector<Instruction> &program, ProgramParameters &parameters,
                                     ProgramInformation &information, Diagnostic &diagnostic);

// What the NV and vs.1.1 front ends report about a program they read: its instruction count and the attributes it reads.
void DescribeProgram(const std::vector<Instruction> &program, ProgramInformation &information);

// The back end: lowers the macros, checks the hardware's rules, pairs MAC and ILU operations, appends the viewport
// transform, and encodes the slots into instructions (PROGRAM_SLOTS of them); *slotCount is how many it wrote.
AssembleResult GenerateVertexProgram(const std::vector<Instruction> &program, const VertexProgramOptions &options, gpu::ProgramInstruction *instructions,
                                     uint32_t *slotCount, Diagnostic &diagnostic);

// Adds a name or a defined value to symbols (TOO_MANY_NAMES when full).
AssembleResult AddNamedConstant(ConstantSymbols &symbols, std::string_view name, int registerNumber, int count, const Comment &where,
                                Diagnostic &diagnostic);
AssembleResult AddDefinedConstant(ConstantSymbols &symbols, int registerNumber, const float value[4], uint32_t line, uint32_t column,
                                  Diagnostic &diagnostic);

// Reads the directives in comments: "constant NAME cN [COUNT]" (any comment style), cgc's "var TYPE NAME : ... :
// c[N][, COUNT] : ..." and "const c[N] = X Y Z W".
AssembleResult ReadConstantDirectives(const std::vector<Comment> &comments, ConstantSymbols &symbols, Diagnostic &diagnostic);

// --- Pixel setups

// An RGBA colour of 0 to 1 (clamped) as the combiners' A8R8G8B8 constant.
[[nodiscard]] uint32_t PackCombinerConstant(const float rgba[4]);

}  // namespace xodk::graphics::shader
