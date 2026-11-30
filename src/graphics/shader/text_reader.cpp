// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// What the shader assemblers share (src/graphics/shader/shader_private.h): diagnostics, the tokeniser, number parsing, and the
// constant directives in comments.

#include "graphics/shader/shader_private.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace xodk::graphics::shader {

// --- Results and diagnostics

const char *DescribeAssembleResult(AssembleResult result)
{
    switch (result) {
    case AssembleResult::SUCCESS:
        return "success";
    case AssembleResult::NO_VERSION:
        return "no version line";
    case AssembleResult::SYNTAX_ERROR:
        return "syntax error";
    case AssembleResult::UNKNOWN_INSTRUCTION:
        return "unknown instruction";
    case AssembleResult::INVALID_REGISTER:
        return "invalid register";
    case AssembleResult::INVALID_SWIZZLE:
        return "invalid swizzle or mask";
    case AssembleResult::TOO_MANY_CONSTANTS:
        return "two constants in one instruction";
    case AssembleResult::TOO_MANY_ATTRIBUTES:
        return "two attributes in one instruction";
    case AssembleResult::PAIRING_IMPOSSIBLE:
        return "instructions cannot be paired";
    case AssembleResult::TOO_MANY_INSTRUCTIONS:
        return "too many instructions";
    case AssembleResult::NO_FREE_TEMPORARY:
        return "no free temporary register";
    case AssembleResult::POSITION_NOT_WRITTEN:
        return "oPos not written";
    case AssembleResult::UNSUPPORTED:
        return "not supported";
    case AssembleResult::TOO_MANY_NAMES:
        return "too many named constants";
    case AssembleResult::INVALID_SETUP:
        return "invalid pixel setup";
    }
    return "unknown result";
}

AssembleResult Fail(Diagnostic &diagnostic, AssembleResult result, uint32_t line, uint32_t column, const char *format, ...)
{
    diagnostic.result = result;
    diagnostic.line = line;
    diagnostic.column = column;
    int used = 0;
    if (line != 0)
        used = std::snprintf(diagnostic.message, sizeof(diagnostic.message), "line %u, column %u: ", line, column);
    if (used < 0)
        used = 0;
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(diagnostic.message + used, sizeof(diagnostic.message) - static_cast<size_t>(used), format, arguments);
    va_end(arguments);
    return result;
}

// --- Words and numbers

bool SameWord(std::string_view a, std::string_view b)
{
    if (a.size() != b.size())
        return false;
    for (size_t index = 0; index < a.size(); index++) {
        if (std::tolower(static_cast<unsigned char>(a[index])) != std::tolower(static_cast<unsigned char>(b[index])))
            return false;
    }
    return true;
}

bool ParseFloat(std::string_view text, float *value)
{
    char buffer[48];
    if (text.empty() || text.size() >= sizeof(buffer))
        return false;
    memcpy(buffer, text.data(), text.size());
    buffer[text.size()] = '\0';
    char *end = nullptr;
    *value = std::strtof(buffer, &end);
    return end == buffer + text.size();
}

bool ParseInteger(std::string_view text, int *value)
{
    if (text.empty() || text.size() > 6)
        return false;
    int result = 0;
    for (char character : text) {
        if (!std::isdigit(static_cast<unsigned char>(character)))
            return false;
        result = result * 10 + (character - '0');
    }
    *value = result;
    return true;
}

void LocateOffset(std::string_view text, size_t offset, uint32_t *line, uint32_t *column)
{
    *line = 1;
    *column = 1;
    for (size_t index = 0; index < offset && index < text.size(); index++) {
        if (text[index] == '\n') {
            (*line)++;
            *column = 1;
        } else {
            (*column)++;
        }
    }
}

size_t SkipLeadingComments(std::string_view text)
{
    size_t position = 0;
    while (position < text.size()) {
        char character = text[position];
        if (std::isspace(static_cast<unsigned char>(character))) {
            position++;
            continue;
        }
        bool comment = character == ';' || (character == '#') || (character == '/' && position + 1 < text.size() && text[position + 1] == '/');
        if (!comment)
            break;
        while (position < text.size() && text[position] != '\n')
            position++;
    }
    return position;
}

// --- The tokeniser

TextReader::TextReader(std::string_view text, size_t offset, CommentStyle style)
    : text(text), position(0), style(style)
{
    LocateOffset(text, offset, &line, &column);
    position = offset;
}

Token TextReader::Next()
{
    if (peeked) {
        peeked = false;
        return peekedToken;
    }
    return Scan();
}

Token TextReader::Peek()
{
    if (!peeked) {
        peekedToken = Scan();
        peeked = true;
    }
    return peekedToken;
}

bool TextReader::Accept(char punctuation)
{
    Token token = Peek();
    if (token.kind != TokenKind::PUNCTUATION || token.text[0] != punctuation)
        return false;
    Next();
    return true;
}

bool TextReader::AcceptWord(std::string_view word)
{
    Token token = Peek();
    if (token.kind != TokenKind::IDENTIFIER || !SameWord(token.text, word))
        return false;
    Next();
    return true;
}

const std::vector<Comment> &TextReader::GetComments() const
{
    return comments;
}

Token TextReader::Scan()
{
    // Spaces and comments.
    for (;;) {
        if (position >= text.size())
            return Token{TokenKind::END, {}, line, column};
        char character = text[position];
        if (character == ' ' || character == '\t' || character == '\r') {
            position++;
            column++;
            continue;
        }
        // NV_vertex_program's statements end with ';' and may span lines.
        if (character == '\n' && style == CommentStyle::HASH) {
            position++;
            line++;
            column = 1;
            continue;
        }
        bool hash = character == '#';
        bool semicolon = character == ';' && style == CommentStyle::DIRECT3D;
        bool slashes = character == '/' && position + 1 < text.size() && text[position + 1] == '/';
        if (!hash && !semicolon && !slashes)
            break;
        size_t start = position + (slashes ? 2 : 1);
        uint32_t commentColumn = column;
        while (position < text.size() && text[position] != '\n') {
            position++;
            column++;
        }
        comments.push_back(Comment{text.substr(start, position - start), line, commentColumn});
    }

    Token token;
    token.line = line;
    token.column = column;
    size_t start = position;
    char character = text[position];
    auto isWordCharacter = [](char value) {
        return std::isalnum(static_cast<unsigned char>(value)) || value == '_';
    };
    if (character == '\n') {
        position++;
        line++;
        column = 1;
        token.kind = TokenKind::NEWLINE;
        token.text = text.substr(start, 1);
        return token;
    }
    if (std::isalpha(static_cast<unsigned char>(character)) || character == '_') {
        while (position < text.size() && isWordCharacter(text[position]))
            position++;
        token.kind = TokenKind::IDENTIFIER;
    } else if (std::isdigit(static_cast<unsigned char>(character))) {
        while (position < text.size() && std::isdigit(static_cast<unsigned char>(text[position])))
            position++;
        if (position + 1 < text.size() && text[position] == '.' && std::isdigit(static_cast<unsigned char>(text[position + 1]))) {
            position++;
            while (position < text.size() && std::isdigit(static_cast<unsigned char>(text[position])))
                position++;
        }
        if (position < text.size() && (text[position] == 'e' || text[position] == 'E')) {
            size_t exponent = position + 1;
            if (exponent < text.size() && (text[exponent] == '+' || text[exponent] == '-'))
                exponent++;
            if (exponent < text.size() && std::isdigit(static_cast<unsigned char>(text[exponent]))) {
                position = exponent;
                while (position < text.size() && std::isdigit(static_cast<unsigned char>(text[position])))
                    position++;
            }
        }
        // A float written as 1.0f in C style.
        if (position < text.size() && (text[position] == 'f' || text[position] == 'F'))
            position++;
        token.kind = TokenKind::NUMBER;
    } else {
        position++;
        token.kind = TokenKind::PUNCTUATION;
    }
    token.text = text.substr(start, position - start);
    column += static_cast<uint32_t>(position - start);
    return token;
}

// --- Constant directives

namespace {

std::string_view Trim(std::string_view text)
{
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())))
        text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())))
        text.remove_suffix(1);
    return text;
}

// Takes the next word (up to a space) from text.
std::string_view TakeWord(std::string_view &text)
{
    text = Trim(text);
    size_t end = 0;
    while (end < text.size() && !std::isspace(static_cast<unsigned char>(text[end])))
        end++;
    std::string_view word = text.substr(0, end);
    text.remove_prefix(end);
    return word;
}

// A constant register written cN, c-N or c[N], at the start of text; text continues after it.
bool TakeConstantRegister(std::string_view &text, int *registerNumber)
{
    text = Trim(text);
    if (text.empty() || (text[0] != 'c' && text[0] != 'C'))
        return false;
    text.remove_prefix(1);
    bool bracket = !text.empty() && text[0] == '[';
    if (bracket)
        text.remove_prefix(1);
    bool negative = !text.empty() && text[0] == '-';
    if (negative)
        text.remove_prefix(1);
    size_t digits = 0;
    while (digits < text.size() && std::isdigit(static_cast<unsigned char>(text[digits])))
        digits++;
    int value = 0;
    if (!ParseInteger(text.substr(0, digits), &value))
        return false;
    text.remove_prefix(digits);
    if (bracket) {
        if (text.empty() || text[0] != ']')
            return false;
        text.remove_prefix(1);
    }
    *registerNumber = negative ? -value : value;
    return *registerNumber >= FIRST_CONSTANT_REGISTER && *registerNumber <= LAST_CONSTANT_REGISTER;
}

bool IsName(std::string_view word)
{
    if (word.empty() || word.size() >= MAX_CONSTANT_NAME)
        return false;
    for (char character : word) {
        if (!std::isalnum(static_cast<unsigned char>(character)) && character != '_' && character != '.')
            return false;
    }
    return true;
}

// "constant NAME REGISTER [COUNT] [commentary]".
AssembleResult ReadConstantDirective(std::string_view text, ConstantSymbols &symbols, const Comment &comment, Diagnostic &diagnostic)
{
    std::string_view name = TakeWord(text);
    int registerNumber = 0;
    // A comment that only starts like a directive ("constant c4 holds the colour") is a comment.
    if (!IsName(name) || !TakeConstantRegister(text, &registerNumber) || (!text.empty() && !std::isspace(static_cast<unsigned char>(text[0]))))
        return AssembleResult::SUCCESS;
    // A count may follow; anything after it is commentary.
    int count = 1;
    std::string_view countWord = TakeWord(text);
    bool counted = !countWord.empty() && std::isdigit(static_cast<unsigned char>(countWord[0]));
    if (counted && !ParseInteger(countWord, &count))
        return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, comment.line, comment.column, "the constant's count is not a number: constant NAME cN [COUNT]");
    return AddNamedConstant(symbols, name, registerNumber, count, comment, diagnostic);
}

// cgc's "var TYPE NAME : SEMANTIC : c[N][, COUNT] : ...": only those bound to constants.
AssembleResult ReadVariableDirective(std::string_view text, ConstantSymbols &symbols, const Comment &comment, Diagnostic &diagnostic)
{
    size_t firstColon = text.find(':');
    if (firstColon == std::string_view::npos)
        return AssembleResult::SUCCESS;
    std::string_view declaration = text.substr(0, firstColon);
    TakeWord(declaration);
    std::string_view name = TakeWord(declaration);
    std::string_view rest = text.substr(firstColon + 1);
    size_t secondColon = rest.find(':');
    if (secondColon == std::string_view::npos)
        return AssembleResult::SUCCESS;
    std::string_view binding = rest.substr(secondColon + 1);
    int registerNumber = 0;
    if (!IsName(name) || !TakeConstantRegister(binding, &registerNumber))
        return AssembleResult::SUCCESS;
    int count = 1;
    binding = Trim(binding);
    if (!binding.empty() && binding[0] == ',') {
        binding.remove_prefix(1);
        std::string_view countText = Trim(binding.substr(0, binding.find(':')));
        if (!ParseInteger(countText, &count))
            count = 1;
    }
    return AddNamedConstant(symbols, name, registerNumber, count, comment, diagnostic);
}

// cgc's "const c[N] = X Y Z W".
AssembleResult ReadValueDirective(std::string_view text, ConstantSymbols &symbols, const Comment &comment, Diagnostic &diagnostic)
{
    int registerNumber = 0;
    if (!TakeConstantRegister(text, &registerNumber))
        return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, comment.line, comment.column, "a value directive is \"const c[N] = X Y Z W\"");
    text = Trim(text);
    if (text.empty() || text[0] != '=')
        return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, comment.line, comment.column, "a value directive is \"const c[N] = X Y Z W\"");
    text.remove_prefix(1);
    float value[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    for (float &component : value) {
        std::string_view word = TakeWord(text);
        if (word.empty())
            break;
        if (!ParseFloat(word, &component))
            return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, comment.line, comment.column, "\"%.*s\" is not a number",
                        static_cast<int>(word.size()), word.data());
    }
    return AddDefinedConstant(symbols, registerNumber, value, comment.line, comment.column, diagnostic);
}

}  // namespace

AssembleResult AddNamedConstant(ConstantSymbols &symbols, std::string_view name, int registerNumber, int count, const Comment &where,
                                Diagnostic &diagnostic)
{
    if (count < 1 || registerNumber + count - 1 > LAST_CONSTANT_REGISTER) {
        return Fail(diagnostic, AssembleResult::INVALID_REGISTER, where.line, where.column, "constant %.*s runs past c%d",
                    static_cast<int>(name.size()), name.data(), LAST_CONSTANT_REGISTER);
    }
    for (uint32_t index = 0; index < symbols.nameCount; index++) {
        if (std::string_view(symbols.names[index].name) == name) {
            return Fail(diagnostic, AssembleResult::SYNTAX_ERROR, where.line, where.column, "constant %.*s is named twice", static_cast<int>(name.size()),
                        name.data());
        }
    }
    if (symbols.nameCount == MAX_NAMED_CONSTANTS)
        return Fail(diagnostic, AssembleResult::TOO_MANY_NAMES, where.line, where.column, "a program names at most %u constants", MAX_NAMED_CONSTANTS);
    NamedConstant &named = symbols.names[symbols.nameCount++];
    memcpy(named.name, name.data(), name.size());
    named.name[name.size()] = '\0';
    named.registerNumber = static_cast<int16_t>(registerNumber);
    named.count = static_cast<uint16_t>(count);
    return AssembleResult::SUCCESS;
}

AssembleResult AddDefinedConstant(ConstantSymbols &symbols, int registerNumber, const float value[4], uint32_t line, uint32_t column, Diagnostic &diagnostic)
{
    for (uint32_t index = 0; index < symbols.definedCount; index++) {
        if (symbols.defined[index].registerNumber == registerNumber) {
            memcpy(symbols.defined[index].value, value, sizeof(symbols.defined[index].value));
            return AssembleResult::SUCCESS;
        }
    }
    if (symbols.definedCount == MAX_DEFINED_CONSTANTS)
        return Fail(diagnostic, AssembleResult::TOO_MANY_NAMES, line, column, "a program defines at most %u constants", MAX_DEFINED_CONSTANTS);
    DefinedConstant &defined = symbols.defined[symbols.definedCount++];
    defined.registerNumber = static_cast<int16_t>(registerNumber);
    memcpy(defined.value, value, sizeof(defined.value));
    return AssembleResult::SUCCESS;
}

AssembleResult ReadConstantDirectives(const std::vector<Comment> &comments, ConstantSymbols &symbols, Diagnostic &diagnostic)
{
    for (const Comment &comment : comments) {
        std::string_view text = comment.text;
        std::string_view word = TakeWord(text);
        AssembleResult result = AssembleResult::SUCCESS;
        if (word == "constant")
            result = ReadConstantDirective(text, symbols, comment, diagnostic);
        else if (word == "var")
            result = ReadVariableDirective(text, symbols, comment, diagnostic);
        else if (word == "const")
            result = ReadValueDirective(text, symbols, comment, diagnostic);
        if (result != AssembleResult::SUCCESS)
            return result;
    }
    return AssembleResult::SUCCESS;
}

}  // namespace xodk::graphics::shader
