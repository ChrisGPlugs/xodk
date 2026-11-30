// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// What the console's system software says about itself: the version of the kernel it runs (the kernel's XboxKrnlVersion
// export, 1.0.5838.1 for the last stock kernel), and the exports a kernel may have beyond the stock ones, found while the
// title runs. The C API is <xodk/console/system.h>.

#pragma once

#include <cstdint>
#include <string>

namespace xodk::console::system {

// A kernel version, as the kernel reports it.
struct KernelVersion {
    uint16_t major;
    uint16_t minor;
    uint16_t build;
    uint16_t qfe;  // the quick fix: the build's revision
};

// The running kernel's version.
[[nodiscard]] KernelVersion GetKernelVersion();

// A version as "major.minor.build.qfe": "1.0.5838.1".
[[nodiscard]] std::string FormatKernelVersion(const KernelVersion &version);

// The address of the running kernel's export with this ordinal, read from the kernel image's export table, or null
// when the kernel has none. A title links only the stock kernel's exports (the link checks it); this is how it uses an
// export another kernel adds (OXOS's own, from ordinal 400) and still runs on kernels without it.
[[nodiscard]] void *FindKernelExport(uint32_t ordinal);

}  // namespace xodk::console::system
