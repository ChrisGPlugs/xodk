// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Changing one setting in an OXOS settings file (oxos_extensions.ini, an extension's own .ini) without disturbing the
// rest: every other line, comment, blank line and line ending stays as it was. The files are NAME = VALUE lines, ';' or
// '#' starts a comment, and [NAME] starts a section; names are compared without regard to case or the spaces around
// them. The text functions work on the file's contents, so they are tested on the PC (tests/xodk_dash_host).

#pragma once

#include <optional>
#include <string>

namespace dash::settings_file {

// text with key set to value in section (empty: the lines before the first section). An existing key line is
// rewritten as "key = value", keeping a comment after it; else the line goes after the section's last setting, or, when
// there is no such section, the section is added at the end with it.
[[nodiscard]] std::string SetValue(const std::string &text, const std::string &section, const std::string &key, const std::string &value);

// The value of key in section, when a line sets it.
[[nodiscard]] std::optional<std::string> GetValue(const std::string &text, const std::string &section, const std::string &key);

// Whether text has a section called section.
[[nodiscard]] bool HasSection(const std::string &text, const std::string &section);

// An extension turned on or off in oxos_extensions.ini's text: its section's enabled line set to yes or no; when no
// section names it, one is added at the end with extension = file and enabled.
[[nodiscard]] std::string SetExtensionEnabled(const std::string &text, const std::string &name, const std::string &file, bool enabled);

// The whole file, or nothing when it cannot be read; a file that is not there reads as empty when missingIsEmpty.
[[nodiscard]] std::optional<std::string> ReadFile(const char *path, bool missingIsEmpty);

// Writes text as the whole file; false when it could not be written completely.
[[nodiscard]] bool WriteFile(const char *path, const std::string &text);

}  // namespace dash::settings_file
