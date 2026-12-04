// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The network settings the IP ADDRESS tab edits, two independent sets:
// - the console's own: DHCP, or a fixed address with its subnet mask, gateway and DNS servers. They are the console's
//   settings (xodk::network::LoadNetworkSettings and SaveNetworkSettings, the hard disk's network config sector the
//   dashboard keeps, signed as it expects), so the dash's FTP server and every title that starts the network with the
//   console's settings use them.
// - OXOS's debugger's (oxos_gdb, which has a network card address of its own): DHCP, or a fixed address, as static_ip in
//   C:\OXOS\extensions\oxos_gdb.ini (an address only: no mask or gateway; empty for DHCP). It takes it at the next
//   launch.

#pragma once

#include <array>
#include <cstdint>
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
    bool operator==(const Editable &other) const = default;
};

// The debugger's address setting.
struct DebuggerAddress {
    bool manual;                       // a fixed address; else DHCP
    xodk::network::Ipv4Address address;  // the fixed address (kept while on DHCP, for the next switch)

    bool operator==(const DebuggerAddress &other) const = default;
};

// The settings saved; for a console on DHCP with no fixed address saved yet, the addresses it has now, so switching to
// STATIC starts from them.
[[nodiscard]] Editable Load();

// Saves values as the console's settings: a fixed address with its own DNS servers, or DHCP for both. Empty when saved,
// else why not (shown on screen).
[[nodiscard]] std::string Save(const Editable &values);

// The debugger's setting as its settings file has it; DHCP when the file or the line is not there, with the address
// DHCP gave it (from its status line) when it has one, so switching to STATIC starts from it.
[[nodiscard]] DebuggerAddress LoadDebugger();

// Writes the debugger's setting into its settings file, every other line kept. Empty when saved, else why not.
[[nodiscard]] std::string SaveDebugger(const DebuggerAddress &value);

}  // namespace dash::address_settings
