// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of <xodk/network/settings.hpp>: the console's network settings. Each function calls its C++ twin.

#pragma once

#include <xodk/network/network.h>
#include <stdint.h>

#ifndef __cplusplus
#include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define XODK_NETWORK_SETTINGS_MANUAL_ADDRESS 0x00000004u
#define XODK_NETWORK_SETTINGS_MANUAL_DNS 0x00000008u

typedef struct __attribute__((packed)) xodk_ipv4_configuration {
    xodk_ipv4_address address;
    xodk_ipv4_address subnet_mask;
    xodk_ipv4_address gateway;
    xodk_ipv4_address primary_dns;
    xodk_ipv4_address secondary_dns;
} xodk_ipv4_configuration;

typedef struct __attribute__((packed)) xodk_network_settings {
    uint8_t reserved1[0x28];
    uint8_t hmac[0x14];
    uint32_t header_v2;
    uint32_t flags;
    uint32_t reserved2;
    xodk_ipv4_configuration manual;
    uint8_t reserved3[0x104];
    xodk_ipv4_configuration automatic;
    uint8_t reserved4[0x74];
    uint32_t footer;
} xodk_network_settings;

bool xodk_network_load_settings(xodk_network_settings *settings);
bool xodk_network_save_settings(const xodk_network_settings *settings);

#ifdef __cplusplus
}
#endif
