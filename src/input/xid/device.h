// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2020-2025 Ryan Wendland
// SPDX-FileCopyrightText: 2026 XODK contributors

// An XID device as the driver keeps it (the public API sees it as an opaque xid::Device).

#pragma once

#include <cstdint>
#include "input/usb/usb_host.h"
#include <xodk/input/xid.hpp>

namespace xodk::input::xid {

// The XID descriptor (vendor request 6, value 0x4200).
struct [[gnu::packed]] Descriptor {
    uint8_t length;
    uint8_t descriptorType;
    uint16_t xidVersion;
    uint8_t type;
    uint8_t subType;
    uint8_t maxInputReportSize;
    uint8_t maxOutputReportSize;
    uint16_t alternateProductIds[4];
};

static_assert(sizeof(Descriptor) == 16);

// The transfers one device can have queued at once.
inline constexpr size_t MAX_QUEUED_TRANSFERS = 4;

struct Device {
    uint16_t vendorId;
    uint16_t productId;
    Descriptor descriptor;
    UTR_T *transfers[MAX_QUEUED_TRANSFERS];
    IFACE_T *interface;
    uint32_t uniqueId;
    Device *next;
    // The newest input report, written by the read's completion (in the USB DPC).
    uint8_t report[MAX_REPORT_BYTES];
    uint32_t reportLength;
    volatile bool newReport;
    volatile bool readRunning;
};

}  // namespace xodk::input::xid
