// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Turning an OXOS extension on or off in oxos_extensions.ini, a section per extension ([name], extension = FILE,
// enabled = yes or no), through XODK's INI documents, which keep every other line as it was. No files, so it is tested
// on the PC (tests/xodk_dash_host).

#pragma once

#include <string>
#include <xodk/runtime/files/ini.hpp>

namespace dash::extension_settings {

// Sets the enabled line of the extension's section to yes or no; when no section names it, one is added at the end with
// extension = file and enabled. false when the names do not fit an INI file.
[[nodiscard]] bool SetExtensionEnabled(xodk::runtime::files::ini::Document *settings, const std::string &name, const std::string &file, bool enabled);

}  // namespace dash::extension_settings
