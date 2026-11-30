// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The NIC as an lwIP network interface, for the network set-up (network_setup.cpp).

#pragma once

#include <lwip/netif.h>

namespace xodk::network::nic {

// lwIP's netif_add callback for the NIC: starts the NIC and fills in the interface (name "xb", MTU 1500, the NIC's MAC
// address, ARP, the link state). ERR_IF when the NIC does not start.
err_t InitializeInterface(struct netif *interface);

}  // namespace xodk::network::nic
