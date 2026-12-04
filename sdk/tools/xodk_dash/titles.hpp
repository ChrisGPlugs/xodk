// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The titles the dash starts: those in the title folders (dash_settings.hpp), each title a folder in one of them with
// its XBEs and data. The deploy folder, where XODK's deploy tool puts development builds, lists the newest deploy first;
// the others list by folder; a folder's XBEs stay together, by file name. Names come from the XBEs.

#pragma once

#include <cstdint>
#include <ctime>
#include <optional>
#include <string>
#include <vector>

namespace dash::titles {

struct InstalledTitle {
    std::string name;      // the name in the XBE's certificate, else the folder's name
    std::string certificateName;  // the name in the XBE's certificate, empty when it names none
    std::string folder;    // the title's folder's own name, "demo"
    std::string file;      // the XBE's file name, "default.xbe"
    std::string path;      // the XBE, "E:\XODK-DEV\demo\default.xbe"
    std::string location;  // the title folder it is in, "E:\XODK-DEV"
    bool inDeployFolder;   // location is the deploy folder
    uint64_t bytes;        // everything in the title's folder (measured in the deploy folder only, else 0)
    time_t deployed;       // when the XBE was last written (UTC)
};

// Every title folder's titles, in the folders' order.
[[nodiscard]] std::vector<InstalledTitle> FindTitles();

// The list the main thread found last, for the FTP server (SITE TITLES); Publish is the main thread's.
void Publish(const std::vector<InstalledTitle> &titles);
[[nodiscard]] std::vector<InstalledTitle> GetPublished();

// The title an XBE path names, read from the XBE (with its folder's size when measure is set), or nothing when there is
// no such XBE.
[[nodiscard]] std::optional<InstalledTitle> DescribeTitle(const std::string &path, bool measure = true);

}  // namespace dash::titles
