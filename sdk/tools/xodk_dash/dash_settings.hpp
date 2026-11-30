// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The dash's settings, xodk_dash.ini beside its XBE (D:\xodk_dash.ini): where development builds are deployed. Lines are
// NAME = VALUE; ';' or '#' starts a comment; other names are ignored (extra_folders, from the first version).
//
//     dev_folder = E:\XODK-DEV               each title in a folder of its own, with its default.xbe and its data
//
// A missing file, or a missing line, means this default; the dash writes the file with it when there is none.

#pragma once

#include <string>

namespace dash::settings {

inline constexpr const char *SETTINGS_PATH = "D:\\xodk_dash.ini";
inline constexpr const char *DEFAULT_DEV_FOLDER = "E:\\XODK-DEV";

struct DashSettings {
    std::string devFolder;  // a drive path without a closing backslash, "E:\XODK-DEV"
};

// Reads the settings file (once; later calls give what was read), writing it with the defaults when there is none.
[[nodiscard]] const DashSettings &Get();

// A drive path as the FTP server names it: "E:\XODK-DEV" is "/E/XODK-DEV".
[[nodiscard]] std::string ToFtpPath(const std::string &drivePath);

}  // namespace dash::settings
