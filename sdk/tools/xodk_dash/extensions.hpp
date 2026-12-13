// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// OXOS's kernel extensions for this launch, as the kernel reports them: exports 440 (oxos_extension_count) and 441
// (oxos_extension_info), with a state bitmask and a status line for each (OXOS's kernel extensions design, and the
// debugger's own bits and status line in OXOS's debugger design). On a kernel without them the dash reads C:\OXOS\oxos_extensions.ini and the
// extensions folder itself, which tells less (no LOADED, FAILED or own bits).

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dash::extensions {

// The kernel's bits (the low 16 of State).
inline constexpr uint32_t INSTALLED = 0x0001;  // its file is in C:\OXOS\extensions\ ...
inline constexpr uint32_t LISTED = 0x0002;     // a section of oxos_extensions.ini names it
inline constexpr uint32_t ENABLED = 0x0004;    // that section says enabled = yes
inline constexpr uint32_t LOADED = 0x0008;     // it runs for this title
inline constexpr uint32_t FAILED = 0x0010;     // enabled but not loaded: reason says why
inline constexpr uint32_t OWN_BITS = 0xFFFF0000;

// oxos_gdb's own bits.
inline constexpr const char *DEBUGGER_NAME = "oxos_gdb";
inline constexpr uint32_t GDB_ATTACHED = 0x00010000;      // gdb is attached
inline constexpr uint32_t GDB_WAIT_FOR_GDB = 0x00020000;  // titles wait for gdb at their start
inline constexpr uint32_t GDB_NETWORK = 0x00040000;       // the network transport runs
inline constexpr uint32_t GDB_SERIAL = 0x00080000;        // the serial transport is on
inline constexpr uint32_t GDB_ON_NETWORK = 0x00100000;    // gdb is attached over the network transport
inline constexpr uint32_t GDB_ON_SERIAL = 0x00200000;     // gdb is attached over the serial port
inline constexpr uint32_t GDB_SERIAL_HOST = 0x00400000;   // a PC sent a byte on the serial port in the last 10 seconds

struct Extension {
    std::string name;     // its section's name, or its file's name without .xos when no section names it
    std::string file;     // its file in C:\OXOS\extensions\ ...
    std::string version;  // when its image was mapped, else empty
    uint32_t state;
    uint32_t reason;      // FAILED: why (DescribeReason)
    int32_t status;       // FAILED to read: the read's NTSTATUS
    uint32_t base;        // LOADED: where its image is
    uint32_t imageSize;   // LOADED: its size in bytes
    std::string statusText;  // the extension's own status line, empty when it sets none or the kernel is older than 1.2

    bool operator==(const Extension &other) const = default;
};

// Whether the EXTENSIONS tab can turn it on or off: its file is there.
[[nodiscard]] inline bool CanSwitch(const Extension &extension)
{
    return (extension.state & INSTALLED) != 0;
}

// Whether oxos_extensions.ini turns it on (LISTED, with enabled = yes).
[[nodiscard]] inline bool IsEnabled(const Extension &extension)
{
    return (extension.state & ENABLED) != 0;
}

// Whether the running kernel reports its extensions (has exports 440 and 441).
[[nodiscard]] bool IsReported();

// The kernel's list for this launch, in its order; empty when it reports none (safe mode, no oxos_extensions.ini) or
// cannot report them. Cheap: the main thread reads it every frame.
[[nodiscard]] std::vector<Extension> ListReported();

// The same into list, reusing its entries and their strings: read every frame, it allocates nothing once grown.
void ReadReported(std::vector<Extension> &list);

// What C: says, for a kernel that reports nothing: each section of oxos_extensions.ini (LISTED, ENABLED as it says,
// INSTALLED when its file is there), then each .xos in the folder no section names (INSTALLED only).
[[nodiscard]] std::vector<Extension> ListFromFiles();

// The extension called name in list, or null.
[[nodiscard]] const Extension *Find(const std::vector<Extension> &list, const char *name);

// A FAILED extension's reason, in words for the screen: "FILE NOT READ", "NOT AN EXTENSION", ...
[[nodiscard]] const char *DescribeReason(uint32_t reason);

}  // namespace dash::extensions
