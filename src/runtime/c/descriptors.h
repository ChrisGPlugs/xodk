// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Sockets in the C runtime's descriptor table (files.cpp): files and sockets share one table, so a socket is a small
// descriptor like a file, and close, read, write, fcntl, ioctl, fstat and isatty work on both. The network area
// (src/network/socket_api) puts its sockets in the table and gives the runtime its operations on them; the runtime
// does not link the network.
#pragma once

#include <stddef.h>
#include <sys/types.h>

namespace xodk::runtime::c {

// What the network does with one of its sockets, named by the network's own number for it. Each returns what the
// POSIX function of its name returns (-1 with errno set on failure).
struct SocketOperations {
    int (*close)(int networkSocket);
    ssize_t (*read)(int networkSocket, void *buffer, size_t length);
    ssize_t (*write)(int networkSocket, const void *buffer, size_t length);
    int (*setNonBlocking)(int networkSocket, bool nonBlocking);
    // ioctl's other requests (FIONREAD); FIONBIO goes to setNonBlocking.
    int (*control)(int networkSocket, unsigned long request, void *argument);
};

// Sets the operations; the network calls it before it adds its first socket. operations must stay valid.
void SetSocketOperations(const SocketOperations *operations);

// A descriptor for the network's socket; -1 (errno EMFILE) when the table is full.
[[nodiscard]] int AddSocketDescriptor(int networkSocket);

// The network's socket behind descriptor; -1 with errno EBADF when it is not open, ENOTSOCK when it is a file.
[[nodiscard]] int NetworkSocketOf(int descriptor);

// Whether descriptor is open, as a file, a socket or the console's (0, 1, 2).
[[nodiscard]] bool IsOpenDescriptor(int descriptor);

// Whether descriptor is a socket set to non-blocking (fcntl O_NONBLOCK or ioctl FIONBIO).
[[nodiscard]] bool IsNonBlockingSocket(int descriptor);

}  // namespace xodk::runtime::c
