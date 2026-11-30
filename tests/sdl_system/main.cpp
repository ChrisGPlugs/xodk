// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// SDL's platform and system services on the console: the platform name and the 64-bit print formats, threads (SDL's own
// audio and timer threads among them) with the image's default stack, file operations that replace and report errors,
// the locale and date formats from the console's settings, the power state and the memory size; and what the console
// reports through xodk::console and xodk::graphics::video beside SDL: the kernel's version, a drive's free and total
// space (and SDL's user storage's space remaining), deleting a save, the region's, TV standard's and AV pack's names
// and the time zone. Each check prints "sdl_system: PASS ..." or "sdl_system: FAIL ..." to the debug output; the status
// screen (tests/common/test_status.hpp) shows the progress.

#include <SDL3/SDL.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <xodk.h>
#include <xodk.hpp>
#include <string>
#include <vector>

#include "test_status.hpp"

namespace status = tests::status;

namespace {

int failures = 0;

void Report(bool passed, const char *check, const std::string &detail)
{
    if (!passed)
        failures++;
    status::Report(passed ? status::Verdict::PASS : status::Verdict::FAIL, "sdl_system: %s %s %s\n", passed ? "PASS" : "FAIL", check, detail.c_str());
}

// --- The platform

void TestPlatform()
{
    const char *platform = SDL_GetPlatform();
    Report(std::strcmp(platform, "Xbox") == 0, "platform", platform);

    char sdlText[64];
    SDL_snprintf(sdlText, sizeof(sdlText), "%" SDL_PRIs64 " %" SDL_PRIu64 " %" SDL_PRIx64, static_cast<Sint64>(-1234567890123LL),
                 static_cast<Uint64>(18446744073709551615ULL), static_cast<Uint64>(0x123456789ABCULL));
    char cText[64];
    std::snprintf(cText, sizeof(cText), "%" SDL_PRIs64 " %" SDL_PRIu64 " %" SDL_PRIx64, static_cast<Sint64>(-1234567890123LL),
                  static_cast<Uint64>(18446744073709551615ULL), static_cast<Uint64>(0x123456789ABCULL));
    const char *expected = "-1234567890123 18446744073709551615 123456789abc";
    Report(std::strcmp(sdlText, expected) == 0 && std::strcmp(cText, expected) == 0, "64-bit formats",
           std::string(sdlText) + " / " + cText);
}

// --- Threads with the default stack

// The bytes each level of DeepRecursion puts on the stack, and the levels: 512 KB in all, far beyond a few pages.
constexpr int RECURSION_FRAME_BYTES = 2048;
constexpr int RECURSION_LEVELS = 256;

// Recurses levels deep with a frame of RECURSION_FRAME_BYTES each, which the compiler cannot fold away.
[[gnu::noinline]] int DeepRecursion(int levels)
{
    volatile char frame[RECURSION_FRAME_BYTES];
    frame[0] = static_cast<char>(levels);
    frame[RECURSION_FRAME_BYTES - 1] = static_cast<char>(levels);
    if (levels == 0)
        return frame[0];
    return DeepRecursion(levels - 1) + frame[RECURSION_FRAME_BYTES - 1] - frame[0] + 1;
}

int RunDeepRecursion(void *)
{
    return DeepRecursion(RECURSION_LEVELS);
}

// Set by the timer and audio callbacks once their deep recursion has returned.
std::atomic<int> timerRecursionResult{-1};
std::atomic<int> audioRecursionResult{-1};

Uint32 RecurseInTimer(void *, SDL_TimerID, Uint32)
{
    timerRecursionResult = DeepRecursion(RECURSION_LEVELS);
    return 0;
}

void RecurseInAudio(void *, SDL_AudioStream *stream, int additionalBytes, int)
{
    if (audioRecursionResult < 0)
        audioRecursionResult = DeepRecursion(RECURSION_LEVELS);
    static Uint8 silence[4096] = {};
    while (additionalBytes > 0) {
        int bytes = additionalBytes < static_cast<int>(sizeof(silence)) ? additionalBytes : static_cast<int>(sizeof(silence));
        SDL_PutAudioStreamData(stream, silence, bytes);
        additionalBytes -= bytes;
    }
}

// Waits up to a second for result to be set.
bool WaitForResult(const std::atomic<int> &result)
{
    for (int waited = 0; waited < 100 && result < 0; waited++)
        SDL_Delay(10);
    return result >= 0;
}

void TestThreads()
{
    SDL_Thread *thread = SDL_CreateThread(RunDeepRecursion, "deep recursion", nullptr);
    int status = -1;
    if (thread != nullptr)
        SDL_WaitThread(thread, &status);
    Report(thread != nullptr && status == RECURSION_LEVELS, "thread with the default stack",
           thread != nullptr ? "returned " + std::to_string(status) : std::string("not created: ") + SDL_GetError());

    SDL_TimerID timer = SDL_AddTimer(1, RecurseInTimer, nullptr);
    bool timerDone = timer != 0 && WaitForResult(timerRecursionResult);
    Report(timerDone && timerRecursionResult == RECURSION_LEVELS, "deep recursion on SDL's timer thread",
           timer != 0 ? "returned " + std::to_string(timerRecursionResult.load()) : std::string("no timer: ") + SDL_GetError());

    SDL_AudioSpec spec = {SDL_AUDIO_S16, 2, 48000};
    SDL_AudioStream *stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, RecurseInAudio, nullptr);
    if (stream == nullptr) {
        Report(false, "deep recursion on SDL's audio thread", std::string("no audio: ") + SDL_GetError());
        return;
    }
    SDL_ResumeAudioStreamDevice(stream);
    bool audioDone = WaitForResult(audioRecursionResult);
    SDL_DestroyAudioStream(stream);
    Report(audioDone && audioRecursionResult == RECURSION_LEVELS, "deep recursion on SDL's audio thread",
           "returned " + std::to_string(audioRecursionResult.load()));
}

// --- File operations

// Writes text to path; false on failure.
bool WriteText(const char *path, const char *text)
{
    return SDL_SaveFile(path, text, std::strlen(text));
}

// The text in path, or "" when it cannot be read.
std::string ReadText(const char *path)
{
    size_t bytes = 0;
    void *data = SDL_LoadFile(path, &bytes);
    if (data == nullptr)
        return "";
    std::string text(static_cast<const char *>(data), bytes);
    SDL_free(data);
    return text;
}

void TestFileOperations()
{
    if (!xodk::console::storage::MountDrive('E', "\\Device\\Harddisk0\\Partition1\\")) {
        Report(false, "mount E:", "");
        return;
    }
    const char *folder = "E:\\xodk_sdl_system";
    const char *first = "E:\\xodk_sdl_system\\first.txt";
    const char *second = "E:\\xodk_sdl_system\\second.txt";
    SDL_CreateDirectory(folder);
    bool written = WriteText(first, "first") && WriteText(second, "second");
    bool renamed = written && SDL_RenamePath(first, second);
    std::string text = ReadText(second);
    SDL_PathInfo info;
    bool firstGone = !SDL_GetPathInfo(first, &info);
    Report(renamed && text == "first" && firstGone, "rename replaces a file", renamed ? "now holds \"" + text + "\"" : SDL_GetError());

    SDL_ClearError();
    bool renamedMissing = SDL_RenamePath("E:\\xodk_sdl_system\\missing.txt", first);
    const char *renameError = SDL_GetError();
    Report(!renamedMissing && renameError[0] != '\0', "failed rename sets an error", renameError);

    SDL_ClearError();
    bool copiedMissing = SDL_CopyFile("E:\\xodk_sdl_system\\missing.txt", first);
    const char *copyError = SDL_GetError();
    Report(!copiedMissing && copyError[0] != '\0', "failed copy sets an error", copyError);

    SDL_ClearError();
    bool statted = SDL_GetPathInfo("E:\\xodk_sdl_system\\missing.txt", &info);
    const char *statError = SDL_GetError();
    Report(!statted && statError[0] != '\0', "failed path info sets an error", statError);

    SDL_ClearError();
    bool removedFolder = SDL_RemovePath(folder);
    const char *removeError = SDL_GetError();
    Report(!removedFolder && removeError[0] != '\0', "failed remove sets an error", removeError);

    bool cleaned = SDL_RemovePath(second) && SDL_RemovePath(folder) && SDL_RemovePath(folder);
    Report(cleaned, "remove, and remove what is gone", cleaned ? "" : SDL_GetError());
}

// --- System information

void TestSystemInformation()
{
    using namespace xodk;
    using namespace xodk::runtime;
    using namespace xodk::console;
    int count = 0;
    SDL_Locale **locales = SDL_GetPreferredLocales(&count);
    std::string locale = "none";
    if (locales != nullptr && count > 0)
        locale = std::string(locales[0]->language) + "_" + (locales[0]->country != nullptr ? locales[0]->country : "");
    SDL_free(locales);
    Report(locale == settings::GetLocaleName(), "preferred locale",
           locale + " (" + settings::DescribeLanguage(settings::GetLanguage()) + ")");

    SDL_DateFormat dateFormat = SDL_DATE_FORMAT_YYYYMMDD;
    SDL_TimeFormat timeFormat = SDL_TIME_FORMAT_24HR;
    bool gotFormats = SDL_GetDateTimeLocalePreferences(&dateFormat, &timeFormat);
    Report(gotFormats, "date and time formats",
           std::string(dateFormat == SDL_DATE_FORMAT_YYYYMMDD ? "YYYYMMDD" : dateFormat == SDL_DATE_FORMAT_DDMMYYYY ? "DDMMYYYY" : "MMDDYYYY")
               + (timeFormat == SDL_TIME_FORMAT_24HR ? " 24-hour" : " 12-hour"));

    int seconds = 0;
    int percent = 0;
    SDL_PowerState power = SDL_GetPowerInfo(&seconds, &percent);
    Report(power == SDL_POWERSTATE_NO_BATTERY && seconds == -1 && percent == -1, "power: no battery", std::to_string(power));

    int megabytes = SDL_GetSystemRAM();
    Report(megabytes == 64 || megabytes == 128, "system RAM", std::to_string(megabytes) + " MB");

    Report(SDL_GetNumLogicalCPUCores() == 1, "one processor", std::to_string(SDL_GetNumLogicalCPUCores()));
}

// --- The console's own information

void TestKernelVersion()
{
    using namespace xodk::console;
    system::KernelVersion version = system::GetKernelVersion();
    std::string formatted = system::FormatKernelVersion(version);
    xodk_console_kernel_version cVersion = xodk_console_get_kernel_version();
    char cText[24];
    size_t cLength = xodk_console_format_kernel_version(&cVersion, cText, sizeof(cText));
    bool same = cVersion.major == version.major && cVersion.minor == version.minor && cVersion.build == version.build && cVersion.qfe == version.qfe;
    Report(version.major == 1 && version.build != 0, "kernel version", formatted);
    Report(same && formatted == cText && cLength == formatted.size(), "kernel version through the C API", cText);
}

void TestDriveSpace()
{
    using namespace xodk::console;
    std::optional<storage::DriveSpace> drive = storage::GetDriveSpace("E:");
    std::optional<storage::DriveSpace> top = storage::GetDriveSpace("E:\\");
    std::string titleFolder;
    saves::SaveResult prepared = saves::PrepareTitleFolder(&titleFolder);
    std::optional<storage::DriveSpace> folder = storage::GetDriveSpace(titleFolder.c_str());
    bool sensible = drive && drive->totalBytes > 0 && drive->freeBytes <= drive->totalBytes;
    std::string detail = drive ? std::to_string(drive->freeBytes / (1024 * 1024)) + " MB free of " + std::to_string(drive->totalBytes / (1024 * 1024))
                                     + " MB"
                               : "not read";
    Report(sensible, "E: free and total space", detail);
    bool alike = drive && top && folder && top->totalBytes == drive->totalBytes && folder->totalBytes == drive->totalBytes;
    Report(prepared == saves::SaveResult::SUCCESS && alike, "E:, E:\\ and a folder on E: are the same volume", titleFolder);
    Report(!storage::GetDriveSpace("Q:\\").has_value(), "an unmapped drive has no space", "");
    xodk_console_drive_space cSpace{};
    bool cRead = xodk_console_get_drive_space("E:", &cSpace);
    Report(cRead && drive && cSpace.total_bytes == drive->totalBytes, "drive space through the C API", "");

    // SDL's user storage is a save on E:; its space remaining is E:'s free space.
    SDL_Storage *user = SDL_OpenUserStorage("xodk", "sdl_system storage", 0);
    Uint64 start = SDL_GetTicks();
    while (user != nullptr && !SDL_StorageReady(user) && SDL_GetTicks() - start < 2000)
        SDL_Delay(1);
    Uint64 remaining = user != nullptr ? SDL_GetStorageSpaceRemaining(user) : 0;
    std::optional<storage::DriveSpace> after = storage::GetDriveSpace("E:");
    Report(user != nullptr && after && remaining == after->freeBytes, "SDL user storage's space remaining",
           user != nullptr ? std::to_string(remaining / (1024 * 1024)) + " MB" : SDL_GetError());
    if (user != nullptr)
        SDL_CloseStorage(user);
    saves::SaveResult deleted = saves::DeleteSave("sdl_system storage");
    Report(deleted == saves::SaveResult::SUCCESS, "SDL user storage's save deleted", saves::DescribeSaveResult(deleted));
}

// Whether the title has a save called name.
bool HasSave(const char *name)
{
    using namespace xodk::console;
    std::vector<saves::Save> list;
    if (saves::ListSaves(&list) != saves::SaveResult::SUCCESS)
        return false;
    for (const saves::Save &save : list) {
        if (save.name == name)
            return true;
    }
    return false;
}

void TestDeleteSave()
{
    using namespace xodk::console;
    constexpr const char *NAME = "sdl_system delete";
    std::string folder;
    saves::SaveResult opened = saves::OpenSave(NAME, &folder);
    bool filled = opened == saves::SaveResult::SUCCESS && WriteText((folder + "data.bin").c_str(), "data") && SDL_CreateDirectory((folder + "levels").c_str())
                  && WriteText((folder + "levels\\one.txt").c_str(), "one");
    Report(filled && HasSave(NAME), "a save with a file and a folder of files", folder);
    saves::SaveResult deleted = saves::DeleteSave(NAME);
    SDL_PathInfo info;
    bool gone = !SDL_GetPathInfo(folder.substr(0, folder.size() - 1).c_str(), &info);
    Report(deleted == saves::SaveResult::SUCCESS && gone && !HasSave(NAME), "DeleteSave removes the save's folder", saves::DescribeSaveResult(deleted));
    saves::SaveResult again = saves::DeleteSave(NAME);
    Report(again == saves::SaveResult::NOT_FOUND, "deleting it again finds nothing", saves::DescribeSaveResult(again));
    Report(xodk_console_delete_save("") == XODK_CONSOLE_SAVE_RESULT_INVALID_NAME, "a save without a name is not deleted", "");
}

void TestNamesAndTimeZone()
{
    using namespace xodk;
    using namespace xodk::console;
    std::string names = std::string(settings::DescribeGameRegion(settings::GetGameRegion())) + ", "
                        + settings::DescribeTvStandard(settings::GetTvStandard()) + ", AV pack "
                        + graphics::video::DescribeAvPack(graphics::video::GetAvPack());
    bool known = std::strcmp(settings::DescribeGameRegion(settings::GameRegion::JAPAN), "Japan") == 0
                 && std::strcmp(settings::DescribeTvStandard(settings::TvStandard::PAL_I), "PAL-I") == 0
                 && std::strcmp(graphics::video::DescribeAvPack(graphics::video::AvPack::COMPONENT), "Component") == 0
                 && std::strcmp(settings::DescribeGameRegion(static_cast<settings::GameRegion>(0x10)), "Unknown") == 0
                 && std::strcmp(xodk_console_describe_tv_standard(XODK_CONSOLE_TV_STANDARD_NTSC_J), "NTSC-J") == 0;
    Report(known, "names of the region, the TV standard and the AV pack", names);

    std::optional<settings::TimeZone> zone = settings::GetTimeZone();
    if (!zone) {
        Report(false, "time zone", "not read");
        return;
    }
    auto printable = [](const char *name) {
        for (const char *character = name; *character != '\0'; character++) {
            if (*character < ' ' || *character > '~')
                return false;
        }
        return true;
    };
    char detail[96];
    std::snprintf(detail, sizeof(detail), "\"%s\" UTC%+d min, \"%s\" UTC%+d min, daylight saving %s", zone->standardName, zone->standardOffsetMinutes,
                  zone->daylightName, zone->daylightOffsetMinutes, zone->daylightSaving ? "on" : "off");
    bool sensible = printable(zone->standardName) && printable(zone->daylightName) && zone->standardOffsetMinutes >= -14 * 60
                    && zone->standardOffsetMinutes <= 14 * 60;
    Report(sensible, "time zone", detail);
    // SDL's local time is in one of the two offsets.
    SDL_Time now = 0;
    SDL_DateTime local{};
    bool converted = SDL_GetCurrentTime(&now) && SDL_TimeToDateTime(now, &local, true);
    int sdlMinutes = local.utc_offset / 60;
    bool matches = converted && (sdlMinutes == zone->standardOffsetMinutes || (zone->daylightSaving && sdlMinutes == zone->daylightOffsetMinutes));
    Report(matches, "the time zone's offset is SDL's", "SDL UTC" + std::to_string(sdlMinutes) + " min");
    xodk_console_time_zone cZone{};
    Report(xodk_console_get_time_zone(&cZone) && std::strcmp(cZone.standard_name, zone->standardName) == 0, "time zone through the C API",
           cZone.standard_name);
}

}  // namespace

int main()
{
    std::printf("sdl_system: starting\n");
    status::Start("sdl_system", 5);
    if (!SDL_Init(SDL_INIT_AUDIO)) {
        Report(false, "SDL_Init", SDL_GetError());
    } else {
        status::Begin("platform");
        TestPlatform();
        status::Begin("threads");
        TestThreads();
        status::Begin("file operations");
        TestFileOperations();
        status::Begin("system information");
        TestSystemInformation();
        status::Begin("console information");
        TestKernelVersion();
        TestDriveSpace();
        TestDeleteSave();
        TestNamesAndTimeZone();
        SDL_Quit();
    }
    std::printf("sdl_system: %s (%d failed)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures);
    status::Finish();
    while (true)
        SDL_Delay(1000);
}
