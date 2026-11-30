// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of <xodk/network/network.hpp>: starting the network and reading its addresses. Each function calls its C++
// twin.

#pragma once

#include <stddef.h>
#include <stdint.h>
#ifndef __cplusplus
#include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

// --- Addresses

// An IPv4 address, its octets in the order they are written.
typedef struct xodk_ipv4_address {
    uint8_t octets[4];
} xodk_ipv4_address;

// The longest dotted address and its terminating zero ("255.255.255.255").
#define XODK_IPV4_ADDRESS_TEXT_BYTES 16

// Writes the address in dotted form to text (XODK_IPV4_ADDRESS_TEXT_BYTES) and returns text.
char *xodk_network_format_address(xodk_ipv4_address address, char *text);
// Reads a dotted address; false when text is not one.
bool xodk_network_parse_address(const char *text, xodk_ipv4_address *address);

// --- Starting the network

typedef enum xodk_network_address_mode {
    XODK_NETWORK_CONSOLE_SETTINGS,
    XODK_NETWORK_DHCP,
    XODK_NETWORK_STATIC,
} xodk_network_address_mode;

typedef struct xodk_ipv4_settings {
    xodk_network_address_mode mode;
    xodk_ipv4_address address;
    xodk_ipv4_address gateway;
    xodk_ipv4_address subnet_mask;
    xodk_ipv4_address primary_dns;
    xodk_ipv4_address secondary_dns;
} xodk_ipv4_settings;

typedef enum xodk_network_initialize_result {
    XODK_NETWORK_INITIALIZE_SUCCESS,
    XODK_NETWORK_INITIALIZE_SETTINGS_UNREADABLE,
    XODK_NETWORK_INITIALIZE_INTERFACE_FAILED,
    XODK_NETWORK_INITIALIZE_NO_DHCP_ADDRESS,
} xodk_network_initialize_result;

const char *xodk_network_describe_initialize_result(xodk_network_initialize_result result);
xodk_network_initialize_result xodk_network_initialize(const xodk_ipv4_settings *settings);
void xodk_network_shutdown(void);
bool xodk_network_is_started(void);

// --- The console's addresses

typedef struct xodk_network_interface_addresses {
    xodk_ipv4_address address;
    xodk_ipv4_address subnet_mask;
    xodk_ipv4_address gateway;
    xodk_ipv4_address primary_dns;
    xodk_ipv4_address secondary_dns;
    uint8_t mac_address[6];
    bool link_up;
} xodk_network_interface_addresses;

void xodk_network_get_addresses(xodk_network_interface_addresses *addresses);

#ifdef __cplusplus
}
#endif
