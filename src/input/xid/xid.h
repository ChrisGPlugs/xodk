// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of <xodk/input/xid.hpp>: Xbox input devices. Each function calls its C++ twin.

#pragma once

#include <stddef.h>
#include <stdint.h>

#ifndef __cplusplus
#include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct xodk_xid_device xodk_xid_device;

typedef enum xodk_xid_device_class {
    XODK_XID_CLASS_UNKNOWN = 0x00,
    XODK_XID_CLASS_GAME_CONTROLLER = 0x01,
    XODK_XID_CLASS_DVD_REMOTE = 0x03,
    XODK_XID_CLASS_STEEL_BATTALION = 0x80,
} xodk_xid_device_class;

typedef enum xodk_xid_device_type {
    XODK_XID_TYPE_UNKNOWN = 0x0000,
    XODK_XID_TYPE_DUKE = 0x0101,
    XODK_XID_TYPE_CONTROLLER_S = 0x0102,
    XODK_XID_TYPE_WHEEL = 0x0110,
    XODK_XID_TYPE_ARCADE_STICK = 0x0120,
    XODK_XID_TYPE_DVD_REMOTE = 0x0300,
    XODK_XID_TYPE_STEEL_BATTALION = 0x8001,
} xodk_xid_device_type;

typedef enum xodk_xid_transfer_result {
    XODK_XID_TRANSFER_SUCCESS,
    XODK_XID_TRANSFER_BUSY,
    XODK_XID_TRANSFER_DISCONNECTED,
    XODK_XID_TRANSFER_NO_ENDPOINT,
    XODK_XID_TRANSFER_OUT_OF_MEMORY,
    XODK_XID_TRANSFER_NOT_SUPPORTED,
    XODK_XID_TRANSFER_FAILED,
} xodk_xid_transfer_result;

typedef struct xodk_xid_connection_event {
    uint32_t unique_id;
    uint8_t device_class;
    bool connected;
} xodk_xid_connection_event;

typedef struct __attribute__((packed)) xodk_xid_gamepad_report {
    uint8_t report_id;
    uint8_t length;
    uint16_t buttons;
    uint8_t a;
    uint8_t b;
    uint8_t x;
    uint8_t y;
    uint8_t black;
    uint8_t white;
    uint8_t left_trigger;
    uint8_t right_trigger;
    int16_t left_stick_x;
    int16_t left_stick_y;
    int16_t right_stick_x;
    int16_t right_stick_y;
} xodk_xid_gamepad_report;

#define XODK_XID_GAMEPAD_DPAD_UP (1 << 0)
#define XODK_XID_GAMEPAD_DPAD_DOWN (1 << 1)
#define XODK_XID_GAMEPAD_DPAD_LEFT (1 << 2)
#define XODK_XID_GAMEPAD_DPAD_RIGHT (1 << 3)
#define XODK_XID_GAMEPAD_START (1 << 4)
#define XODK_XID_GAMEPAD_BACK (1 << 5)
#define XODK_XID_GAMEPAD_LEFT_THUMB (1 << 6)
#define XODK_XID_GAMEPAD_RIGHT_THUMB (1 << 7)

#define XODK_XID_MAX_DEVICES 4
#define XODK_XID_MAX_REPORT_BYTES 32

const char *xodk_xid_describe_transfer_result(xodk_xid_transfer_result result);
void xodk_xid_register_driver(void);
bool xodk_xid_next_connection_event(xodk_xid_connection_event *event);
xodk_xid_device *xodk_xid_first_device(void);
xodk_xid_device *xodk_xid_next_device(const xodk_xid_device *device);
xodk_xid_device *xodk_xid_find_device(uint32_t unique_id);
xodk_xid_device_class xodk_xid_get_class(const xodk_xid_device *device);
xodk_xid_device_type xodk_xid_get_type(const xodk_xid_device *device);
uint16_t xodk_xid_get_vendor_id(const xodk_xid_device *device);
uint16_t xodk_xid_get_product_id(const xodk_xid_device *device);
uint32_t xodk_xid_get_unique_id(const xodk_xid_device *device);
int xodk_xid_get_port(const xodk_xid_device *device);
size_t xodk_xid_take_report(xodk_xid_device *device, void *buffer, size_t size);
size_t xodk_xid_peek_report(xodk_xid_device *device, void *buffer, size_t size);
xodk_xid_transfer_result xodk_xid_write(xodk_xid_device *device, const void *report, size_t size);
xodk_xid_transfer_result xodk_xid_rumble(xodk_xid_device *device, uint16_t left_motor, uint16_t right_motor);

#ifdef __cplusplus
}
#endif
