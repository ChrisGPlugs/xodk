// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The BSD socket interface SDL_net's POSIX code is written against, on lwIP's socket layer: lwIP's own names
// (LWIP_COMPAT_SOCKETS and LWIP_POSIX_SOCKETS_IO_NAMES turn socket(), poll(), fcntl(), close() and the rest into lwip_*
// calls), plus what lwIP does not have, from sdl_net_support.cpp: numeric getnameinfo(), gai_strerror(), and
// getifaddrs() listing the console's address from xodk::network. The headers SDL_net.c includes (<sys/socket.h>,
// <netdb.h>, <poll.h>, <fcntl.h>, <ifaddrs.h>, ...) are in net/include and all include this one. Valid C: SDL_net.c is C.
// Private to SDL_net's build; titles never see it.

#pragma once

#include <lwip/if_api.h>
#include <lwip/inet.h>
#include <lwip/netdb.h>
#include <lwip/sockets.h>

#ifdef __cplusplus
extern "C" {
#endif

// --- Interface flags (struct ifaddrs's ifa_flags)

#define IFF_UP 0x1
#define IFF_BROADCAST 0x2

// --- Socket options lwIP does not have (setsockopt() reports ENOPROTOOPT; SDL_net carries on without them)

#define IPV6_MULTICAST_IF 17

// --- getnameinfo() and getaddrinfo() errors beyond lwIP's

#define NI_NUMERICHOST 0x1
#define NI_NUMERICSERV 0x2
#define EAI_OVERFLOW 205  // the result does not fit the caller's buffer
#define EAI_SYSTEM 206    // errno has the reason

// --- The console's interfaces

struct ifaddrs {
    struct ifaddrs *ifa_next;
    char *ifa_name;
    unsigned int ifa_flags;
    struct sockaddr *ifa_addr;
    struct sockaddr *ifa_netmask;
    struct sockaddr *ifa_broadaddr;
    void *ifa_data;
};

// Numeric only: the address as text (host) and the port as a number (service); no reverse look-ups.
int xodk_sdl_net_getnameinfo(const struct sockaddr *address, socklen_t addressLength, char *host, socklen_t hostLength,
                             char *service, socklen_t serviceLength, int flags);
const char *xodk_sdl_net_gai_strerror(int error);
// The NIC's interface with its IPv4 address, netmask and broadcast address once the network has started; an empty list
// before that. The list is freed with xodk_sdl_net_freeifaddrs.
int xodk_sdl_net_getifaddrs(struct ifaddrs **interfaces);
void xodk_sdl_net_freeifaddrs(struct ifaddrs *interfaces);

#define getnameinfo xodk_sdl_net_getnameinfo
#define gai_strerror xodk_sdl_net_gai_strerror
#define getifaddrs xodk_sdl_net_getifaddrs
#define freeifaddrs xodk_sdl_net_freeifaddrs

// --- NET_Init

// SDL_net's own NET_Init, renamed by its build (sdl3_net.mk); the NET_Init titles call starts the network first.
bool xodk_sdl_net_initialize_library(void);

#ifdef __cplusplus
}
#endif
