// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// INI settings files (ini.hpp): a document is the file's lines, each kept as it was read; every query reads the lines
// again (settings files are small), and an edit rewrites, inserts or removes whole lines.

#include "runtime/files/ini/ini.hpp"

#include <charconv>
#include <xodk/runtime/files/safe_save.hpp>

namespace xodk::runtime::files::ini {

namespace {

// UTF-8's byte order mark.
constexpr std::string_view BYTE_ORDER_MARK = "\xEF\xBB\xBF";

}  // namespace

// --- Names and lines

namespace {

bool IsBlank(char character)
{
    return character == ' ' || character == '\t';
}

std::string_view Trim(std::string_view text)
{
    while (!text.empty() && IsBlank(text.front()))
        text.remove_prefix(1);
    while (!text.empty() && IsBlank(text.back()))
        text.remove_suffix(1);
    return text;
}

char LowerCase(char character)
{
    return character >= 'A' && character <= 'Z' ? static_cast<char>(character - 'A' + 'a') : character;
}

// Whether two names are the same, without regard to ASCII case or the spaces around them.
bool IsSameName(std::string_view first, std::string_view second)
{
    first = Trim(first);
    second = Trim(second);
    if (first.size() != second.size())
        return false;
    for (size_t index = 0; index < first.size(); index++) {
        if (LowerCase(first[index]) != LowerCase(second[index]))
            return false;
    }
    return true;
}

bool HasLineBreak(std::string_view text)
{
    return text.find_first_of("\r\n") != std::string_view::npos;
}

bool HasBlankEnds(std::string_view text)
{
    return !text.empty() && (IsBlank(text.front()) || IsBlank(text.back()));
}

bool IsValidSectionName(std::string_view section)
{
    return section.find_first_of("[]\r\n") == std::string_view::npos && !HasBlankEnds(section);
}

bool IsValidKeyName(std::string_view key)
{
    if (key.empty() || HasBlankEnds(key) || key.find_first_of("=\r\n") != std::string_view::npos)
        return false;
    return key.front() != ';' && key.front() != '#' && key.front() != '[';
}

// The position of the ';' that starts a comment in a key line's text after its '=' (one after a space or tab), or npos.
size_t FindInlineComment(std::string_view text, size_t valueStart)
{
    for (size_t index = valueStart; index < text.size(); index++) {
        if (text[index] == ';' && index > 0 && IsBlank(text[index - 1]))
            return index;
    }
    return std::string_view::npos;
}

bool IsValidValue(std::string_view value)
{
    if (HasLineBreak(value) || HasBlankEnds(value))
        return false;
    // The value is written after "= ", so a ';' at its start would follow a space too.
    return !value.starts_with(';') && FindInlineComment(value, 0) == std::string_view::npos;
}

enum class LineKind : uint8_t {
    BLANK,
    COMMENT,
    SECTION,  // [name]
    KEY,      // name = value
    OTHER,    // anything else: kept, ignored
};

// What a line holds. For a section or a key, name is its name as written (trimmed); for a key, the value is
// text[valueStart, valueEnd) and a comment after it starts at commentStart (npos when there is none).
struct LineParts {
    LineKind kind = LineKind::OTHER;
    std::string_view name;
    size_t equals = 0;
    size_t valueStart = 0;
    size_t valueEnd = 0;
    size_t commentStart = std::string_view::npos;
};

LineParts ParseLine(std::string_view text)
{
    LineParts parts;
    std::string_view content = Trim(text);
    if (content.empty()) {
        parts.kind = LineKind::BLANK;
        return parts;
    }
    if (content.front() == ';' || content.front() == '#') {
        parts.kind = LineKind::COMMENT;
        return parts;
    }
    if (content.front() == '[') {
        size_t close = content.find(']');
        if (close == std::string_view::npos)
            return parts;
        parts.kind = LineKind::SECTION;
        parts.name = Trim(content.substr(1, close - 1));
        return parts;
    }
    size_t equals = text.find('=');
    if (equals == std::string_view::npos || Trim(text.substr(0, equals)).empty())
        return parts;
    parts.kind = LineKind::KEY;
    parts.name = Trim(text.substr(0, equals));
    parts.equals = equals;
    parts.commentStart = FindInlineComment(text, equals + 1);
    size_t end = parts.commentStart == std::string_view::npos ? text.size() : parts.commentStart;
    size_t start = equals + 1;
    while (start < end && IsBlank(text[start]))
        start++;
    while (end > start && IsBlank(text[end - 1]))
        end--;
    parts.valueStart = start;
    parts.valueEnd = end;
    return parts;
}

std::string_view ValueOf(std::string_view text, const LineParts &parts)
{
    return text.substr(parts.valueStart, parts.valueEnd - parts.valueStart);
}

// A key line's text with value in place of its value, keeping the text up to '=', the spaces after it and a comment.
std::string ReplaceValue(std::string_view text, const LineParts &parts, std::string_view value)
{
    std::string_view head = text.substr(0, parts.equals + 1);
    bool hadValue = parts.valueEnd > parts.valueStart;
    std::string line(head);
    if (!value.empty()) {
        line += hadValue ? std::string(text.substr(parts.equals + 1, parts.valueStart - parts.equals - 1)) : std::string(" ");
        line += value;
    }
    if (parts.commentStart != std::string_view::npos) {
        if (hadValue && !value.empty())
            line += text.substr(parts.valueEnd);
        else
            line += " " + std::string(text.substr(parts.commentStart));
    }
    return line;
}

std::string FormatKeyLine(std::string_view key, std::string_view value)
{
    std::string line(key);
    line += value.empty() ? " =" : " = ";
    line += value;
    return line;
}

std::optional<bool> ReadBool(std::string_view value)
{
    static constexpr std::string_view TRUE_WORDS[] = {"yes", "true", "on", "1"};
    static constexpr std::string_view FALSE_WORDS[] = {"no", "false", "off", "0"};
    for (std::string_view word : TRUE_WORDS) {
        if (IsSameName(value, word))
            return true;
    }
    for (std::string_view word : FALSE_WORDS) {
        if (IsSameName(value, word))
            return false;
    }
    return std::nullopt;
}

std::optional<int64_t> ReadInteger(std::string_view value)
{
    bool negative = false;
    if (!value.empty() && (value.front() == '-' || value.front() == '+')) {
        negative = value.front() == '-';
        value.remove_prefix(1);
    }
    int base = 10;
    if (value.size() > 2 && value[0] == '0' && (value[1] == 'x' || value[1] == 'X')) {
        base = 16;
        value.remove_prefix(2);
    }
    if (value.empty() || value.front() == '-' || value.front() == '+')
        return std::nullopt;
    uint64_t magnitude = 0;
    std::from_chars_result result = std::from_chars(value.data(), value.data() + value.size(), magnitude, base);
    if (result.ec != std::errc() || result.ptr != value.data() + value.size())
        return std::nullopt;
    constexpr uint64_t MOST_POSITIVE = static_cast<uint64_t>(INT64_MAX);
    if (!negative && magnitude > MOST_POSITIVE)
        return std::nullopt;
    if (negative && magnitude > MOST_POSITIVE + 1)
        return std::nullopt;
    if (negative)
        return magnitude == MOST_POSITIVE + 1 ? INT64_MIN : -static_cast<int64_t>(magnitude);
    return static_cast<int64_t>(magnitude);
}

}  // namespace

const char *DescribeResult(Result result)
{
    switch (result) {
    case Result::SUCCESS:
        return "success";
    case Result::FILE_NOT_FOUND:
        return "the file is not there";
    case Result::READ_FAILED:
        return "the file could not be read";
    case Result::WRITE_FAILED:
        return "the file could not be written";
    case Result::INVALID_NAME:
        return "the name is not valid";
    case Result::INVALID_VALUE:
        return "the value would not read back the same";
    }
    return "unknown result";
}

// --- Loading and saving

Document Document::ParseText(std::string_view text)
{
    Document document;
    if (text.starts_with(BYTE_ORDER_MARK)) {
        document.byteOrderMark = true;
        text.remove_prefix(BYTE_ORDER_MARK.size());
    }
    size_t start = 0;
    while (start < text.size()) {
        size_t newline = text.find('\n', start);
        if (newline == std::string_view::npos) {
            document.lines.push_back(Line{std::string(text.substr(start)), ""});
            break;
        }
        bool carriageReturn = newline > start && text[newline - 1] == '\r';
        size_t end = carriageReturn ? newline - 1 : newline;
        document.lines.push_back(Line{std::string(text.substr(start, end - start)), carriageReturn ? "\r\n" : "\n"});
        start = newline + 1;
    }
    return document;
}

Result Document::LoadFile(const char *path, Document *document)
{
    *document = Document();
    std::string text;
    safe_save::Result status = safe_save::ReadFileContents(path, &text);
    if (status == safe_save::Result::FILE_NOT_FOUND)
        return Result::FILE_NOT_FOUND;
    if (status != safe_save::Result::SUCCESS)
        return Result::READ_FAILED;
    *document = ParseText(text);
    return Result::SUCCESS;
}

Result Document::SaveFile(const char *path) const
{
    safe_save::Result status = safe_save::ReplaceFileContents(path, WriteText());
    if (status == safe_save::Result::NAME_TOO_LONG)
        return Result::INVALID_NAME;
    return status == safe_save::Result::SUCCESS ? Result::SUCCESS : Result::WRITE_FAILED;
}

std::string Document::WriteText() const
{
    std::string text = byteOrderMark ? std::string(BYTE_ORDER_MARK) : std::string();
    for (const Line &line : lines) {
        text += line.text;
        text += line.ending;
    }
    return text;
}

std::string Document::ChooseEnding() const
{
    return !lines.empty() && lines.front().ending == "\r\n" ? "\r\n" : "\n";
}

void Document::InsertLine(size_t position, std::string text)
{
    std::string ending = ChooseEnding();
    if (position > 0 && lines[position - 1].ending.empty())
        lines[position - 1].ending = ending;
    lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(position), Line{std::move(text), ending});
}

void Document::AppendSectionLine(std::string_view section)
{
    if (!lines.empty() && ParseLine(lines.back().text).kind != LineKind::BLANK)
        InsertLine(lines.size(), "");
    InsertLine(lines.size(), "[" + std::string(section) + "]");
}

// --- Sections

std::vector<std::string> Document::ListSectionNames() const
{
    std::vector<std::string> names;
    for (const Line &line : lines) {
        LineParts parts = ParseLine(line.text);
        if (parts.kind != LineKind::SECTION)
            continue;
        bool listed = false;
        for (const std::string &name : names)
            listed = listed || IsSameName(name, parts.name);
        if (!listed)
            names.emplace_back(parts.name);
    }
    return names;
}

bool Document::HasSection(std::string_view section) const
{
    if (Trim(section).empty())
        return true;
    for (const Line &line : lines) {
        LineParts parts = ParseLine(line.text);
        if (parts.kind == LineKind::SECTION && IsSameName(parts.name, section))
            return true;
    }
    return false;
}

Result Document::AddSection(std::string_view section)
{
    if (!IsValidSectionName(section))
        return Result::INVALID_NAME;
    if (!HasSection(section))
        AppendSectionLine(section);
    return Result::SUCCESS;
}

bool Document::RemoveSection(std::string_view section)
{
    bool removed = false;
    if (Trim(section).empty()) {
        // The top section has no line of its own: its keys go, up to the first section.
        for (size_t index = 0; index < lines.size();) {
            LineParts parts = ParseLine(lines[index].text);
            if (parts.kind == LineKind::SECTION)
                break;
            if (parts.kind == LineKind::KEY) {
                lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(index));
                removed = true;
                continue;
            }
            index++;
        }
        return removed;
    }
    // From the end, so the positions of earlier lines stay.
    for (size_t index = lines.size(); index-- > 0;) {
        LineParts header = ParseLine(lines[index].text);
        if (header.kind != LineKind::SECTION || !IsSameName(header.name, section))
            continue;
        // The section runs to its last key; blank lines after it go too. Comments after its last key stay: they are
        // usually about the next section.
        size_t last = index;
        size_t next = index + 1;
        while (next < lines.size() && ParseLine(lines[next].text).kind != LineKind::SECTION) {
            if (ParseLine(lines[next].text).kind == LineKind::KEY)
                last = next;
            next++;
        }
        size_t end = last + 1;
        while (end < lines.size() && ParseLine(lines[end].text).kind == LineKind::BLANK)
            end++;
        size_t begin = index;
        // At the end of the file, the blank lines before the section go as well.
        if (end == lines.size()) {
            while (begin > 0 && ParseLine(lines[begin - 1].text).kind == LineKind::BLANK)
                begin--;
        }
        lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(begin), lines.begin() + static_cast<std::ptrdiff_t>(end));
        removed = true;
        index = begin;
    }
    return removed;
}

Result Document::ReplaceSectionKeys(std::string_view section, std::span<const Setting> settings)
{
    if (!IsValidSectionName(section))
        return Result::INVALID_NAME;
    for (const Setting &setting : settings) {
        if (!IsValidKeyName(setting.key))
            return Result::INVALID_NAME;
        if (!IsValidValue(setting.value))
            return Result::INVALID_VALUE;
    }
    std::vector<Line> kept;
    std::string current;
    bool placed = false;
    std::string ending = ChooseEnding();
    for (Line &line : lines) {
        LineParts parts = ParseLine(line.text);
        if (parts.kind == LineKind::SECTION)
            current = parts.name;
        if (parts.kind != LineKind::KEY || !IsSameName(current, section)) {
            kept.push_back(std::move(line));
            continue;
        }
        if (!placed) {
            if (!kept.empty() && kept.back().ending.empty())
                kept.back().ending = ending;
            for (const Setting &setting : settings)
                kept.push_back(Line{FormatKeyLine(setting.key, setting.value), ending});
            placed = true;
        }
    }
    lines = std::move(kept);
    if (placed)
        return Result::SUCCESS;
    for (const Setting &setting : settings) {
        Result result = AddKey(section, setting.key, setting.value);
        if (result != Result::SUCCESS)
            return result;
    }
    return AddSection(section);
}

// --- Keys

size_t Document::FindNewKeyPosition(std::string_view section) const
{
    bool top = Trim(section).empty();
    std::string_view current;
    size_t lastKey = lines.size() + 1;
    size_t header = lines.size() + 1;
    size_t firstSection = lines.size();
    for (size_t index = 0; index < lines.size(); index++) {
        LineParts parts = ParseLine(lines[index].text);
        if (parts.kind == LineKind::SECTION) {
            if (firstSection == lines.size())
                firstSection = index;
            current = parts.name;
            if (!top && header == lines.size() + 1 && IsSameName(current, section))
                header = index;
            continue;
        }
        if (parts.kind == LineKind::KEY && IsSameName(current, section) && (!top || firstSection == lines.size()))
            lastKey = index;
    }
    if (lastKey != lines.size() + 1)
        return lastKey + 1;
    if (!top)
        return header == lines.size() + 1 ? header : header + 1;
    // The top section without keys: before the first section and the blank lines above it.
    size_t position = firstSection;
    while (position < lines.size() && position > 0 && ParseLine(lines[position - 1].text).kind == LineKind::BLANK)
        position--;
    return position;
}

std::vector<std::string> Document::ListKeyNames(std::string_view section) const
{
    std::vector<std::string> names;
    std::string_view current;
    for (const Line &line : lines) {
        LineParts parts = ParseLine(line.text);
        if (parts.kind == LineKind::SECTION)
            current = parts.name;
        else if (parts.kind == LineKind::KEY && IsSameName(current, section))
            names.emplace_back(parts.name);
    }
    return names;
}

bool Document::HasKey(std::string_view section, std::string_view key) const
{
    return GetValue(section, key).has_value();
}

Result Document::AddKey(std::string_view section, std::string_view key, std::string_view value)
{
    if (!IsValidSectionName(section) || !IsValidKeyName(key))
        return Result::INVALID_NAME;
    if (!IsValidValue(value))
        return Result::INVALID_VALUE;
    size_t position = FindNewKeyPosition(section);
    if (position == lines.size() + 1) {
        AppendSectionLine(section);
        position = lines.size();
    }
    InsertLine(position, FormatKeyLine(key, value));
    return Result::SUCCESS;
}

bool Document::RemoveKey(std::string_view section, std::string_view key)
{
    bool removed = false;
    std::string current;
    for (size_t index = 0; index < lines.size();) {
        LineParts parts = ParseLine(lines[index].text);
        if (parts.kind == LineKind::SECTION)
            current = parts.name;
        if (parts.kind == LineKind::KEY && IsSameName(current, section) && IsSameName(parts.name, key)) {
            lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(index));
            removed = true;
            continue;
        }
        index++;
    }
    return removed;
}

// --- Values

std::optional<std::string> Document::GetValue(std::string_view section, std::string_view key) const
{
    std::string_view current;
    for (const Line &line : lines) {
        LineParts parts = ParseLine(line.text);
        if (parts.kind == LineKind::SECTION)
            current = parts.name;
        else if (parts.kind == LineKind::KEY && IsSameName(current, section) && IsSameName(parts.name, key))
            return std::string(ValueOf(line.text, parts));
    }
    return std::nullopt;
}

std::vector<std::string> Document::GetAllValues(std::string_view section, std::string_view key) const
{
    std::vector<std::string> values;
    std::string_view current;
    for (const Line &line : lines) {
        LineParts parts = ParseLine(line.text);
        if (parts.kind == LineKind::SECTION)
            current = parts.name;
        else if (parts.kind == LineKind::KEY && IsSameName(current, section) && IsSameName(parts.name, key))
            values.emplace_back(ValueOf(line.text, parts));
    }
    return values;
}

std::string Document::GetStringValue(std::string_view section, std::string_view key, std::string_view fallback) const
{
    std::optional<std::string> value = GetValue(section, key);
    return value ? *value : std::string(fallback);
}

bool Document::GetBoolValue(std::string_view section, std::string_view key, bool fallback) const
{
    std::optional<std::string> value = GetValue(section, key);
    return value ? ReadBool(*value).value_or(fallback) : fallback;
}

int64_t Document::GetIntegerValue(std::string_view section, std::string_view key, int64_t fallback) const
{
    std::optional<std::string> value = GetValue(section, key);
    return value ? ReadInteger(*value).value_or(fallback) : fallback;
}

Result Document::SetValue(std::string_view section, std::string_view key, std::string_view value)
{
    if (!IsValidSectionName(section) || !IsValidKeyName(key))
        return Result::INVALID_NAME;
    if (!IsValidValue(value))
        return Result::INVALID_VALUE;
    std::string_view current;
    for (Line &line : lines) {
        LineParts parts = ParseLine(line.text);
        if (parts.kind == LineKind::SECTION) {
            current = parts.name;
            continue;
        }
        if (parts.kind != LineKind::KEY || !IsSameName(current, section) || !IsSameName(parts.name, key))
            continue;
        if (ValueOf(line.text, parts) != value)
            line.text = ReplaceValue(line.text, parts, value);
        return Result::SUCCESS;
    }
    return AddKey(section, key, value);
}

Result Document::SetBoolValue(std::string_view section, std::string_view key, bool value)
{
    return SetValue(section, key, value ? "yes" : "no");
}

Result Document::SetIntegerValue(std::string_view section, std::string_view key, int64_t value)
{
    return SetValue(section, key, std::to_string(value));
}

}  // namespace xodk::runtime::files::ini
