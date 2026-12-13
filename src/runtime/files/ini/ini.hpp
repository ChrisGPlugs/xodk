// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// INI settings files, read and changed without disturbing what a person wrote in them: a file loaded and saved
// unchanged is the same bytes, and an edit changes only the lines it touches. Comments, blank lines, the order of
// sections and keys, keys and lines the caller never asks about, the line endings (CRLF or LF) and a UTF-8 byte order
// mark all stay. The C API is <xodk/runtime/files/ini.h>.
//
//     [section]                   starts a section; the keys before the first one are the top section ("")
//     key = value                 the value is everything after the first '=', without the spaces around it
//     launch = D:\a.xbe >> E:\b   so values may hold '=', spaces, backslashes and '>>'
//     enabled = yes ; a note      ';' after a space or tab starts a comment, so "a;b" is a value
//     ; a comment                 ';' or '#' at the start of a line makes it a comment
//
// Section and key names are compared without regard to case or the spaces around them. A key may appear more than once
// (GetAllValues reads every one). New lines take the file's line ending (its first line's; LF in a new file); a new key
// goes after its section's last key, a new section at the end of the file. Saving writes a temporary file and renames
// it over the old one, so a power cut never leaves half a file.
//
//     ini::Document settings;
//     if (ini::Document::LoadFile("E:\\settings.ini", &settings) == ini::Result::SUCCESS) {
//         bool music = settings.GetBoolValue("audio", "music", true);
//         if (settings.SetBoolValue("audio", "music", !music) == ini::Result::SUCCESS)
//             static_cast<void>(settings.SaveFile("E:\\settings.ini"));
//     }
//
// A Document is not shared between threads without a lock. Built for the PC as well, for the host tests.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace xodk::runtime::files::ini {

enum class Result : uint8_t {
    SUCCESS,
    FILE_NOT_FOUND,  // LoadFile: there is no file (or folder) at that path
    READ_FAILED,     // LoadFile: the file is there but could not be read
    WRITE_FAILED,    // SaveFile: the file could not be written; the old one is unchanged
    INVALID_NAME,    // a section or key name the file could not hold (below), or a file name longer than FATX allows
    INVALID_VALUE,   // a value with a line break, a ';' after a space, or spaces at either end: it would not read back the same
};

[[nodiscard]] const char *DescribeResult(Result result);

// One key and its value, for ReplaceSectionKeys.
struct Setting {
    std::string key;
    std::string value;
};

// A settings file's lines in memory. Names: a section name has no '[', ']' or line break; a key name is not empty and has
// no '=' or line break and does not start with ';', '#' or '['; neither starts or ends with a space or tab. "" is the
// top section.
class Document {
public:
    // --- Loading and saving

    // The document text holds (never fails: lines it cannot make sense of are kept and ignored).
    [[nodiscard]] static Document ParseText(std::string_view text);

    // Reads the file at path into document (an empty document when it fails).
    [[nodiscard]] static Result LoadFile(const char *path, Document *document);

    // Writes the document as the file at path, through a temporary file renamed over it (safe_save.hpp).
    [[nodiscard]] Result SaveFile(const char *path) const;

    // The document as text: the bytes it was parsed from when nothing changed.
    [[nodiscard]] std::string WriteText() const;

    // --- Sections

    // The sections' names as the file spells them, once each, in the order they first appear; the top section is not
    // in the list.
    [[nodiscard]] std::vector<std::string> ListSectionNames() const;

    // Whether the file has a section of that name; the top section ("") is always there.
    [[nodiscard]] bool HasSection(std::string_view section) const;

    // Adds an empty section at the end of the file; nothing when it is there already.
    [[nodiscard]] Result AddSection(std::string_view section);

    // Removes a section: its line, its keys and the comments among them; the top section loses its keys. False when
    // there was nothing to remove.
    [[nodiscard]] bool RemoveSection(std::string_view section);

    // Makes settings the section's keys, in their order, where its first key was (the comments among them stay); the
    // section is added when it is not there. Nothing changes when one of the names or values is invalid.
    [[nodiscard]] Result ReplaceSectionKeys(std::string_view section, std::span<const Setting> settings);

    // --- Keys

    // The section's keys as the file spells them, in order, a key that appears twice listed twice.
    [[nodiscard]] std::vector<std::string> ListKeyNames(std::string_view section) const;

    // Whether the section has the key.
    [[nodiscard]] bool HasKey(std::string_view section, std::string_view key) const;

    // Adds a key line after the section's last key, even when the key is there already (the section is added when it is
    // not there).
    [[nodiscard]] Result AddKey(std::string_view section, std::string_view key, std::string_view value);

    // Removes every line of the key from the section. False when there was none.
    [[nodiscard]] bool RemoveKey(std::string_view section, std::string_view key);

    // --- Values

    // The value of the key's first line in the section, when there is one.
    [[nodiscard]] std::optional<std::string> GetValue(std::string_view section, std::string_view key) const;

    // The values of every line of the key in the section, in order.
    [[nodiscard]] std::vector<std::string> GetAllValues(std::string_view section, std::string_view key) const;

    // The key's value, or fallback when the key is not there.
    [[nodiscard]] std::string GetStringValue(std::string_view section, std::string_view key, std::string_view fallback) const;

    // The key's value read as yes/no, true/false, on/off or 1/0 in any case, or fallback when it is none of these or the
    // key is not there.
    [[nodiscard]] bool GetBoolValue(std::string_view section, std::string_view key, bool fallback) const;

    // The key's value read as a decimal or 0x hexadecimal integer, with an optional sign, or fallback when it is not one
    // (other characters, out of range) or the key is not there.
    [[nodiscard]] int64_t GetIntegerValue(std::string_view section, std::string_view key, int64_t fallback) const;

    // Sets the value of the key's first line in the section, keeping the rest of the line (the key's spelling, the
    // spaces, a comment after the value); adds the key as AddKey does when it is not there.
    [[nodiscard]] Result SetValue(std::string_view section, std::string_view key, std::string_view value);

    // SetValue with "yes" or "no".
    [[nodiscard]] Result SetBoolValue(std::string_view section, std::string_view key, bool value);

    // SetValue with value in decimal.
    [[nodiscard]] Result SetIntegerValue(std::string_view section, std::string_view key, int64_t value);

private:
    // One line: its text and its ending ("\n", "\r\n", or none for an unfinished last line).
    struct Line {
        std::string text;
        std::string ending;
    };

    std::vector<Line> lines;
    bool byteOrderMark = false;  // the text started with UTF-8's byte order mark (kept, not in lines)

    // Where a new key line of the section goes, or lines.size() + 1 when the section is not there.
    [[nodiscard]] size_t FindNewKeyPosition(std::string_view section) const;

    // The ending new lines take.
    [[nodiscard]] std::string ChooseEnding() const;

    // Inserts a line at position, finishing the line before it first when it has no ending.
    void InsertLine(size_t position, std::string text);

    // Appends the section's line at the end, after a blank line when the file does not end with one.
    void AppendSectionLine(std::string_view section);
};

}  // namespace xodk::runtime::files::ini
