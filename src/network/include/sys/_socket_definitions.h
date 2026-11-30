// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// What the standard socket headers (<sys/socket.h>, <netinet/in.h>, <arpa/inet.h>, <netdb.h>, ...) and the Winsock
// headers (<winsock2.h>, <ws2tcpip.h>) share: the address types, the constants and the byte order functions. Not for
// including directly. Written from POSIX.1-2024 and the public Windows Sockets documentation; the constants take the
// values BSD and Winsock share, so one implementation (src/network/socket_api) serves both families.
//
// A source file uses one family: the POSIX names (socket() returns int, send() takes void *) or the Winsock ones
// (SOCKET, send() takes char *), since the two declare the same functions with different types. Including both stops
// the build with a message. IPv4 only for now: IPv6's types are here so that code naming them compiles, but an IPv6
// socket fails with EAFNOSUPPORT (IPv6 is parked). Valid C17 and C++20.
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// --- Types

typedef uint16_t sa_family_t;
typedef uint16_t in_port_t;
typedef uint32_t in_addr_t;
#ifdef _XODK_WINSOCK_NAMES
typedef int socklen_t;
#else
typedef unsigned int socklen_t;
#endif

// An IPv4 address in network byte order. Winsock code also reaches it as S_un.S_addr and its bytes as S_un.S_un_b.
#ifdef _XODK_WINSOCK_NAMES
struct in_addr {
    union {
        struct {
            uint8_t s_b1, s_b2, s_b3, s_b4;
        } S_un_b;
        struct {
            uint16_t s_w1, s_w2;
        } S_un_w;
        uint32_t S_addr;
    } S_un;
};
#define s_addr S_un.S_addr
#else
struct in_addr {
    in_addr_t s_addr;
};
#endif

struct in6_addr {
    union {
        uint8_t __s6_addr8[16];
        uint16_t __s6_addr16[8];
        uint32_t __s6_addr32[4];
    } __in6_union;
};
#define s6_addr __in6_union.__s6_addr8

struct sockaddr {
    sa_family_t sa_family;
    char sa_data[14];
};

struct sockaddr_in {
    sa_family_t sin_family;
    in_port_t sin_port;
    struct in_addr sin_addr;
    char sin_zero[8];
};

struct sockaddr_in6 {
    sa_family_t sin6_family;
    in_port_t sin6_port;
    uint32_t sin6_flowinfo;
    struct in6_addr sin6_addr;
    uint32_t sin6_scope_id;
};

// Room for any address.
struct sockaddr_storage {
    sa_family_t ss_family;
    char __ss_padding[6];
    int64_t __ss_align;
    char __ss_padding2[112];
};

// SO_LINGER's value.
struct linger {
    int l_onoff;
    int l_linger;
};

// One answer of getaddrinfo, in the field order BSD and Winsock use.
struct addrinfo {
    int ai_flags;
    int ai_family;
    int ai_socktype;
    int ai_protocol;
#ifdef _XODK_WINSOCK_NAMES
    size_t ai_addrlen;
#else
    socklen_t ai_addrlen;
#endif
    char *ai_canonname;
    struct sockaddr *ai_addr;
    struct addrinfo *ai_next;
};

// gethostbyname's answer.
struct hostent {
    char *h_name;
    char **h_aliases;
    int h_addrtype;
    int h_length;
    char **h_addr_list;
};
#define h_addr h_addr_list[0]

// getservbyname's answer.
struct servent {
    char *s_name;
    char **s_aliases;
    int s_port;
    char *s_proto;
};

// --- Families, types, protocols

#define AF_UNSPEC 0
#define AF_UNIX 1
#define AF_INET 2
#define AF_INET6 23
#define PF_UNSPEC AF_UNSPEC
#define PF_UNIX AF_UNIX
#define PF_INET AF_INET
#define PF_INET6 AF_INET6

#define SOCK_STREAM 1
#define SOCK_DGRAM 2
#define SOCK_RAW 3
// Or'ed into socket()'s type (as on Linux and the BSDs): the socket starts non-blocking; close-on-exec means nothing
// on the console.
#define SOCK_NONBLOCK 0x10000000
#define SOCK_CLOEXEC 0x20000000

#define IPPROTO_IP 0
#define IPPROTO_ICMP 1
#define IPPROTO_TCP 6
#define IPPROTO_UDP 17
#define IPPROTO_IPV6 41
#define IPPROTO_RAW 255

// --- Socket options (setsockopt, getsockopt)

#define SOL_SOCKET 0xFFFF
#define SO_DEBUG 0x0001
#define SO_ACCEPTCONN 0x0002
#define SO_REUSEADDR 0x0004
#define SO_KEEPALIVE 0x0008
#define SO_DONTROUTE 0x0010
#define SO_BROADCAST 0x0020
#define SO_LINGER 0x0080
#define SO_OOBINLINE 0x0100
#define SO_REUSEPORT 0x0200
#define SO_SNDBUF 0x1001
#define SO_RCVBUF 0x1002
#define SO_SNDLOWAT 0x1003
#define SO_RCVLOWAT 0x1004
// A struct timeval, or (as Winsock code passes it) a 4-byte count of milliseconds: told apart by the option's length.
#define SO_SNDTIMEO 0x1005
#define SO_RCVTIMEO 0x1006
#define SO_ERROR 0x1007
#define SO_TYPE 0x1008

#define TCP_NODELAY 0x0001
#define TCP_KEEPIDLE 0x0003
#define TCP_KEEPCNT 0x0010
#define TCP_KEEPINTVL 0x0011

#define IP_TOS 3
#define IP_TTL 4
#define IPV6_V6ONLY 27

// --- Transfers and shutdown

#define MSG_OOB 0x0001
#define MSG_PEEK 0x0002
#define MSG_DONTROUTE 0x0004
#define MSG_WAITALL 0x0008
#define MSG_DONTWAIT 0x0040
#define MSG_TRUNC 0x0100
#define MSG_CTRUNC 0x0200
// There are no signals on the console, so a send to a closed connection never raises SIGPIPE; accepted and ignored.
#define MSG_NOSIGNAL 0x4000

#define SOMAXCONN 128

// ioctl's (and Winsock's ioctlsocket's) requests: an int (u_long) argument for each.
#ifndef FIONBIO
#define FIONREAD 0x4004667F
#define FIONBIO 0x8004667E
#endif

// --- Addresses

#define INADDR_ANY ((in_addr_t)0x00000000)
#define INADDR_LOOPBACK ((in_addr_t)0x7F000001)
#define INADDR_BROADCAST ((in_addr_t)0xFFFFFFFF)
#define INADDR_NONE ((in_addr_t)0xFFFFFFFF)
#define INET_ADDRSTRLEN 16
#define INET6_ADDRSTRLEN 46

#define IN6ADDR_ANY_INIT {{{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}}}
#define IN6ADDR_LOOPBACK_INIT {{{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}}}

// --- Names (getaddrinfo, getnameinfo, gethostbyname)

#define AI_PASSIVE 0x0001
#define AI_CANONNAME 0x0002
#define AI_NUMERICHOST 0x0004
#define AI_NUMERICSERV 0x0008
#define AI_ALL 0x0100
#define AI_ADDRCONFIG 0x0400
#define AI_V4MAPPED 0x0800

#define NI_NOFQDN 0x01
#define NI_NUMERICHOST 0x02
#define NI_NAMEREQD 0x04
#define NI_NUMERICSERV 0x08
#define NI_DGRAM 0x10
#define NI_MAXHOST 1025
#define NI_MAXSERV 32

// getaddrinfo's and getnameinfo's errors: Winsock's numbers, which its code compares with WSAGetLastError() as well.
#define EAI_MEMORY 8
#define EAI_BADFLAGS 10022
#define EAI_SOCKTYPE 10044
#define EAI_FAMILY 10047
#define EAI_OVERFLOW 10055
#define EAI_SERVICE 10109
#define EAI_NONAME 11001
#define EAI_NODATA EAI_NONAME
#define EAI_AGAIN 11002
#define EAI_FAIL 11003
#define EAI_SYSTEM 11999

// gethostbyname's errors (h_errno).
#define HOST_NOT_FOUND 11001
#define TRY_AGAIN 11002
#define NO_RECOVERY 11003
#define NO_DATA 11004
#define NO_ADDRESS NO_DATA

// --- Byte order: the console is little-endian, the network big-endian

static inline uint16_t htons(uint16_t value)
{
    return __builtin_bswap16(value);
}

static inline uint16_t ntohs(uint16_t value)
{
    return __builtin_bswap16(value);
}

static inline uint32_t htonl(uint32_t value)
{
    return __builtin_bswap32(value);
}

static inline uint32_t ntohl(uint32_t value)
{
    return __builtin_bswap32(value);
}

#ifdef __cplusplus
}
#endif
