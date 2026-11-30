// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Loading and saving the console's network settings for the ADDRESS INFO tab (address_settings.hpp).

#include "address_settings.hpp"

#include <xodk.hpp>

namespace dash::address_settings {

namespace {

bool IsSet(const xodk::network::Ipv4Address &address)
{
    return address != xodk::network::ANY_ADDRESS;
}

}  // namespace

Editable Load()
{
    Editable values{false, {}};
    xodk::network::NetworkSettings saved{};
    if (!xodk::network::LoadNetworkSettings(&saved))
        return values;
    values.manual = (saved.flags & xodk::network::SETTINGS_MANUAL_ADDRESS) != 0;
    values.addresses = {saved.manual.address, saved.manual.subnetMask, saved.manual.gateway, saved.manual.primaryDns, saved.manual.secondaryDns};
    if (!values.manual && !IsSet(saved.manual.address) && xodk::network::IsStarted()) {
        xodk::network::InterfaceAddresses now = xodk::network::GetAddresses();
        values.addresses = {now.address, now.subnetMask, now.gateway, now.primaryDns, now.secondaryDns};
    }
    return values;
}

std::string Save(const Editable &values)
{
    xodk::network::NetworkSettings settings{};
    if (!xodk::network::LoadNetworkSettings(&settings))
        return "THE SETTINGS COULD NOT BE READ";
    constexpr uint32_t MANUAL = xodk::network::SETTINGS_MANUAL_ADDRESS | xodk::network::SETTINGS_MANUAL_DNS;
    if (values.manual) {
        const auto &addresses = values.addresses;
        if (!IsSet(addresses[static_cast<int>(Address::ADDRESS)]) || !IsSet(addresses[static_cast<int>(Address::SUBNET_MASK)]))
            return "A FIXED ADDRESS NEEDS AN ADDRESS AND A MASK";
        settings.flags |= MANUAL;
        settings.manual.address = addresses[static_cast<int>(Address::ADDRESS)];
        settings.manual.subnetMask = addresses[static_cast<int>(Address::SUBNET_MASK)];
        settings.manual.gateway = addresses[static_cast<int>(Address::GATEWAY)];
        settings.manual.primaryDns = addresses[static_cast<int>(Address::PRIMARY_DNS)];
        settings.manual.secondaryDns = addresses[static_cast<int>(Address::SECONDARY_DNS)];
    } else {
        // DHCP gives the DNS servers too; the fixed addresses stay saved for the next switch to STATIC.
        settings.flags &= ~MANUAL;
    }
    if (!xodk::network::SaveNetworkSettings(settings))
        return "THE SETTINGS COULD NOT BE WRITTEN";
    return "";
}

}  // namespace dash::address_settings
