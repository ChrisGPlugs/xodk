// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// What the standard socket functions (socket_functions.cpp, waiting.cpp, name_lookup.cpp) and the Winsock ones
// (winsock.cpp) share, in plain types: a source file sees either the POSIX or the Winsock socket headers, never both
// (sys/_socket_definitions.h), so what they share cannot use either family's types.

#pragma once

#include <cstddef>

namespace xodk::network::socket_api {

// One descriptor to wait on and what it came to. Files and the console are always readable and writable.
struct DescriptorWait {
    int descriptor;
    bool wantRead;
    bool wantWrite;
    bool readable;
    bool writable;
    bool failed;      // a socket with a pending error (a failed connect)
    bool invalid;     // not an open descriptor
};

// Waits up to timeout milliseconds (-1: as long as it takes) until one of waits is ready; the number ready, 0 on
// time-out, -1 with errno (waiting.cpp).
[[nodiscard]] int WaitOnDescriptors(DescriptorWait *waits, size_t count, int timeout);

// Starts the network when the title has not, for the first socket or look-up; false with errno ENETDOWN when it does
// not start (socket_functions.cpp).
[[nodiscard]] bool StartNetworkForSockets();

}  // namespace xodk::network::socket_api
