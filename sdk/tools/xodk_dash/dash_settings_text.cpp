// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// xodk_dash.ini's document read into settings (dash_settings.hpp); no files, so it is tested on the PC
// (tests/xodk_dash_host).

#include "dash_settings.hpp"

#include <cstdlib>

namespace dash::settings {

namespace {

std::string LowerCase(std::string text)
{
    for (char &character : text) {
        if (character >= 'A' && character <= 'Z')
            character = static_cast<char>(character - 'A' + 'a');
    }
    return text;
}

// A folder as the dash keeps it: forward slashes made backslashes, no closing backslash, the drive letter in upper case.
std::string NormaliseFolder(std::string folder)
{
    for (char &character : folder) {
        if (character == '/')
            character = '\\';
    }
    while (folder.size() > 2 && folder.back() == '\\')
        folder.pop_back();
    if (!folder.empty() && folder[0] >= 'a' && folder[0] <= 'z')
        folder[0] = static_cast<char>(folder[0] - 'a' + 'A');
    return folder;
}

bool IsDrivePath(const std::string &value)
{
    return value.size() >= 2 && value[1] == ':';
}

// A whole number from first to last in text, or -1.
long ReadNumber(const std::string &text, long first, long last)
{
    if (text.empty() || text.size() > 5 || text.find_first_not_of("0123456789") != std::string::npos)
        return -1;
    long number = std::atol(text.c_str());
    return number >= first && number <= last ? number : -1;
}

// "FIRST-LAST" as two ports (FIRST up to LAST), or false.
bool ReadPortRange(const std::string &text, uint16_t *first, uint16_t *last)
{
    size_t dash = text.find('-');
    if (dash == std::string::npos)
        return false;
    long low = ReadNumber(text.substr(0, dash), 1, 65535);
    long high = ReadNumber(text.substr(dash + 1), 1, 65535);
    if (low < 0 || high < low)
        return false;
    *first = static_cast<uint16_t>(low);
    *last = static_cast<uint16_t>(high);
    return true;
}

// Whether text is an IPv4 address as four numbers (192.0.2.10).
bool IsIpv4Address(const std::string &text)
{
    size_t start = 0;
    for (int part = 0; part < 4; part++) {
        size_t end = part < 3 ? text.find('.', start) : text.size();
        if (end == std::string::npos || ReadNumber(text.substr(start, end - start), 0, 255) < 0)
            return false;
        start = end + 1;
    }
    return true;
}

}  // namespace

bool DashSettings::IsDeployFolder(const std::string &folder) const
{
    return deployIndex < titleFolders.size() && IsSameFolder(titleFolders[deployIndex], folder);
}

bool IsSameFolder(const std::string &first, const std::string &second)
{
    return LowerCase(NormaliseFolder(first)) == LowerCase(NormaliseFolder(second));
}

DashSettings Parse(const xodk::runtime::files::ini::Document &file)
{
    std::string numbered[MOST_TITLE_FOLDERS];
    std::string devFolder;
    std::string deploy;
    DashSettings settings;
    for (const std::string &name : file.ListKeyNames("")) {
        std::string key = LowerCase(name);
        std::string value = file.GetStringValue("", name, "");
        if (key == "dev_folder" && IsDrivePath(value)) {
            devFolder = NormaliseFolder(value);
        } else if (key == "deploy_folder") {
            deploy = value;
        } else if (key == "ftp_passive_ports") {
            if (!ReadPortRange(value, &settings.ftpPassiveFirstPort, &settings.ftpPassiveLastPort)) {
                settings.ftpPassiveFirstPort = 0;
                settings.ftpPassiveLastPort = 0;
            }
        } else if (key == "ftp_passive_address") {
            settings.ftpPassiveAddress = IsIpv4Address(value) ? value : "";
        } else if (key.rfind("title_folder", 0) == 0 && IsDrivePath(value)) {
            int number = std::atoi(key.c_str() + 12);
            if (number >= 1 && number <= MOST_TITLE_FOLDERS && key == "title_folder" + std::to_string(number))
                numbered[number - 1] = NormaliseFolder(value);
        }
    }
    for (int index = 0; index < MOST_TITLE_FOLDERS; index++) {
        if (numbered[index].empty())
            continue;
        settings.titleFolders.push_back(numbered[index]);
        settings.titleFolderNumbers.push_back(index + 1);
    }
    if (settings.titleFolders.empty()) {
        settings.titleFolders.push_back(devFolder.empty() ? DEFAULT_DEV_FOLDER : devFolder);
        settings.titleFolderNumbers.push_back(0);
    }
    // deploy_folder names a title folder by its key (title_folder2) or by its path.
    std::string named = LowerCase(deploy);
    if (named.rfind("title_folder", 0) == 0) {
        int number = std::atoi(named.c_str() + 12);
        if (number >= 1 && number <= MOST_TITLE_FOLDERS && !numbered[number - 1].empty())
            deploy = numbered[number - 1];
    }
    for (size_t index = 0; index < settings.titleFolders.size(); index++) {
        if (IsDrivePath(deploy) && IsSameFolder(settings.titleFolders[index], deploy))
            settings.deployIndex = index;
    }
    settings.devFolder = settings.titleFolders[settings.deployIndex];
    return settings;
}

std::string ToFtpPath(const std::string &drivePath)
{
    if (drivePath.size() < 2 || drivePath[1] != ':')
        return drivePath;
    std::string path = "/" + drivePath.substr(0, 1);
    for (size_t index = 2; index < drivePath.size(); index++)
        path += drivePath[index] == '\\' ? '/' : drivePath[index];
    while (path.size() > 2 && path.back() == '/')
        path.pop_back();
    return path;
}

}  // namespace dash::settings
