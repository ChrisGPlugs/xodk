// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of <xodk/network/nic.hpp>: the console's ethernet controller. Each function calls its C++ twin.

#pragma once

#include <stddef.h>
#include <stdint.h>

#ifndef __cplusplus
#include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define XODK_NIC_RECEIVE_BUFFER_BYTES 2048
#define XODK_NIC_MAX_BUFFERS_PER_PACKET 4

typedef enum xodk_nic_start_result {
    XODK_NIC_START_SUCCESS,
    XODK_NIC_START_OUT_OF_MEMORY,
    XODK_NIC_START_NO_MAC_ADDRESS,
    XODK_NIC_START_TRANSCEIVER_FAILED,
    XODK_NIC_START_INTERRUPT_TAKEN,
    XODK_NIC_START_ALREADY_RUNNING,
} xodk_nic_start_result;

typedef void (*xodk_nic_receive_callback)(void *buffer, uint16_t length);
typedef void (*xodk_nic_transmit_callback)(void *context);
typedef void (*xodk_nic_link_callback)(bool link_up);

typedef struct xodk_nic_transmit_buffer {
    void *address;
    size_t length;
    xodk_nic_transmit_callback callback;
    void *context;
} xodk_nic_transmit_buffer;

const char *xodk_nic_describe_start_result(xodk_nic_start_result result);
xodk_nic_start_result xodk_nic_start(size_t receive_buffer_count, xodk_nic_receive_callback received, size_t transmit_queue_size,
                                     xodk_nic_link_callback link_changed);
void xodk_nic_stop(void);
void xodk_nic_pause_transfers(void);
void xodk_nic_resume_transfers(void);
const uint8_t *xodk_nic_get_mac_address(void);
bool xodk_nic_reserve_transmit_buffers(size_t count);
void xodk_nic_submit_transmit_buffers(const xodk_nic_transmit_buffer *buffers, size_t count);
void xodk_nic_release_receive_buffer(void *buffer);
bool xodk_nic_is_link_up(void);

#ifdef __cplusplus
}
#endif
