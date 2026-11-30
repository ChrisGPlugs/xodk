usb
===

![screenshot](screenshot.png)

USB below the controller driver: it starts the USB host (`xodk::input::usb::Start`), polls its hubs (`PollHubs`) and prints
a line for each device plugged in or out (`NextDeviceEvent`) with its hub port and vendor and product IDs. Controllers,
memory units and other USB devices show up. No controls; plug devices in and out at any time.

A rewrite on XODK's C++ API of nxdk's [usb](https://github.com/XboxDev/nxdk/tree/master/samples/usb) sample by Ryan
Wendland (Ryzee119, 2021). nxdk's samples are MIT, as nxdk (THIRD_PARTY.md); so is XODK's version.
