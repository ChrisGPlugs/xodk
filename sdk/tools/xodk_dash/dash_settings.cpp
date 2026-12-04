// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// xodk_dash.ini (dash_settings.hpp).

#include "dash_settings.hpp"

#include <cstdio>
#include <mutex>
#include "activity.hpp"
#include "settings_file.hpp"

namespace dash::settings {

namespace {

constexpr const char *DEFAULT_FILE =
    "; XODK Dash settings\r\n"
    "; title_folder1, title_folder2, ...: folders of titles the TITLES tab lists, each title in a folder of its own (its\r\n"
    "; XBEs and data).\r\n"
    "; deploy_folder: the title folder XODK's deploy tool puts development builds in.\r\n"
    "title_folder1 = E:\\XODK-DEV\r\n"
    "deploy_folder = title_folder1\r\n";

std::once_flag readOnce;
std::mutex settingsLock;
DashSettings settings;

std::string ReadText()
{
    std::FILE *file = std::fopen(SETTINGS_PATH, "rb");
    if (file == nullptr)
        return "";
    std::string text;
    char buffer[512];
    size_t count = 0;
    while ((count = std::fread(buffer, 1, sizeof(buffer), file)) > 0)
        text.append(buffer, count);
    std::fclose(file);
    return text;
}

void Read()
{
    std::FILE *file = std::fopen(SETTINGS_PATH, "rb");
    if (file != nullptr) {
        std::fclose(file);
        settings = Parse(ReadText());
        return;
    }
    settings = Parse("");
    // The dash's folder may be a disc: then the defaults stand without a file.
    std::FILE *written = std::fopen(SETTINGS_PATH, "wb");
    if (written != nullptr) {
        std::fputs(DEFAULT_FILE, written);
        std::fclose(written);
        Log(LogKind::INFO, "wrote %s with the defaults", SETTINGS_PATH);
    }
}

}  // namespace

DashSettings Get()
{
    std::call_once(readOnce, Read);
    std::lock_guard lock(settingsLock);
    return settings;
}

std::string SetDeployFolder(const std::string &folder)
{
    DashSettings now = Get();
    size_t index = 0;
    while (index < now.titleFolders.size() && !IsSameFolder(now.titleFolders[index], folder))
        index++;
    if (index == now.titleFolders.size())
        return "not a title folder: " + folder;
    // A file from the first versions names its one folder dev_folder: that is already the deploy folder.
    int number = now.titleFolderNumbers[index];
    if (number != 0) {
        std::string text = settings_file::SetValue(ReadText(), "", "deploy_folder", "title_folder" + std::to_string(number));
        if (!settings_file::WriteFile(SETTINGS_PATH, text))
            return std::string(SETTINGS_PATH) + " could not be written";
    }
    std::lock_guard lock(settingsLock);
    settings.deployIndex = index;
    settings.devFolder = settings.titleFolders[index];
    return "";
}

}  // namespace dash::settings
