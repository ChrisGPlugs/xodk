// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// <ws2tcpip.h>: Winsock's names for getaddrinfo, getnameinfo, inet_pton and inet_ntop, with their Windows types (see
// <winsock2.h>). Written from Microsoft's public Windows Sockets documentation. Valid C17 and C++20.
#pragma once

#include <winsock2.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct addrinfo ADDRINFOA, *PADDRINFOA;

int getaddrinfo(PCSTR name, PCSTR service, const ADDRINFOA *hints, PADDRINFOA *answers);
void freeaddrinfo(PADDRINFOA answers);
const char *gai_strerror(int error);
int getnameinfo(const SOCKADDR *address, socklen_t length, PCHAR host, DWORD hostLength, PCHAR service, DWORD serviceLength,
                INT flags);
INT inet_pton(INT family, PCSTR text, PVOID address);
PCSTR inet_ntop(INT family, const void *address, PSTR buffer, size_t size);

#define gai_strerrorA gai_strerror
#define InetPtonA inet_pton
#define InetNtopA inet_ntop

#ifdef __cplusplus
}
#endif
