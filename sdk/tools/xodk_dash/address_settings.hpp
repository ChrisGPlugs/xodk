// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The console's network settings as the ADDRESS INFO tab edits them: DHCP, or a fixed address with its subnet mask,
// gateway and DNS servers. They are the console's own settings (xodk::network::LoadNetworkSettings and
// SaveNetworkSettings, the hard disk's network config sector the dashboard keeps, signed as it expects), so every title
// that starts the network with the console's settings uses them too.

#pragma once

#include <array>
#include <string>
#include <xodk/network/network.hpp>

namespace dash::address_settings {

// The addresses in the order the tab lists them.
enum class Address : uint8_t {
    ADDRESS,
    SUBNET_MASK,
    GATEWAY,
    PRIMARY_DNS,
    SECONDARY_DNS,
};
inline constexpr int ADDRESS_COUNT = 5;

struct Editable {
    bool manual;  // a fixed address; else DHCP
    std::array<xodk::network::Ipv4Address, ADDRESS_COUNT> addresses;
};

// The settings saved; for a console on DHCP with no fixed address saved yet, the addresses it has now, so switching to
// STATIC starts from them.
[[nodiscard]] Editable Load();

// Saves values as the console's settings: a fixed address with its own DNS servers, or DHCP for both. Empty when saved,
// else why not (shown on screen).
[[nodiscard]] std::string Save(const Editable &values);

}  // namespace dash::address_settings
