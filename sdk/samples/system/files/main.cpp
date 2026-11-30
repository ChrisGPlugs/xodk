// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2019-2021 Stefan Schmidt
// SPDX-FileCopyrightText: 2019 Lucas Eriksson
// SPDX-FileCopyrightText: 2026 XODK contributors

// Files: the console's drives and files. Maps every hard disk partition the kernel can read to its usual letter (C:,
// E:, the X:/Y:/Z: caches, and F: and G: where the disk has them) with console::storage::MountHardDiskDrives, lists
// each mapped drive with its file system (FATX, or exFAT on an OXOS disk) and its free and total space, lists the
// folders and files at the top of C: with their sizes, then writes a text file with the C library's stdio and
// reads it back, as a title on a desktop would. The file goes into the title's folder of saves on E: (E:\UDATA\<title
// ID>\, console::saves): D:, the title's own folder, is read-only when the title runs from a disc.

#include <chrono>
#include <cstdio>
#include <optional>
#include <xodk.hpp>
#include <string>
#include <thread>
#include <vector>

using namespace xodk;
using debug::screen::Print;
using console::storage::DirectoryEntry;
using console::storage::ListResult;

namespace {

// Shows message and ends the title after five seconds.
int Fail(const char *message)
{
    Print("%s\n", message);
    std::this_thread::sleep_for(std::chrono::seconds(5));
    return 1;
}

void ListDrives()
{
    Print("Drive  File system  Free / total\n");
    bool exfat = false;
    for (char letter : console::storage::GetMountedDriveLetters()) {
        char drive[3] = {letter, ':', '\0'};
        std::string fileSystem = console::storage::GetFileSystemName(drive);
        exfat = exfat || fileSystem == "exFAT";
        std::optional<console::storage::DriveSpace> space = console::storage::GetDriveSpace(drive);
        if (space)
            Print("%s     %-11s  %6.1f / %6.1f GB\n", drive, fileSystem.empty() ? "?" : fileSystem.c_str(),
                  static_cast<double>(space->freeBytes) / 1e9, static_cast<double>(space->totalBytes) / 1e9);
        else
            Print("%s     %-11s  -\n", drive, fileSystem.empty() ? "?" : fileSystem.c_str());
    }
    if (exfat)
        Print("On an exFAT disk C:, E: and F: are folders of one volume and share its space.\n");
    Print("\n");
}

void ListTopOfC()
{
    Print("C:\\ holds:\n");
    std::vector<DirectoryEntry> entries;
    ListResult listed = console::storage::ListDirectory("C:\\", &entries);
    for (const DirectoryEntry &entry : entries) {
        if (entry.isDirectory)
            Print("  folder  %s\n", entry.name.c_str());
        else
            Print("  file    %s (%llu bytes)\n", entry.name.c_str(), static_cast<unsigned long long>(entry.size));
    }
    if (listed != ListResult::SUCCESS)
        Print("  listing failed: %s\n", console::storage::DescribeListResult(listed));
    Print("\n");
}

// Writes a line into a file in the title's folder of saves and reads it back.
void WriteAndReadBack()
{
    std::string folder;
    console::saves::SaveResult prepared = console::saves::PrepareTitleFolder(&folder);
    if (prepared != console::saves::SaveResult::SUCCESS) {
        Print("No title folder on E:: %s\n", console::saves::DescribeSaveResult(prepared));
        return;
    }
    std::string path = folder + "files_sample.txt";
    const char *notePath = path.c_str();
    std::FILE *note = std::fopen(notePath, "w");
    if (note == nullptr || std::fputs("Written by the files sample.\n", note) < 0) {
        Print("Could not write %s\n", notePath);
        if (note != nullptr)
            std::fclose(note);
        return;
    }
    std::fclose(note);
    char line[64] = {};
    note = std::fopen(notePath, "r");
    if (note != nullptr && std::fgets(line, sizeof(line), note) != nullptr)
        Print("%s says: %s", notePath, line);
    else
        Print("Could not read %s back\n", notePath);
    if (note != nullptr)
        std::fclose(note);
}

}  // namespace

int main()
{
    if (!graphics::video::SetMode(640, 480, 32, graphics::video::DEFAULT_REFRESH_HZ))
        return 1;
    if (console::storage::MountHardDiskDrives().empty())
        return Fail("No hard disk partition could be mapped");
    ListDrives();
    ListTopOfC();
    WriteAndReadBack();
    Print("\nDone.\n");
    for (;;)
        std::this_thread::sleep_for(std::chrono::seconds(2));
}
