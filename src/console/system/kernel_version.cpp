// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The running kernel's version, from its XboxKrnlVersion export (ordinal 324, a data export every stock kernel has).

#include <cstdio>
#include <xodk/console/system.hpp>
#include "runtime/kernel/kernel.h"

namespace xodk::console::system {

KernelVersion GetKernelVersion()
{
    return KernelVersion{XboxKrnlVersion.Major, XboxKrnlVersion.Minor, XboxKrnlVersion.Build, XboxKrnlVersion.Qfe};
}

std::string FormatKernelVersion(const KernelVersion &version)
{
    char text[24];
    std::snprintf(text, sizeof(text), "%u.%u.%u.%u", version.major, version.minor, version.build, version.qfe);
    return text;
}

}  // namespace xodk::console::system
