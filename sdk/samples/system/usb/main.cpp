// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2021 Ryan Wendland
// SPDX-FileCopyrightText: 2026 XODK contributors

// USB devices: starts the USB host, walks the hubs, and prints each device that is plugged in or out with its port,
// vendor and product.

#include <xodk.hpp>

using namespace xodk;
using debug::screen::Print;

int main()
{
    if (!graphics::video::SetMode(640, 480, 32, graphics::video::DEFAULT_REFRESH_HZ))
        return 1;
    input::usb::Start();
    Print("Plug and unplug USB devices to print the USB device VID and PID\n");
    for (;;) {
        input::usb::PollHubs();
        input::usb::DeviceEvent event;
        while (input::usb::NextDeviceEvent(&event)) {
            Print("Device %s USB hub port %lu (VID: %04x PID: %04x)\n", event.connected ? "connected on" : "disconnected from",
                  static_cast<unsigned long>(event.port), event.vendorId, event.productId);
        }
    }
}
