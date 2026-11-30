// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// <sys/socket.h> (POSIX.1-2024): TCP and UDP sockets over IPv4 on the console's network (src/network/socket_api). A
// socket is a descriptor like a file's: close(), read(), write(), fcntl(O_NONBLOCK), ioctl(FIONBIO), select() and
// poll() work on it. The first socket() starts the network with the console's settings when the title has not
// (xodk::network::Initialize); it fails with ENETDOWN when the network does not start. Every function is thread-safe.
// Not with <winsock2.h> in the same source file (sys/_socket_definitions.h). Valid C17 and C++20.
#pragma once

#ifdef _XODK_WINSOCK_NAMES
#error "A source file uses either winsock2.h or the POSIX socket headers (sys/socket.h, netdb.h, poll.h, ...), not both"
#endif
#define _XODK_POSIX_SOCKET_NAMES 1
#include <sys/_socket_definitions.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SHUT_RD 0
#define SHUT_WR 1
#define SHUT_RDWR 2

int socket(int family, int type, int protocol);
int bind(int socket, const struct sockaddr *address, socklen_t length);
int listen(int socket, int backlog);
int accept(int socket, struct sockaddr *__restrict address, socklen_t *__restrict length);
int connect(int socket, const struct sockaddr *address, socklen_t length);
ssize_t send(int socket, const void *buffer, size_t length, int flags);
ssize_t recv(int socket, void *buffer, size_t length, int flags);
ssize_t sendto(int socket, const void *buffer, size_t length, int flags, const struct sockaddr *to, socklen_t toLength);
ssize_t recvfrom(int socket, void *__restrict buffer, size_t length, int flags, struct sockaddr *__restrict from,
                 socklen_t *__restrict fromLength);
int shutdown(int socket, int how);
int setsockopt(int socket, int level, int option, const void *value, socklen_t length);
int getsockopt(int socket, int level, int option, void *__restrict value, socklen_t *__restrict length);
int getsockname(int socket, struct sockaddr *__restrict address, socklen_t *__restrict length);
int getpeername(int socket, struct sockaddr *__restrict address, socklen_t *__restrict length);

#ifdef __cplusplus
}
#endif
