// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// What the title folder's files share, beside the public API (<xodk/title/title.hpp>).

#pragma once

#include <cstddef>
#include "runtime/kernel/kernel.h"

namespace xodk::title {

// The launch data page is one page of contiguous memory that survives a quick reboot.
inline constexpr size_t LAUNCH_PAGE_BYTES = 0x1000;

static_assert(sizeof(LAUNCH_DATA_PAGE) == LAUNCH_PAGE_BYTES);
static_assert(offsetof(LAUNCH_DATA_PAGE, LaunchData) == LAUNCH_PAGE_BYTES - 3072);

// The kernel's launch data page, allocated (and marked as started by the dashboard) when the title was started without
// one. Null when no memory is left.
[[nodiscard]] PLAUNCH_DATA_PAGE GetLaunchPage();

}  // namespace xodk::title
