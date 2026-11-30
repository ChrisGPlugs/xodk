// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// xodk_dash.ini (dash_settings.hpp).

#include "dash_settings.hpp"

#include <cstdio>
#include <mutex>
#include "activity.hpp"

namespace dash::settings {

namespace {

constexpr const char *DEFAULT_FILE =
    "; XODK Dash settings\r\n"
    "; dev_folder: where XODK's deploy tool puts development builds, one folder per title (default.xbe and its data).\r\n"
    "dev_folder = E:\\XODK-DEV\r\n";

std::once_flag readOnce;
DashSettings settings;

std::string Trim(const std::string &text)
{
    size_t begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos)
        return "";
    size_t end = text.find_last_not_of(" \t\r\n");
    return text.substr(begin, end - begin + 1);
}

// A folder as the dash keeps it: forward slashes made backslashes, no closing backslash, the drive letter in upper case.
std::string NormaliseFolder(std::string folder)
{
    for (char &character : folder) {
        if (character == '/')
            character = '\\';
    }
    while (folder.size() > 3 && folder.back() == '\\')
        folder.pop_back();
    if (folder.size() == 3 && folder.back() == '\\')
        folder.pop_back();
    if (!folder.empty() && folder[0] >= 'a' && folder[0] <= 'z')
        folder[0] = static_cast<char>(folder[0] - 'a' + 'A');
    return folder;
}

void Read()
{
    settings.devFolder = DEFAULT_DEV_FOLDER;
    std::FILE *file = std::fopen(SETTINGS_PATH, "r");
    if (file == nullptr) {
        // The dash's folder may be a disc: then the defaults stand without a file.
        std::FILE *written = std::fopen(SETTINGS_PATH, "w");
        if (written != nullptr) {
            std::fputs(DEFAULT_FILE, written);
            std::fclose(written);
            Log(LogKind::INFO, "wrote %s with the defaults", SETTINGS_PATH);
        }
        return;
    }
    char line[512];
    while (std::fgets(line, sizeof(line), file) != nullptr) {
        std::string text = line;
        text = text.substr(0, text.find_first_of(";#"));
        size_t equals = text.find('=');
        if (equals == std::string::npos)
            continue;
        std::string key = Trim(text.substr(0, equals));
        std::string value = Trim(text.substr(equals + 1));
        if (key == "dev_folder" && value.size() >= 2 && value[1] == ':')
            settings.devFolder = NormaliseFolder(value);
    }
    std::fclose(file);
}

}  // namespace

const DashSettings &Get()
{
    std::call_once(readOnce, Read);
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
