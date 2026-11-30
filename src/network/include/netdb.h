// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// <netdb.h> (POSIX.1-2024): names to addresses. getaddrinfo asks the DNS servers the network was given (by DHCP, the
// console's settings or xodk::network::Initialize) and knows "localhost"; services by number or by a few well-known
// names (http, https, ftp, ...). IPv4 answers only (IPv6 is parked). The first look-up starts the network when the
// title has not; a name then fails with EAI_AGAIN. Thread-safe, apart from gethostbyname and gethostbyaddr, whose
// answer is kept per thread until that thread's next call. Valid C17 and C++20.
#pragma once

#ifdef _XODK_WINSOCK_NAMES
#error "A source file uses either winsock2.h or the POSIX socket headers (sys/socket.h, netdb.h, poll.h, ...), not both"
#endif
#define _XODK_POSIX_SOCKET_NAMES 1
#include <sys/_socket_definitions.h>
#include <sys/socket.h>

#ifdef __cplusplus
extern "C" {
#endif

int getaddrinfo(const char *__restrict name, const char *__restrict service, const struct addrinfo *__restrict hints,
                struct addrinfo **__restrict answers);
void freeaddrinfo(struct addrinfo *answers);
const char *gai_strerror(int error);
// Numeric hosts only (no reverse look-up: a host is its address as text, and NI_NAMEREQD fails with EAI_NONAME);
// services by number or by the well-known names.
int getnameinfo(const struct sockaddr *__restrict address, socklen_t length, char *__restrict host, socklen_t hostLength,
                char *__restrict service, socklen_t serviceLength, int flags);

// The calling thread's error of its last gethostbyname or gethostbyaddr.
int *__xodk_h_errno(void);
#define h_errno (*__xodk_h_errno())

struct hostent *gethostbyname(const char *name);
// The address as its own name (no reverse look-up).
struct hostent *gethostbyaddr(const void *address, socklen_t length, int family);
struct servent *getservbyname(const char *name, const char *protocol);
struct servent *getservbyport(int port, const char *protocol);
const char *hstrerror(int error);

#ifdef __cplusplus
}
#endif
