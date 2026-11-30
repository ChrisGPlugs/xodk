// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// What the storage folder offers the rest of XODK, beside its public API (<xodk/console/storage.hpp>).

#pragma once

namespace xodk::console::storage {

// Maps D: to the running title's own folder, as every title starts with it, replacing a D: left by whatever started it
// (the kernel maps none for a title it starts as the dashboard); a title started from the disc keeps D: as the disc.
// Called by the C runtime's start-up.
void MountTitleDrive();

}  // namespace xodk::console::storage
