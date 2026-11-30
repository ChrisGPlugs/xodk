// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The USB host library (libusbohci, third_party/libusbohci, Apache-2.0) with the Xbox's configuration
// ("input/usb/usb_host_config.h"), for titles that use its class drivers (HID, mass storage, CDC, audio, video) or its
// device-level calls directly. Pads and remotes go through <xodk/input/xid.hpp>; starting the stack and watching
// devices through <xodk/input/usb.hpp>. Valid C and C++.

#pragma once

#ifndef USBH_USE_EXTERNAL_CONFIG
#define USBH_USE_EXTERNAL_CONFIG "input/usb/usb_host_config.h"
#endif

// The library's headers keep their upstream names (usb.h, hub.h, config.h), so they are named by path rather than put
// on the include path, where they would shadow XODK's own headers. Private to XODK: titles use <xodk/input/...>.
#include "../../../../third_party/libusbohci/inc/usbh_lib.h"
#include "../../../../third_party/libusbohci/inc/hub.h"
#include "../../../../third_party/libusbohci/inc/usbh_hid.h"
#include "../../../../third_party/libusbohci/inc/usbh_msc.h"
#include "../../../../third_party/libusbohci/inc/usbh_cdc.h"
#include "../../../../third_party/libusbohci/inc/usbh_uac.h"
#include "../../../../third_party/libusbohci/inc/usbh_uvc.h"
