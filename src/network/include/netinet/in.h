// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// <netinet/in.h> (POSIX.1-2024): the Internet address types, protocols and byte order functions, which
// sys/_socket_definitions.h holds for the POSIX and Winsock headers alike. Valid C17 and C++20.
#pragma once

#ifdef _XODK_WINSOCK_NAMES
#error "A source file uses either winsock2.h or the POSIX socket headers (sys/socket.h, netdb.h, poll.h, ...), not both"
#endif
#define _XODK_POSIX_SOCKET_NAMES 1
#include <sys/_socket_definitions.h>

#ifdef __cplusplus
extern "C" {
#endif

extern const struct in6_addr in6addr_any;
extern const struct in6_addr in6addr_loopback;

#define IN6_IS_ADDR_UNSPECIFIED(address) \
    ((address)->__in6_union.__s6_addr32[0] == 0 && (address)->__in6_union.__s6_addr32[1] == 0 && \
     (address)->__in6_union.__s6_addr32[2] == 0 && (address)->__in6_union.__s6_addr32[3] == 0)
#define IN6_IS_ADDR_LOOPBACK(address) \
    ((address)->__in6_union.__s6_addr32[0] == 0 && (address)->__in6_union.__s6_addr32[1] == 0 && \
     (address)->__in6_union.__s6_addr32[2] == 0 && (address)->__in6_union.__s6_addr32[3] == htonl(1))
#define IN6_IS_ADDR_V4MAPPED(address) \
    ((address)->__in6_union.__s6_addr32[0] == 0 && (address)->__in6_union.__s6_addr32[1] == 0 && \
     (address)->__in6_union.__s6_addr32[2] == htonl(0x0000FFFF))

#ifdef __cplusplus
}
#endif
