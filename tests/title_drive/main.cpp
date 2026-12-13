// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// D:, the title's own folder (src/console/storage/drives.cpp MountTitleDrive), for a title started from the hard disk.
// Started from the disc, the test checks that D: reads its disc, copies itself and two probe files (one in a subfolder)
// to E:\xodk_title_drive_test and starts that copy. The copy, started from the hard disk, checks that the start-up
// replaced the D: it found with its own link to the copy's folder and that D: reads both probes (their folders not
// opened since the launch, as at a cold boot), then removes the probes and their folders. The old link form, the folder
// with its last '\' kept, is tried first and printed for information. Each check prints "title_drive: PASS ..." or
// "title_drive: FAIL ..." to the debug output.

#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <xodk.hpp>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include "test_status.hpp"

namespace storage = xodk::console::storage;
namespace status = tests::status;

namespace {

int failures = 0;

void Report(bool passed, const char *check, const std::string &detail)
{
    if (!passed)
        failures++;
    status::Report(passed ? status::Verdict::PASS : status::Verdict::FAIL, "title_drive: %s %s %s\n", passed ? "PASS" : "FAIL", check,
                   detail.c_str());
}

// Whether path opens and its first line is expected.
bool ReadsLine(const std::string &path, const std::string &expected)
{
    FILE *file = std::fopen(path.c_str(), "rb");
    if (file == nullptr)
        return false;
    char line[64] = {};
    bool read = std::fgets(line, sizeof(line), file) != nullptr;
    std::fclose(file);
    return read && expected == line;
}

// Copies the file source to destination; returns whether all of it was written.
bool CopyFile(const std::string &source, const std::string &destination)
{
    FILE *input = std::fopen(source.c_str(), "rb");
    if (input == nullptr)
        return false;
    FILE *output = std::fopen(destination.c_str(), "wb");
    bool copied = output != nullptr;
    std::vector<char> block(64 * 1024);
    while (copied) {
        size_t got = std::fread(block.data(), 1, block.size(), input);
        if (got == 0)
            break;
        copied = std::fwrite(block.data(), 1, got, output) == got;
    }
    std::fclose(input);
    if (output != nullptr)
        std::fclose(output);
    return copied;
}

// Writes text to path; returns whether it was written.
bool WriteText(const std::string &path, const char *text)
{
    FILE *file = std::fopen(path.c_str(), "wb");
    bool written = file != nullptr && std::fputs(text, file) >= 0;
    if (file != nullptr)
        std::fclose(file);
    return written;
}

// The partition E: is, the copy's folder on it, the probes' text, and the launch data the copy is started with.
constexpr char PARTITION[] = "\\Device\\Harddisk0\\Partition1";
constexpr char FOLDER_NAME[] = "xodk_title_drive_test";
constexpr char PROBE_TEXT[] = "probe";
constexpr char FROM_HARD_DISK[] = "title_drive from the hard disk";

// The copy's folder through the temporary drive T:, which the caller links to PARTITION.
std::string CopyFolder()
{
    return std::string("T:\\") + FOLDER_NAME;
}

// --- From the disc

// Checks D:, sets up the copy and starts it; returns only when that failed.
void SetUpCopy()
{
    Report(ReadsLine("D:\\probe.txt", PROBE_TEXT), "D: is the disc", storage::DescribeTitleDrive());
    if (!storage::MountDrive('T', PARTITION)) {
        Report(false, "partition link", PARTITION);
        return;
    }
    const std::string folder = CopyFolder();
    static_cast<void>(mkdir(folder.c_str(), 0777));
    static_cast<void>(mkdir((folder + "\\sub").c_str(), 0777));
    bool written = WriteText(folder + "\\probe.txt", PROBE_TEXT) && WriteText(folder + "\\sub\\probe.txt", PROBE_TEXT)
                   && CopyFile("D:\\default.xbe", folder + "\\default.xbe");
    static_cast<void>(storage::UnmountDrive('T'));
    Report(written, "copy written", folder);
    if (!written)
        return;
    const std::string image = std::string(PARTITION) + "\\" + FOLDER_NAME + "\\default.xbe";
    std::array<uint8_t, xodk::title::LAUNCH_DATA_BYTES> data{};
    std::memcpy(data.data(), FROM_HARD_DISK, sizeof(FROM_HARD_DISK));
    std::printf("title_drive: starting the copy %s\n", image.c_str());
    Report(xodk::title::LaunchTitle(image.c_str(), data.data()), "start the copy", "LaunchTitle returned");
}

// --- From the hard disk

// Links letter to target and reads the probes through it; returns whether both were read, with the detail.
bool ReadsThroughLink(char letter, const std::string &target, std::string &detail)
{
    if (!storage::MountDrive(letter, target.c_str())) {
        detail = target + ": not linked";
        return false;
    }
    const std::string drive = std::string(1, letter) + ":\\";
    bool inFolder = ReadsLine(drive + "probe.txt", PROBE_TEXT);
    bool inSubfolder = ReadsLine(drive + "sub\\probe.txt", PROBE_TEXT);
    detail = target + ": probe " + (inFolder ? "read" : "not read") + ", sub\\probe " + (inSubfolder ? "read" : "not read");
    static_cast<void>(storage::UnmountDrive(letter));
    return inFolder && inSubfolder;
}

void CheckFromHardDisk()
{
    const std::string target = std::string(PARTITION) + "\\" + FOLDER_NAME;
    // The old form first, while the folders have not been opened since the launch. For information: not counted.
    std::string detail;
    bool read = ReadsThroughLink('Z', target + "\\", detail);
    std::printf("title_drive: INFO link with the folder's last separator: %s (%s)\n", read ? "both read" : "not both read", detail.c_str());

    const std::string drive = storage::DescribeTitleDrive();
    Report(drive == "D: is " + target + " (replaced the D: found)", "D: replaced by the start-up's own link", drive);
    bool inFolder = ReadsLine("D:\\probe.txt", PROBE_TEXT);
    bool inSubfolder = ReadsLine("D:\\sub\\probe.txt", PROBE_TEXT);
    Report(inFolder && inSubfolder, "D: reads the title's folder and its subfolder",
           std::string("probe ") + (inFolder ? "read" : "not read") + ", sub\\probe " + (inSubfolder ? "read" : "not read"));

    // The probes and their folders go; the running image stays (it may not be deleted while it runs).
    if (storage::MountDrive('T', PARTITION)) {
        const std::string folder = CopyFolder();
        static_cast<void>(unlink((folder + "\\sub\\probe.txt").c_str()));
        static_cast<void>(rmdir((folder + "\\sub").c_str()));
        static_cast<void>(unlink((folder + "\\probe.txt").c_str()));
        static_cast<void>(storage::UnmountDrive('T'));
    }
}

}  // namespace

int main()
{
    const uint8_t *launchData = nullptr;
    bool fromHardDisk = xodk::title::GetLaunchData(&launchData) == xodk::title::LaunchKind::BY_TITLE && launchData != nullptr
                        && std::memcmp(launchData, FROM_HARD_DISK, sizeof(FROM_HARD_DISK)) == 0;
    status::Start("title_drive", 1);
    if (fromHardDisk) {
        status::Begin("D: of a title started from the hard disk");
        CheckFromHardDisk();
        std::printf("title_drive: %s (%d failures, from the hard disk)\n", failures == 0 ? "ALL PASS" : "DONE", failures);
    } else {
        status::Begin("D: of a title started from the disc");
        SetUpCopy();
        std::printf("title_drive: DONE (%d failures, from the disc; the copy did not start)\n", failures);
    }
    status::Finish();
    for (;;)
        std::this_thread::sleep_for(std::chrono::seconds(1));
}
