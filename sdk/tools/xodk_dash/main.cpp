// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// XODK Dash: the debug dashboard of an OXOS development console. Its services: the development builds XODK's deploy
// tool puts in the dev folder (xodk_dash.ini), newest first, started with the pad; the console's drives over FTP (any
// client, any login), with SITE LAUNCH for deploy tools; the console's network settings, edited with the pad; the
// network, the debugger, the kernel, the free space, the transfers and the activity on screen; and the discovery answer
// deploy tools find the console by (UDP 2161). OXOS installs it as C:\OXOS\apps\xodk_dash.xbe; it also runs as a plain
// title on stock kernels.
//
// The main thread owns the screen and the controllers and starts titles (ftp_server.cpp asks it to); the FTP server
// runs on threads of its own. A launch stops the server and the network, the screen (with it the GPU) and the USB host
// first, so the next title finds the network card, the GPU and the USB controllers stopped.
//
// Pad: LT and RT switch tabs (TITLES, ADDRESS INFO, EXTENSIONS, ACTIVITY LOG, EXIT); the D-pad moves within a tab (held
// up or down, it repeats); A selects; B deletes the selected build (after asking: A yes, B no) and cancels an address
// being edited; BACK reboots the console at once.

#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <strings.h>
#include <thread>
#include <xodk.hpp>
#include "activity.hpp"
#include "address_settings.hpp"
#include "console_status.hpp"
#include "dash_settings.hpp"
#include "file_system.hpp"
#include "ftp_server.hpp"
#include "pad.hpp"
#include "screen.hpp"
#include "titles.hpp"

using namespace dash;

namespace {

constexpr uint64_t SPEED_INTERVAL_MS = 1000;
constexpr uint64_t CONSOLE_REFRESH_MS = 5000;
constexpr int ROWS_PER_JUMP = 5;
constexpr uint64_t REPEAT_DELAY_MS = 400;
constexpr uint64_t REPEAT_INTERVAL_MS = 60;
constexpr uint64_t STARTING_ANIMATION_MS = 700;
constexpr uint64_t RESCAN_DELAY_MS = 1500;
constexpr uint64_t BUSY_FRAME_MS = 100;

using pad::Button;

// Milliseconds since the dash started.
uint64_t Ticks()
{
    static const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
}

// What a failed launch leaves in the launch data when the dash starts itself again, so it can say what failed.
constexpr char FAILED_LAUNCH_MARK[16] = "XODK Dash!";

struct FailedLaunchNote {
    char mark[sizeof(FAILED_LAUNCH_MARK)];
    char path[260];
};
static_assert(sizeof(FailedLaunchNote) <= xodk::title::LAUNCH_DATA_BYTES);

// --- Starting titles

// Stops what the dash runs (the FTP server and the network, the screen and the GPU, the USB host), so the next title
// starts on stopped hardware.
void StopEverything()
{
    ftp::Stop();
    screen::Close();
    pad::Stop();
}

// Starts the title at path. When the title cannot start, the dash starts itself again with a note saying so
// (or, after a format, reboots).
[[noreturn]] void Launch(screen::View &view, const std::string &path, const std::string &name, bool rebootOnFailure)
{
    view.launching = true;
    view.message = "Starting " + name;
    for (uint64_t start = Ticks(); Ticks() - start < STARTING_ANIMATION_MS;)
        screen::Draw(view);
    Log(LogKind::INFO, "starting %s", path.c_str());
    StopEverything();
    if (xodk::title::LaunchTitle(path.c_str(), nullptr) || rebootOnFailure)
        xodk::title::Reboot();
    std::array<uint8_t, xodk::title::LAUNCH_DATA_BYTES> data{};
    FailedLaunchNote note{};
    std::memcpy(note.mark, FAILED_LAUNCH_MARK, sizeof(FAILED_LAUNCH_MARK));
    std::snprintf(note.path, sizeof(note.path), "%s", path.c_str());
    std::memcpy(data.data(), &note, sizeof(note));
    char self[260];
    if (xodk::title::GetImagePath(self, sizeof(self)))
        static_cast<void>(xodk::title::LaunchTitle(self, data.data()));
    xodk::title::Reboot();
}

[[noreturn]] void GoToDashboard()
{
    Log(LogKind::INFO, "going to the dashboard");
    StopEverything();
    xodk::title::LaunchDashboard(xodk::title::DashboardPage::MAIN);
}

// Logs the launch that failed before this start, when the dash started itself again after it.
void ReportFailedLaunch()
{
    const uint8_t *data = nullptr;
    if (xodk::title::GetLaunchData(&data) != xodk::title::LaunchKind::BY_TITLE || data == nullptr)
        return;
    FailedLaunchNote note{};
    std::memcpy(&note, data, sizeof(note));
    if (std::memcmp(note.mark, FAILED_LAUNCH_MARK, sizeof(FAILED_LAUNCH_MARK)) != 0)
        return;
    note.path[sizeof(note.path) - 1] = '\0';
    Log(LogKind::FAILURE, "launch FAILED: %s", note.path);
}

// Carries out what a client asked for.
void CarryOut(screen::View &view, const Request &request)
{
    if (request.kind == RequestKind::DASHBOARD)
        GoToDashboard();
    std::optional<titles::InstalledTitle> title = titles::DescribeTitle(request.path);
    Launch(view, request.path, title ? title->name : request.path, request.rebootOnFailure);
}

// --- The pad

// Asks question over the tab until A (yes, true) or B (no) is pressed; meanwhile the screen goes on drawing.
bool Confirm(screen::View &view, const char *question)
{
    view.question = question;
    for (;;) {
        pad::Event event;
        while (pad::NextEvent(&event)) {
            if (!event.pressed || (event.button != Button::A && event.button != Button::B))
                continue;
            view.question.clear();
            return event.button == Button::A;
        }
        if (screen::IsOpen())
            screen::Draw(view);
        else
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

// Reads the development builds again, keeping the selected one selected where it is still there.
void RefreshTitles(screen::View &view)
{
    std::string selectedPath;
    if (view.selected >= 0 && view.selected < static_cast<int>(view.devBuilds.size()))
        selectedPath = view.devBuilds[static_cast<size_t>(view.selected)].path;
    view.devBuilds = titles::FindDevBuilds();
    view.selected = std::clamp(view.selected, 0, std::max(0, static_cast<int>(view.devBuilds.size()) - 1));
    for (size_t index = 0; !selectedPath.empty() && index < view.devBuilds.size(); index++) {
        if (view.devBuilds[index].path == selectedPath)
            view.selected = static_cast<int>(index);
    }
}

// A drive path ("E:\\XODK-DEV\\demo") or a kernel path through a drive ("\\??\\E:\\XODK-DEV\\demo") as the kernel path of
// its device ("\\Device\\Harddisk0\\Partition1\\XODK-DEV\\demo"), without a closing backslash; empty when a drive in it
// is not mapped.
std::string ResolveDrivePath(std::string path)
{
    // A drive's link may point at another drive's path: a few steps at most.
    for (int step = 0; step < 4; step++) {
        size_t drive = 0;
        if (path.rfind("\\??\\", 0) == 0)
            drive = 4;
        if (path.size() < drive + 2 || path[drive + 1] != ':')
            break;
        std::string target = xodk::console::storage::GetDriveTarget(path[drive]);
        if (target.empty())
            return {};
        path = target + "\\" + path.substr(drive + 2);
    }
    std::string resolved;
    for (char character : path) {
        if (character == '\0' || (character == '\\' && !resolved.empty() && resolved.back() == '\\'))
            continue;
        resolved += character;
    }
    while (!resolved.empty() && resolved.back() == '\\')
        resolved.pop_back();
    return resolved;
}

// Whether folder (a drive path) is the folder the dash itself runs from, D: (deleting it would pull the dash's own
// files from under it).
bool IsOwnFolder(const std::string &folder)
{
    std::string own = ResolveDrivePath("D:\\");
    std::string resolved = ResolveDrivePath(folder);
    return !own.empty() && resolved.size() == own.size() && strncasecmp(resolved.c_str(), own.c_str(), own.size()) == 0;
}

// B on a build: ask first (or say why it cannot be deleted).
void AskToDelete(screen::View &view)
{
    const titles::InstalledTitle &title = view.devBuilds[static_cast<size_t>(view.selected)];
    view.confirmingDelete = true;
    view.deleteRefusal = IsOwnFolder(title.location + "\\" + title.folder) ? "THE DASH RUNS FROM THIS FOLDER" : "";
}

// A in the question: deletes the build's whole folder, then reads the list again.
void DeleteSelectedBuild(screen::View &view)
{
    const titles::InstalledTitle title = view.devBuilds[static_cast<size_t>(view.selected)];
    std::string folder = title.location + "\\" + title.folder;
    view.confirmingDelete = false;
    std::error_code error = file_system::DeleteTree(file_system::SplitDrivePath(folder));
    if (error)
        Log(LogKind::FAILURE, "delete %s FAILED: %s", folder.c_str(), file_system::DescribeError(error).c_str());
    else
        Log(LogKind::SUCCESS, "deleted %s (%s)", folder.c_str(), title.name.c_str());
    RefreshTitles(view);
}

void PressOnTitles(screen::View &view, Button button)
{
    if (view.confirmingDelete) {
        if (button == Button::A && view.deleteRefusal.empty())
            DeleteSelectedBuild(view);
        else if (button == Button::B)
            view.confirmingDelete = false;
        return;
    }
    int count = static_cast<int>(view.devBuilds.size());
    if (count == 0)
        return;
    if (button == Button::DPAD_UP) {
        view.selected = (view.selected + count - 1) % count;
    } else if (button == Button::DPAD_DOWN) {
        view.selected = (view.selected + 1) % count;
    } else if (button == Button::DPAD_LEFT) {
        view.selected = std::max(0, view.selected - ROWS_PER_JUMP);
    } else if (button == Button::DPAD_RIGHT) {
        view.selected = std::min(count - 1, view.selected + ROWS_PER_JUMP);
    } else if (button == Button::A) {
        const titles::InstalledTitle &title = view.devBuilds[static_cast<size_t>(view.selected)];
        Launch(view, title.path, title.name, false);
    } else if (button == Button::B) {
        AskToDelete(view);
    }
}

// Saves the edited settings as the console's, and starts the network again with them.
void SaveAndApply(screen::AddressEditor &editor)
{
    std::string problem = address_settings::Save(editor.values);
    editor.statusIsProblem = !problem.empty();
    if (!problem.empty()) {
        editor.status = problem;
        Log(LogKind::FAILURE, "network settings: %s", problem.c_str());
        return;
    }
    const auto &addresses = editor.values.addresses;
    if (editor.values.manual)
        Log(LogKind::SUCCESS, "network settings saved: static %s, mask %s, gateway %s", xodk::network::FormatAddress(addresses[0]).c_str(),
            xodk::network::FormatAddress(addresses[1]).c_str(), xodk::network::FormatAddress(addresses[2]).c_str());
    else
        Log(LogKind::SUCCESS, "network settings saved: DHCP");
    editor.changed = false;
    editor.status = "SAVED; THE NETWORK STARTS AGAIN WITH THEM";
    ftp::Restart();
}

// An address row being edited: left and right pick the octet, up and down change it (wrapping), A keeps it, B puts it
// back as it was.
void PressWhileEditing(screen::AddressEditor &editor, Button button)
{
    xodk::network::Ipv4Address &address = editor.values.addresses[static_cast<size_t>(editor.row - screen::FIRST_ADDRESS_ROW)];
    uint8_t &octet = address.octets[static_cast<size_t>(editor.octet)];
    if (button == Button::DPAD_LEFT) {
        editor.octet = std::max(0, editor.octet - 1);
    } else if (button == Button::DPAD_RIGHT) {
        editor.octet = std::min(3, editor.octet + 1);
    } else if (button == Button::DPAD_UP) {
        octet = static_cast<uint8_t>(octet + 1);
    } else if (button == Button::DPAD_DOWN) {
        octet = static_cast<uint8_t>(octet - 1);
    } else if (button == Button::A) {
        editor.editing = false;
        if (address != editor.before) {
            editor.changed = true;
            editor.status.clear();
        }
    } else if (button == Button::B) {
        address = editor.before;
        editor.editing = false;
    }
}

void PressOnAddress(screen::AddressEditor &editor, Button button)
{
    if (editor.editing) {
        PressWhileEditing(editor, button);
        return;
    }
    if (button == Button::DPAD_UP) {
        editor.row = std::max(0, editor.row - 1);
    } else if (button == Button::DPAD_DOWN) {
        editor.row = std::min(screen::ADDRESS_ROW_COUNT - 1, editor.row + 1);
    } else if (editor.row == screen::MODE_ROW && (button == Button::DPAD_LEFT || button == Button::DPAD_RIGHT
                                                  || button == Button::A)) {
        editor.values.manual = !editor.values.manual;
        editor.changed = true;
        editor.status.clear();
    } else if (button == Button::A && editor.row == screen::SAVE_ROW) {
        SaveAndApply(editor);
    } else if (button == Button::A && !editor.values.manual) {
        editor.status = "DHCP GIVES THESE: SET THE MODE TO STATIC TO EDIT THEM";
        editor.statusIsProblem = true;
    } else if (button == Button::A) {
        editor.editing = true;
        editor.octet = 0;
        editor.before = editor.values.addresses[static_cast<size_t>(editor.row - screen::FIRST_ADDRESS_ROW)];
    }
}

void ScrollLog(screen::View &view, int lines)
{
    size_t shown = screen::GetLogLinesShown();
    size_t most = GetLogLineCount() > shown ? GetLogLineCount() - shown : 0;
    if (lines > 0)
        view.logScroll = std::min(most, view.logScroll + static_cast<size_t>(lines));
    else
        view.logScroll = view.logScroll > static_cast<size_t>(-lines) ? view.logScroll - static_cast<size_t>(-lines) : 0;
}

void PressOnLog(screen::View &view, Button button)
{
    int page = static_cast<int>(std::max<size_t>(1, screen::GetLogLinesShown() - 1));
    if (button == Button::DPAD_UP)
        ScrollLog(view, 1);
    else if (button == Button::DPAD_DOWN)
        ScrollLog(view, -1);
    else if (button == Button::DPAD_LEFT)
        ScrollLog(view, page);
    else if (button == Button::DPAD_RIGHT)
        ScrollLog(view, -page);
}

void PressOnExtensions(screen::View &view, Button button)
{
    int count = static_cast<int>(console_status::Get().extensions.size());
    if (button == Button::DPAD_UP)
        view.extensionSelected = std::max(0, view.extensionSelected - 1);
    else if (button == Button::DPAD_DOWN)
        view.extensionSelected = std::max(0, std::min(count - 1, view.extensionSelected + 1));
}

void PressOnExit(screen::View &view, Button button)
{
    if (button == Button::DPAD_UP) {
        view.exitSelected = std::max(0, view.exitSelected - 1);
    } else if (button == Button::DPAD_DOWN) {
        view.exitSelected = std::min(screen::EXIT_ACTION_COUNT - 1, view.exitSelected + 1);
    } else if (button == Button::A) {
        auto action = static_cast<screen::ExitAction>(view.exitSelected);
        if (action == screen::ExitAction::DASHBOARD && Confirm(view, "Leave for the dashboard?"))
            GoToDashboard();
        else if (action == screen::ExitAction::REBOOT && Confirm(view, "Reboot the console?"))
            xodk::title::Reboot();
        else if (action == screen::ExitAction::POWER_OFF && Confirm(view, "Switch the console off?"))
            xodk::title::PowerOff();
    }
}

void PressButton(screen::View &view, Button button)
{
    if (button == Button::BACK) {
        Log(LogKind::INFO, "BACK: reboot");
        xodk::title::Reboot();
    }
    switch (view.tab) {
    case screen::Tab::TITLES:
        PressOnTitles(view, button);
        break;
    case screen::Tab::ADDRESS:
        PressOnAddress(view.address, button);
        break;
    case screen::Tab::EXTENSIONS:
        PressOnExtensions(view, button);
        break;
    case screen::Tab::LOG:
        PressOnLog(view, button);
        break;
    case screen::Tab::EXIT:
        PressOnExit(view, button);
        break;
    }
}

// The triggers switch tabs, once per pull (not while an address is being edited).
void PullTrigger(screen::View &view, Button trigger)
{
    bool left = trigger == Button::LEFT_TRIGGER;
    if (!view.address.editing && !view.confirmingDelete) {
        int tab = (static_cast<int>(view.tab) + (left ? screen::TAB_COUNT - 1 : 1)) % screen::TAB_COUNT;
        view.tab = static_cast<screen::Tab>(tab);
        if (view.tab == screen::Tab::ADDRESS && !view.address.changed) {
            view.address.values = address_settings::Load();
            view.address.status.clear();
        }
    }
}

// The D-pad's up or down held: pressed again after a moment, then quickly, while it stays down.
struct Repeater {
    Button button = Button::NONE;
    uint64_t next = 0;

    void Press(Button pressed, uint64_t now)
    {
        bool repeats = pressed == Button::DPAD_UP || pressed == Button::DPAD_DOWN;
        button = repeats ? pressed : Button::NONE;
        next = now + REPEAT_DELAY_MS;
    }

    void Release(Button released)
    {
        if (released == button)
            button = Button::NONE;
    }

    void Run(screen::View &view, uint64_t now)
    {
        if (button == Button::NONE || now < next)
            return;
        next = now + REPEAT_INTERVAL_MS;
        PressButton(view, button);
    }
};

// --- Transfer speeds

// One direction's speed from the bytes moved since the last sample, averaged with the seconds before so the time left
// does not jump.
struct SpeedMeter {
    uint64_t lastMoved = 0;
    double smoothed = 0;

    screen::TransferView Sample(bool upload, uint64_t elapsedMs)
    {
        TransferTotals totals = GetTransferTotals(upload);
        double perSecond = static_cast<double>(totals.movedBytes - lastMoved) * 1000.0 / static_cast<double>(std::max<uint64_t>(1, elapsedMs));
        lastMoved = totals.movedBytes;
        if (totals.running <= 0)
            smoothed = 0;
        else
            smoothed = smoothed > 0 ? (smoothed * 3 + perSecond) / 4 : perSecond;
        return screen::TransferView{totals.running, smoothed, totals.knownDone, totals.knownTotal, totals.lastName};
    }
};

}  // namespace

int main()
{
    pad::Start();
    file_system::MountDrives();
    Log(LogKind::INFO, "XODK Dash %s (%s)", VERSION, GetBuildTime());
    ReportFailedLaunch();
    Log(LogKind::INFO, "dev folder %s", settings::Get().devFolder.c_str());
    console_status::Refresh();
    ftp::Start();
    if (!screen::Open())
        Log(LogKind::FAILURE, "no screen (the debug output says why)");

    screen::View view;
    RefreshTitles(view);
    view.address.values = address_settings::Load();
    Repeater repeater;
    SpeedMeter uploads;
    SpeedMeter downloads;
    uint64_t lastSpeed = Ticks();
    uint64_t lastRefresh = lastSpeed;
    uint64_t filesChangedAt = 0;
    uint64_t lastFrame = 0;
    for (;;) {
        pad::Event event;
        while (pad::NextEvent(&event)) {
            bool trigger = event.button == Button::LEFT_TRIGGER || event.button == Button::RIGHT_TRIGGER;
            if (trigger) {
                if (event.pressed)
                    PullTrigger(view, event.button);
            } else if (event.pressed) {
                repeater.Press(event.button, Ticks());
                PressButton(view, event.button);
            } else {
                repeater.Release(event.button);
            }
        }
        repeater.Run(view, Ticks());
        if (std::optional<Request> request = TakeRequest())
            CarryOut(view, *request);
        uint64_t now = Ticks();
        if (now - lastSpeed >= SPEED_INTERVAL_MS) {
            view.upload = uploads.Sample(true, now - lastSpeed);
            view.download = downloads.Sample(false, now - lastSpeed);
            lastSpeed = now;
        }
        if (now - lastRefresh >= CONSOLE_REFRESH_MS) {
            console_status::Refresh();
            lastRefresh = now;
        }
        console_status::RefreshExtensions();
        // The lists are read again once a client has stopped changing files for a moment, not while files move.
        if (TakeFilesChanged())
            filesChangedAt = now;
        if (filesChangedAt != 0 && now - filesChangedAt >= RESCAN_DELAY_MS && view.upload.running == 0) {
            filesChangedAt = 0;
            RefreshTitles(view);
        }
        // While files move, ten frames a second, so the dash leaves the processor to the transfers.
        bool busy = view.upload.running > 0 || view.download.running > 0;
        if (!screen::IsOpen() || (busy && now - lastFrame < BUSY_FRAME_MS)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }
        lastFrame = now;
        screen::Draw(view);
    }
}
