// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Starting the network when a standard socket function is first used (network_setup.cpp), for the socket functions and
// SDL_net's NET_Init.

#pragma once

namespace xodk::network {

// Starts the network with the console's settings (Initialize(nullptr)) unless it runs; true when it runs. Thread-safe;
// after a failure the next call tries again.
[[nodiscard]] bool StartOnFirstUse();

}  // namespace xodk::network
