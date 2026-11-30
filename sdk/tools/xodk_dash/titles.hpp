// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The titles the dash starts: the development builds in the dev folder (dash_settings.hpp), where XODK's deploy tool puts
// them, each a folder with a default.xbe and its data, newest deploy first, with their names from their XBEs.

#pragma once

#include <cstdint>
#include <ctime>
#include <optional>
#include <string>
#include <vector>

namespace dash::titles {

struct InstalledTitle {
    std::string name;      // the name in the XBE's certificate, else the folder's name
    std::string folder;    // the folder's own name, "demo"
    std::string path;      // the XBE, "E:\XODK-DEV\demo\default.xbe"
    std::string location;  // the folder it is in, "E:\XODK-DEV"
    uint64_t bytes;        // everything in the title's folder
    time_t deployed;       // when its default.xbe was last written (UTC)
};

// The development builds: the dev folder's titles, the newest deploy first.
[[nodiscard]] std::vector<InstalledTitle> FindDevBuilds();

// The title an XBE path names, read from the XBE, or nothing when there is no such XBE.
[[nodiscard]] std::optional<InstalledTitle> DescribeTitle(const std::string &path);

}  // namespace dash::titles
