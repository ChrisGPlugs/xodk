// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Turning an OXOS extension on or off in oxos_extensions.ini (extension_settings.hpp).

#include "extension_settings.hpp"

namespace dash::extension_settings {

using xodk::runtime::files::ini::Result;

bool SetExtensionEnabled(xodk::runtime::files::ini::Document *settings, const std::string &name, const std::string &file, bool enabled)
{
    if (!settings->HasSection(name) && settings->SetValue(name, "extension", file) != Result::SUCCESS)
        return false;
    return settings->SetBoolValue(name, "enabled", enabled) == Result::SUCCESS;
}

}  // namespace dash::extension_settings
