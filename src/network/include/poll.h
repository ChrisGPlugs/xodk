// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// <poll.h> (POSIX.1-2024): waiting on sockets (files and the console are always ready). It takes the place of
// picolibc's, with the same values. Not with <winsock2.h> in the same source file, which has WSAPoll. Valid C17 and
// C++20.
#pragma once

#ifdef _XODK_WINSOCK_NAMES
#error "A source file uses either winsock2.h or the POSIX socket headers (sys/socket.h, netdb.h, poll.h, ...), not both"
#endif
#define _XODK_POSIX_SOCKET_NAMES 1
#include <sys/_socket_definitions.h>

#ifdef __cplusplus
extern "C" {
#endif

struct pollfd {
    int fd;
    short events;
    short revents;
};

typedef unsigned int nfds_t;

#define POLLIN 0x0001
#define POLLPRI 0x0002
#define POLLOUT 0x0004
#define POLLERR 0x0008
#define POLLHUP 0x0010
#define POLLNVAL 0x0020
#define POLLRDNORM 0x0040
#define POLLRDBAND 0x0080
#define POLLWRNORM 0x0100
#define POLLWRBAND 0x0200

// Waits up to timeout milliseconds (-1: as long as it takes) until one of the count descriptors has what its events
// ask for; returns how many have revents set, 0 on time-out, -1 with errno. A negative fd is skipped.
int poll(struct pollfd *descriptors, nfds_t count, int timeout);

#ifdef __cplusplus
}
#endif
