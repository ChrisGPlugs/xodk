// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Starting and stopping the USB host, walking its hubs, and its device events, which the library's connection callbacks
// queue.

#include "input/event_queue.h"

#include <xodk/input/usb.hpp>
#include "input/usb/usb_host.h"

namespace xodk::input::usb {

namespace {

constexpr size_t DEVICE_EVENT_CAPACITY = 16;

bool started = false;
EventQueue<DeviceEvent, DEVICE_EVENT_CAPACITY> deviceEvents;
uint32_t hubPollInterval = DEFAULT_HUB_POLL_INTERVAL_MS;

void QueueEvent(UDEV_T *device, bool connected)
{
    deviceEvents.Push(DeviceEvent{device->port_num, device->descriptor.idVendor, device->descriptor.idProduct, connected});
}

void DeviceConnected(UDEV_T *device, int)
{
    QueueEvent(device, true);
}

void DeviceDisconnected(UDEV_T *device, int)
{
    QueueEvent(device, false);
}

}  // namespace

void Start()
{
    if (started)
        return;
    deviceEvents.Clear();
    usbh_core_init();
    usbh_install_conn_callback(DeviceConnected, DeviceDisconnected);
    started = true;
}

void Stop()
{
    if (!started)
        return;
    usbh_install_conn_callback(nullptr, nullptr);
    usbh_core_deinit();
    started = false;
}

bool PollHubs()
{
    return usbh_pooling_hubs() != 0;
}

bool NextDeviceEvent(DeviceEvent *event)
{
    return deviceEvents.Pop(event);
}

void SetHubPollInterval(uint32_t milliseconds)
{
    hubPollInterval = milliseconds;
}

uint32_t GetHubPollInterval()
{
    return hubPollInterval;
}

}  // namespace xodk::input::usb
