// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2021 Luke Usher
// SPDX-FileCopyrightText: 2022 Stefan Schmidt
// SPDX-FileCopyrightText: 2026 XODK contributors

// The console's network settings, as the dashboard keeps them in the hard disk's first config sector: whether the
// address and DNS servers are set by hand, and what they are. The C API is <xodk/network/settings.h>.

#pragma once

#include <cstddef>
#include <cstdint>
#include <xodk/network/network.hpp>

namespace xodk::network {

// Flags in NetworkSettings::flags: the address (and mask and gateway), and the DNS servers, are set by hand rather than
// by DHCP.
inline constexpr uint32_t SETTINGS_MANUAL_ADDRESS = 0x00000004;
inline constexpr uint32_t SETTINGS_MANUAL_DNS = 0x00000008;

// A set of IPv4 addresses as the config sector stores them.
struct [[gnu::packed]] Ipv4Configuration {
    Ipv4Address address;
    Ipv4Address subnetMask;
    Ipv4Address gateway;
    Ipv4Address primaryDns;
    Ipv4Address secondaryDns;
};

// The config sector's data as the dashboard writes it. The fields named reserved are the dashboard's and are kept as
// they are.
struct [[gnu::packed]] NetworkSettings {
    uint8_t reserved1[0x28];
    uint8_t hmac[0x14];
    uint32_t headerV2;
    uint32_t flags;
    uint32_t reserved2;
    Ipv4Configuration manual;
    uint8_t reserved3[0x104];
    Ipv4Configuration automatic;
    uint8_t reserved4[0x74];
    uint32_t footer;
};

static_assert(sizeof(NetworkSettings) == 492);
static_assert(offsetof(NetworkSettings, flags) == 0x40);
static_assert(offsetof(NetworkSettings, manual) == 0x48);

// Reads the settings; settings the dashboard never saved read as all zeros (DHCP). False when the disk cannot be read.
[[nodiscard]] bool LoadNetworkSettings(NetworkSettings *settings);

// Writes the settings, signed with the console's hard disk key as the dashboard expects.
[[nodiscard]] bool SaveNetworkSettings(const NetworkSettings &settings);

}  // namespace xodk::network
