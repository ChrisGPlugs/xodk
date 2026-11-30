// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of <xodk/input/usb.hpp>: the USB host. Each function calls its C++ twin.

#pragma once

#include <stdint.h>

#ifndef __cplusplus
#include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct xodk_usb_device_event {
    uint32_t port;
    uint16_t vendor_id;
    uint16_t product_id;
    bool connected;
} xodk_usb_device_event;

#define XODK_USB_DEFAULT_HUB_POLL_INTERVAL_MS 100

void xodk_usb_start(void);
void xodk_usb_stop(void);
bool xodk_usb_poll_hubs(void);
bool xodk_usb_next_device_event(xodk_usb_device_event *event);
void xodk_usb_set_hub_poll_interval(uint32_t milliseconds);
uint32_t xodk_usb_get_hub_poll_interval(void);

#ifdef __cplusplus
}
#endif
