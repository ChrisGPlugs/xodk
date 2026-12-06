// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The titles the dash starts: those in the title folders (dash_settings.hpp), each title a folder with its XBEs and
// data. A folder with no XBE of its own (a drive's top folder holds many) is a subfolder: what is in it is read only
// when it is opened, one level at a time, so a title folder as big as a whole drive is never searched whole. The deploy
// folder, where XODK's deploy tool puts development builds, lists the newest deploy first; the others list by folder; a
// folder's XBEs stay together, by file name. Names come from the XBEs.

#pragma once

#include <cstdint>
#include <ctime>
#include <functional>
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
    std::string parent;    // the folder its folder is in: location, or a subfolder of it, "E:\Games\Racing"
    bool inDeployFolder;   // location is the deploy folder
    uint64_t bytes;        // everything in the title's folder (measured in the deploy folder only, else 0)
    time_t deployed;       // when the XBE was last written (UTC)
};

// A folder with no XBE of its own, under a title folder.
struct Subfolder {
    std::string name;      // its own name, "Racing"
    std::string path;      // "E:\Games\Racing"
    std::string parent;    // the folder it is in, "E:\Games"
    std::string location;  // the title folder it is under
    bool inDeployFolder;
};

// A folder whose contents were read, under a title folder: a folder can be under two (E:\\ and E:\\Games), each read
// as it is opened there.
struct ListedFolder {
    std::string path;
    std::string location;
};

// What the title folders hold, as far as it was read: the titles, the subfolders, and the folders whose contents were
// read (each title folder and every opened subfolder).
struct TitleList {
    std::vector<InstalledTitle> titles;
    std::vector<Subfolder> subfolders;
    std::vector<ListedFolder> listedFolders;
};

// Reads what folder (a title folder, or a subfolder under location) holds: its folders with XBEs as titles, the others
// as subfolders, and adds them to list. Only folder and the folders directly in it are read.
void ListFolder(const std::string &folder, const std::string &location, bool deployFolder, TitleList *list);

// Every title folder's titles and subfolders, in the folders' order; a subfolder that isOpen (its title folder, its path)
// says is open is read too, and so on down.
[[nodiscard]] TitleList FindTitles(const std::function<bool(const std::string &location, const std::string &path)> &isOpen);

// Whether list read folder's contents under the title folder location.
[[nodiscard]] bool IsListed(const TitleList &list, const std::string &location, const std::string &folder);

// The list the main thread found last, for the FTP server (SITE TITLES); Publish is the main thread's.
void Publish(const std::vector<InstalledTitle> &titles);
[[nodiscard]] std::vector<InstalledTitle> GetPublished();

// The title an XBE path names, read from the XBE (with its folder's size when measure is set), or nothing when there is
// no such XBE.
[[nodiscard]] std::optional<InstalledTitle> DescribeTitle(const std::string &path, bool measure = true);

}  // namespace dash::titles
