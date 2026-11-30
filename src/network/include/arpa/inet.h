// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// <arpa/inet.h> (POSIX.1-2024): addresses as text and back, and the byte order functions. IPv4; inet_pton and
// inet_ntop also take AF_INET6 addresses as text (IPv6 sockets are parked). It takes the place of picolibc's, which
// has only the byte order macros. Valid C17 and C++20.
#pragma once

#ifdef _XODK_WINSOCK_NAMES
#error "A source file uses either winsock2.h or the POSIX socket headers (sys/socket.h, netdb.h, poll.h, ...), not both"
#endif
#define _XODK_POSIX_SOCKET_NAMES 1
#include <sys/_socket_definitions.h>

#ifdef __cplusplus
extern "C" {
#endif

// The address in dotted form ("10.0.2.2"), or INADDR_NONE when text is not one (so "255.255.255.255" is not told
// apart, as POSIX says). Like the BSDs, it also takes the shortened forms ("10.1", "0x7f.1").
in_addr_t inet_addr(const char *text);
// As inet_addr, but 1 on success and 0 on failure, so every address can be read.
int inet_aton(const char *text, struct in_addr *address);
// The address in dotted form, in a buffer per thread that the next call overwrites.
char *inet_ntoa(struct in_addr address);
// text as an address of family (AF_INET: dotted decimal only; AF_INET6): 1, 0 when text is not one, -1 (errno
// EAFNOSUPPORT) for another family.
int inet_pton(int family, const char *__restrict text, void *__restrict address);
// The address as text in buffer (size bytes; INET_ADDRSTRLEN or INET6_ADDRSTRLEN are enough); null with errno ENOSPC
// when it does not fit, EAFNOSUPPORT for another family.
const char *inet_ntop(int family, const void *__restrict address, char *__restrict buffer, socklen_t size);

#ifdef __cplusplus
}
#endif
