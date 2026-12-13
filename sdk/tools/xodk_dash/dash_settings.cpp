// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// xodk_dash.ini (dash_settings.hpp).

#include "dash_settings.hpp"

#include <atomic>
#include <mutex>
#include <xodk/runtime/files/ini.hpp>
#include "activity.hpp"

namespace dash::settings {

namespace ini = xodk::runtime::files::ini;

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
std::atomic<uint32_t> revision{0};  // counts the changes to settings after the first read

void Read()
{
    ini::Document file;
    ini::Result loaded = ini::Document::LoadFile(SETTINGS_PATH, &file);
    if (loaded != ini::Result::FILE_NOT_FOUND) {
        settings = Parse(file);
        return;
    }
    settings = Parse(ini::Document());
    // The dash's folder may be a disc: then the defaults stand without a file.
    if (ini::Document::ParseText(DEFAULT_FILE).SaveFile(SETTINGS_PATH) == ini::Result::SUCCESS)
        Log(LogKind::INFO, "wrote %s with the defaults", SETTINGS_PATH);
}

}  // namespace

DashSettings Get()
{
    std::call_once(readOnce, Read);
    std::lock_guard lock(settingsLock);
    return settings;
}

uint32_t GetRevision()
{
    return revision.load();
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
        ini::Document file;
        if (ini::Document::LoadFile(SETTINGS_PATH, &file) == ini::Result::READ_FAILED)
            return std::string(SETTINGS_PATH) + " could not be read";
        ini::Result result = file.SetValue("", "deploy_folder", "title_folder" + std::to_string(number));
        if (result == ini::Result::SUCCESS)
            result = file.SaveFile(SETTINGS_PATH);
        if (result != ini::Result::SUCCESS)
            return std::string(SETTINGS_PATH) + " could not be written: " + ini::DescribeResult(result);
    }
    std::lock_guard lock(settingsLock);
    settings.deployIndex = index;
    settings.devFolder = settings.titleFolders[index];
    revision++;
    return "";
}

}  // namespace dash::settings
