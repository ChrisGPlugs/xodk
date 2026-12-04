// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// xodk_dash.ini's text read into settings (dash_settings.hpp); no files, so it is tested on the PC
// (tests/xodk_dash_host).

#include "dash_settings.hpp"

#include <cstdlib>

namespace dash::settings {

namespace {

std::string Trim(const std::string &text)
{
    size_t begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos)
        return "";
    size_t end = text.find_last_not_of(" \t\r\n");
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

}  // namespace

bool DashSettings::IsDeployFolder(const std::string &folder) const
{
    return deployIndex < titleFolders.size() && IsSameFolder(titleFolders[deployIndex], folder);
}

bool IsSameFolder(const std::string &first, const std::string &second)
{
    return LowerCase(NormaliseFolder(first)) == LowerCase(NormaliseFolder(second));
}

DashSettings Parse(const std::string &text)
{
    std::string numbered[MOST_TITLE_FOLDERS];
    std::string devFolder;
    std::string deploy;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        std::string line = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
        start = end == std::string::npos ? text.size() : end + 1;
        line = line.substr(0, line.find_first_of(";#"));
        size_t equals = line.find('=');
        if (equals == std::string::npos)
            continue;
        std::string key = LowerCase(Trim(line.substr(0, equals)));
        std::string value = Trim(line.substr(equals + 1));
        if (key == "dev_folder" && IsDrivePath(value)) {
            devFolder = NormaliseFolder(value);
        } else if (key == "deploy_folder") {
            deploy = value;
        } else if (key.rfind("title_folder", 0) == 0 && IsDrivePath(value)) {
            int number = std::atoi(key.c_str() + 12);
            if (number >= 1 && number <= MOST_TITLE_FOLDERS && key == "title_folder" + std::to_string(number))
                numbered[number - 1] = NormaliseFolder(value);
        }
    }
    DashSettings settings;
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
