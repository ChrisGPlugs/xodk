// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Changing one setting in an OXOS settings file (settings_file.hpp).

#include "settings_file.hpp"

#include <cstdio>
#include <vector>

namespace dash::settings_file {

namespace {

// One line of the file: its text and its ending ("\n", "\r\n" or none for an unfinished last line).
struct Line {
    std::string text;
    std::string ending;
};

std::vector<Line> SplitLines(const std::string &text)
{
    std::vector<Line> lines;
    size_t start = 0;
    while (start < text.size()) {
        size_t newline = text.find('\n', start);
        if (newline == std::string::npos) {
            lines.push_back(Line{text.substr(start), ""});
            break;
        }
        bool carriageReturn = newline > start && text[newline - 1] == '\r';
        size_t end = carriageReturn ? newline - 1 : newline;
        lines.push_back(Line{text.substr(start, end - start), carriageReturn ? "\r\n" : "\n"});
        start = newline + 1;
    }
    return lines;
}

std::string JoinLines(const std::vector<Line> &lines)
{
    std::string text;
    for (const Line &line : lines)
        text += line.text + line.ending;
    return text;
}

// The ending new lines get: the file's own ("\r\n" when its first line has one), else "\n".
std::string ChooseEnding(const std::vector<Line> &lines)
{
    return !lines.empty() && lines.front().ending == "\r\n" ? "\r\n" : "\n";
}

std::string Trim(const std::string &text)
{
    size_t begin = text.find_first_not_of(" \t");
    if (begin == std::string::npos)
        return "";
    size_t end = text.find_last_not_of(" \t");
    return text.substr(begin, end - begin + 1);
}

std::string LowerCase(std::string text)
{
    for (char &character : text) {
        if (character >= 'A' && character <= 'Z')
            character = static_cast<char>(character - 'A' + 'a');
    }
    return text;
}

bool SameName(const std::string &first, const std::string &second)
{
    return LowerCase(Trim(first)) == LowerCase(Trim(second));
}

// What a line says: a section's start, a setting, or nothing (blank or a comment).
struct Parsed {
    bool isSection = false;
    bool isSetting = false;
    std::string name;     // the section's or the setting's
    std::string value;    // the setting's
    std::string comment;  // the comment after it, from its ';' or '#'
};

Parsed Parse(const std::string &line)
{
    Parsed parsed;
    size_t commentStart = line.find_first_of(";#");
    std::string content = Trim(line.substr(0, commentStart));
    if (commentStart != std::string::npos)
        parsed.comment = line.substr(commentStart);
    if (!content.empty() && content.front() == '[') {
        size_t close = content.find(']');
        parsed.isSection = true;
        parsed.name = Trim(content.substr(1, close == std::string::npos ? std::string::npos : close - 1));
        return parsed;
    }
    size_t equals = content.find('=');
    if (equals == std::string::npos)
        return parsed;
    parsed.isSetting = true;
    parsed.name = Trim(content.substr(0, equals));
    parsed.value = Trim(content.substr(equals + 1));
    return parsed;
}

std::string FormatSetting(const std::string &key, const std::string &value, const std::string &comment)
{
    std::string line = value.empty() ? key + " =" : key + " = " + value;
    if (!comment.empty())
        line += " " + comment;
    return line;
}

}  // namespace

std::string SetValue(const std::string &text, const std::string &section, const std::string &key, const std::string &value)
{
    std::vector<Line> lines = SplitLines(text);
    std::string ending = ChooseEnding(lines);
    std::string current;
    bool sectionFound = section.empty();
    bool keyFound = false;
    // Where a new setting goes: after the section's last setting, else right after its start (the file's start for the
    // lines before the first section).
    size_t insertAt = 0;
    for (size_t index = 0; index < lines.size(); index++) {
        Parsed parsed = Parse(lines[index].text);
        if (parsed.isSection) {
            current = parsed.name;
            if (SameName(current, section) && !section.empty()) {
                sectionFound = true;
                insertAt = index + 1;
            }
            continue;
        }
        if (!parsed.isSetting || !SameName(current, section) || (section.empty() && !current.empty()))
            continue;
        insertAt = index + 1;
        if (SameName(parsed.name, key)) {
            lines[index].text = FormatSetting(key, value, parsed.comment);
            keyFound = true;
        }
    }
    if (keyFound)
        return JoinLines(lines);
    if (sectionFound) {
        // The line before the insertion point may be an unfinished last line: give it an ending first.
        if (insertAt > 0 && lines[insertAt - 1].ending.empty())
            lines[insertAt - 1].ending = ending;
        lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(insertAt), Line{FormatSetting(key, value, ""), ending});
        return JoinLines(lines);
    }
    if (!lines.empty() && lines.back().ending.empty())
        lines.back().ending = ending;
    if (!lines.empty() && !Trim(lines.back().text).empty())
        lines.push_back(Line{"", ending});
    lines.push_back(Line{"[" + section + "]", ending});
    lines.push_back(Line{FormatSetting(key, value, ""), ending});
    return JoinLines(lines);
}

std::optional<std::string> GetValue(const std::string &text, const std::string &section, const std::string &key)
{
    std::optional<std::string> found;
    std::string current;
    for (const Line &line : SplitLines(text)) {
        Parsed parsed = Parse(line.text);
        if (parsed.isSection)
            current = parsed.name;
        else if (parsed.isSetting && SameName(current, section) && SameName(parsed.name, key))
            found = parsed.value;
    }
    return found;
}

bool HasSection(const std::string &text, const std::string &section)
{
    for (const Line &line : SplitLines(text)) {
        Parsed parsed = Parse(line.text);
        if (parsed.isSection && SameName(parsed.name, section))
            return true;
    }
    return false;
}

std::string SetExtensionEnabled(const std::string &text, const std::string &name, const std::string &file, bool enabled)
{
    const char *value = enabled ? "yes" : "no";
    if (HasSection(text, name))
        return SetValue(text, name, "enabled", value);
    return SetValue(SetValue(text, name, "extension", file), name, "enabled", value);
}

std::optional<std::string> ReadFile(const char *path, bool missingIsEmpty)
{
    std::FILE *file = std::fopen(path, "rb");
    if (file == nullptr)
        return missingIsEmpty ? std::optional<std::string>(std::string()) : std::nullopt;
    std::string text;
    char buffer[512];
    size_t count = 0;
    while ((count = std::fread(buffer, 1, sizeof(buffer), file)) > 0)
        text.append(buffer, count);
    bool failed = std::ferror(file) != 0;
    std::fclose(file);
    if (failed)
        return std::nullopt;
    return text;
}

bool WriteFile(const char *path, const std::string &text)
{
    std::FILE *file = std::fopen(path, "wb");
    if (file == nullptr)
        return false;
    bool written = std::fwrite(text.data(), 1, text.size(), file) == text.size();
    return std::fclose(file) == 0 && written;
}

}  // namespace dash::settings_file
