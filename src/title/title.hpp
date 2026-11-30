// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2004 Craig Edwards
// SPDX-FileCopyrightText: 2006 Richard Osborne
// SPDX-FileCopyrightText: 2017-2022 Stefan Schmidt
// SPDX-FileCopyrightText: 2022-2025 Erik Abair
// SPDX-FileCopyrightText: 2026 XODK contributors

// The running title and the titles it starts: where its image came from, its sections, the data it was launched with,
// launching another title or the dashboard, rebooting and switching off. The C API is <xodk/title/title.h>.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace xodk::title {

// How the running title was started (the kernel's launch data types).
enum class LaunchKind : uint32_t {
    BY_TITLE = 0,         // another title launched it, maybe with data (GetLaunchData)
    BY_DASHBOARD = 2,     // the dashboard, or a cold boot
    UNKNOWN = 0xFFFFFFFF, // the launch data could not be read
};

// Why a title sends the user to the dashboard; the dashboard opens the matching page.
enum class DashboardPage : uint32_t {
    MAIN = 0,
    ERROR = 1,
    SAVED_GAMES = 2,
    SETTINGS = 3,
    MUSIC = 4,
    NETWORK = 6,
};

// The size of the data one title can hand the next (LaunchTitle).
inline constexpr size_t LAUNCH_DATA_BYTES = 3072;

// The longest title name the image's certificate holds, in UTF-16 code units.
inline constexpr size_t TITLE_NAME_CHARACTERS = 40;

// The running title's ID, from its image's certificate (XODK_TITLE_ID in its Makefile): the dashboard keeps the title's
// saves in E:\UDATA\ under this number in hexadecimal (<xodk/console/saves.hpp>).
[[nodiscard]] uint32_t GetTitleId();

// The running title's name, from its image's certificate (XODK_TITLE in its Makefile), in UTF-16 as stored there; at
// most TITLE_NAME_CHARACTERS long.
[[nodiscard]] std::u16string GetTitleName();

// Copies the kernel path of the running title's image ("\Device\CdRom0\default.xbe") into path, which holds size bytes.
// Returns false when it does not fit.
[[nodiscard]] bool GetImagePath(char *path, size_t size);

// One section of the running title's image: its name, where it is loaded and how many bytes it has there.
struct Section {
    const char *name;
    void *address;
    size_t size;
};

// The running title's section called name, or nothing when it has none.
[[nodiscard]] std::optional<Section> FindSection(const char *name);

// How the running title was started; data points to the LAUNCH_DATA_BYTES another title passed (BY_TITLE).
[[nodiscard]] LaunchKind GetLaunchData(const uint8_t **data);

// Starts the title at path (a drive path, "E:\Apps\Player\default.xbe", or a kernel path), passing it data
// (LAUNCH_DATA_BYTES, or null). Returns only when the title cannot be started.
[[nodiscard]] bool LaunchTitle(const char *path, const void *data);

// Ends the running title and opens the dashboard at page. Does not return.
[[noreturn]] void LaunchDashboard(DashboardPage page);

// Restarts the console from its boot animation. Does not return.
[[noreturn]] void Reboot();

// Switches the console off, as its power button does. Does not return.
[[noreturn]] void PowerOff();

}  // namespace xodk::title
