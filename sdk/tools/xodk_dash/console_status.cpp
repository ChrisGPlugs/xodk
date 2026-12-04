// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The console's name, kernel, extensions, debugger and free space (console_status.hpp). The debugger is OXOS's
// oxos_gdb: its entry in the extension list says whether it is loaded and whether gdb is attached (extensions.hpp), its
// settings file names it, and while its network transport runs it offers the network card's frame interface in the
// processor block, KPRCB +0x24C, with the signature 0x58424436 at +4 (OXOS's network-debugging design).

#include "console_status.hpp"

#include "debugger_line.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <sys/stat.h>
#include <mutex>
#include <xodk.hpp>

namespace dash::console_status {

namespace {

constexpr const char *DEFAULT_DEBUGGER_NAME = "oxos-gdb";
constexpr uint16_t DEFAULT_DEBUGGER_PORT = 2159;
constexpr uintptr_t PROCESSOR_BLOCK_FRAME_INTERFACE = 0x24C;
constexpr uint32_t FRAME_INTERFACE_SIGNATURE = 0x58424436;
constexpr const char *SPACE_DRIVES = "CEFG";

std::mutex statusLock;
ConsoleStatus status;  // the last Refresh's

// --- The debugger

// Whether a debugger offers the network card's frame interface now. The processor block is found through the
// processor control region (fs:[0x20]), as titles find it; no kernel export names the slot.
bool IsFrameInterfaceOffered()
{
    uintptr_t processorBlock = 0;
    asm volatile("movl %%fs:0x20, %0" : "=r"(processorBlock));
    if (processorBlock == 0)
        return false;
    uintptr_t frameInterface = *reinterpret_cast<volatile const uint32_t *>(processorBlock + PROCESSOR_BLOCK_FRAME_INTERFACE);
    if (frameInterface == 0)
        return false;
    return *reinterpret_cast<volatile const uint32_t *>(frameInterface + 4) == FRAME_INTERFACE_SIGNATURE;
}

// text without the spaces and tabs around it.
std::string Trim(const std::string &text)
{
    size_t begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos)
        return "";
    size_t end = text.find_last_not_of(" \t\r\n");
    return text.substr(begin, end - begin + 1);
}

// Reads the debugger's settings file (KEY = VALUE lines, ';' or '#' starts a comment) into debugger; false when there is
// none.
bool ReadDebuggerSettings(Debugger *debugger)
{
    std::FILE *file = std::fopen(DEBUGGER_SETTINGS_PATH, "r");
    if (file == nullptr)
        return false;
    char line[256];
    while (std::fgets(line, sizeof(line), file) != nullptr) {
        std::string text = line;
        text = text.substr(0, text.find_first_of(";#"));
        size_t equals = text.find('=');
        if (equals == std::string::npos)
            continue;
        std::string key = Trim(text.substr(0, equals));
        std::string value = Trim(text.substr(equals + 1));
        if (key == "name" && !value.empty()) {
            if (value.size() > 6 && value.compare(value.size() - 6, 6, ".local") == 0)
                value.resize(value.size() - 6);
            debugger->name = value;
        } else if (key == "static_ip") {
            debugger->staticAddress = value;
        } else if (key == "wait_for_gdb") {
            debugger->waitForGdb = value == "yes" || value == "1" || value == "true";
        } else if (key == "port" && !value.empty()) {
            unsigned long port = std::strtoul(value.c_str(), nullptr, 10);
            if (port > 0 && port < 65536)
                debugger->port = static_cast<uint16_t>(port);
        }
    }
    std::fclose(file);
    return true;
}

// The debugger's state from its entry in the extension list: the kernel's when it reports one, else what the files on C:
// say (no LOADED or own bits there: turned on reads as INSTALLED, as does a debugger offering the card's frame
// interface). The failure's reason goes to failure, the wait for gdb (the kernel's list) to waitForGdb.
DebuggerState DescribeDebugger(const std::vector<extensions::Extension> &list, bool reported, std::string *failure, bool *waitForGdb)
{
    const extensions::Extension *entry = extensions::Find(list, extensions::DEBUGGER_NAME);
    failure->clear();
    if (!reported) {
        if (IsFrameInterfaceOffered())
            return DebuggerState::INSTALLED;
        if (entry == nullptr || (entry->state & extensions::INSTALLED) == 0)
            return DebuggerState::NONE;
        return (entry->state & extensions::ENABLED) != 0 ? DebuggerState::INSTALLED : DebuggerState::DISABLED;
    }
    if (entry == nullptr)
        return DebuggerState::NONE;
    *waitForGdb = (entry->state & extensions::GDB_WAIT_FOR_GDB) != 0;
    if ((entry->state & extensions::FAILED) != 0) {
        *failure = extensions::DescribeReason(entry->reason);
        return DebuggerState::FAILED;
    }
    if ((entry->state & extensions::LOADED) != 0)
        return (entry->state & extensions::GDB_ATTACHED) != 0 ? DebuggerState::CONNECTED : DebuggerState::WAITING;
    if ((entry->state & extensions::INSTALLED) == 0)
        return DebuggerState::NONE;
    return DebuggerState::DISABLED;
}

// The debugger's status line and own bits from its entry (empty and 0 when it has none).
void ReadEntry(const std::vector<extensions::Extension> &list, Debugger *debugger)
{
    const extensions::Extension *entry = extensions::Find(list, extensions::DEBUGGER_NAME);
    debugger->statusText = entry == nullptr ? "" : entry->statusText;
    debugger->ownBits = entry == nullptr ? 0 : entry->state & extensions::OWN_BITS;
}

std::string NameOf(const Debugger &debugger)
{
    bool turnedOn = debugger.state == DebuggerState::INSTALLED || debugger.state == DebuggerState::WAITING || debugger.state == DebuggerState::CONNECTED;
    return turnedOn ? debugger.name + ".local" : "";
}

Debugger FindDebugger(const std::vector<extensions::Extension> &list, bool reported)
{
    Debugger debugger{DebuggerState::NONE, DEFAULT_DEBUGGER_NAME, DEFAULT_DEBUGGER_PORT, false, {}, {}, {}, 0};
    ReadDebuggerSettings(&debugger);
    debugger.state = DescribeDebugger(list, reported, &debugger.failure, &debugger.waitForGdb);
    ReadEntry(list, &debugger);
    return debugger;
}

// --- The drives

std::vector<DriveSpace> FindDriveSpace()
{
    std::vector<DriveSpace> drives;
    for (const char *letter = SPACE_DRIVES; *letter != '\0'; letter++) {
        if (!xodk::console::storage::IsDriveMounted(*letter))
            continue;
        char root[] = {*letter, ':', '\\', '\0'};
        std::optional<xodk::console::storage::DriveSpace> space = xodk::console::storage::GetDriveSpace(root);
        if (space)
            drives.push_back(DriveSpace{*letter, space->freeBytes, space->totalBytes});
    }
    return drives;
}

}  // namespace

void Refresh()
{
    ConsoleStatus fresh;
    fresh.extensionsReported = extensions::IsReported();
    fresh.extensions = fresh.extensionsReported ? extensions::ListReported() : extensions::ListFromFiles();
    fresh.debugger = FindDebugger(fresh.extensions, fresh.extensionsReported);
    fresh.consoleName = NameOf(fresh.debugger);
    fresh.oxosKernel = xodk::console::system::FindKernelExport(OXOS_FORMAT_DISK_ORDINAL) != nullptr;
    // OXOS reports the stock kernel's version to titles (for their compatibility); its own comes from its export.
    const char *version = static_cast<const char *>(xodk::console::system::FindKernelExport(OXOS_KERNEL_VERSION_ORDINAL));
    fresh.oxosVersion = debugger_line::ReadOxosVersion(version);
    fresh.kernel = xodk::console::system::FormatKernelVersion(xodk::console::system::GetKernelVersion());
    if (!fresh.oxosVersion.empty())
        fresh.kernel = "OXOS " + fresh.oxosVersion;
    else if (fresh.oxosKernel)
        fresh.kernel += " (OXOS)";
    fresh.drives = FindDriveSpace();
    std::lock_guard lock(statusLock);
    status = std::move(fresh);
}

void RefreshExtensions()
{
    if (!extensions::IsReported())
        return;
    std::vector<extensions::Extension> list = extensions::ListReported();
    std::lock_guard lock(statusLock);
    status.debugger.state = DescribeDebugger(list, true, &status.debugger.failure, &status.debugger.waitForGdb);
    ReadEntry(list, &status.debugger);
    status.consoleName = NameOf(status.debugger);
    status.extensions = std::move(list);
}

const char *NameDebuggerState(DebuggerState state)
{
    switch (state) {
    case DebuggerState::NONE:
        return "none";
    case DebuggerState::DISABLED:
        return "disabled";
    case DebuggerState::FAILED:
        return "failed";
    case DebuggerState::INSTALLED:
    case DebuggerState::WAITING:
        return "installed";
    case DebuggerState::CONNECTED:
        return "connected";
    }
    return "none";
}

ConsoleStatus Get()
{
    std::lock_guard lock(statusLock);
    return status;
}

}  // namespace dash::console_status
