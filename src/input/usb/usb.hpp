// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2021 Ryan Wendland
// SPDX-FileCopyrightText: 2026 XODK contributors

// The USB host: starting and stopping the USB controller and its stack, walking the hubs for devices that came or went,
// and those arrivals and departures as events. The controller's ports are the four controller ports (through the
// console's internal hub on later revisions). Pads and remotes: <xodk/input/xid.hpp>. The C API is <xodk/input/usb.h>.

#pragma once

#include <cstdint>

namespace xodk::input::usb {

// A device that was plugged in or out: the hub port it is on, its USB vendor and product.
struct DeviceEvent {
    uint32_t port;
    uint16_t vendorId;
    uint16_t productId;
    bool connected;
};

// The hub walk interval drivers that walk the hubs themselves (SDL's gamepad backend) use by default.
inline constexpr uint32_t DEFAULT_HUB_POLL_INTERVAL_MS = 100;

// Starts the controller and the stack (once; later calls do nothing).
void Start();

// Stops them; their devices are gone.
void Stop();

// Walks the hubs: enumerates devices that came, removes those that went, and runs the class drivers' probes. Devices
// only appear and go when a title calls this. Returns true when a port changed (a device came, went, or is still being
// set up), so a caller waiting for the devices at start-up can tell when the hubs have settled.
bool PollHubs();

// Takes the oldest device event; false when there is none. Up to 16 events are kept; more are dropped.
[[nodiscard]] bool NextDeviceEvent(DeviceEvent *event);

// How often drivers that walk the hubs themselves do it, in milliseconds (0: never; reports from connected devices still
// arrive). A long-running title lowers this while it waits: each walk costs time and allocations.
void SetHubPollInterval(uint32_t milliseconds);
[[nodiscard]] uint32_t GetHubPollInterval();

}  // namespace xodk::input::usb
