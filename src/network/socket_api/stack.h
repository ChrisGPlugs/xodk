// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The network stack (lwIP's socket layer) as the standard socket functions use it, in plain types, so that lwIP's
// headers, whose names clash with the standard ones, stay in stack.cpp. A stack socket is lwIP's number for a socket,
// not a descriptor (descriptors are the C runtime's, runtime/c/descriptors.h). Every function sets errno as the POSIX
// function of its kind does and returns -1 on failure. Thread-safe; one socket is used by one thread at a time (lwIP's
// sockets are not full duplex), closing from another thread wakes the waiting one.

#pragma once

#include <cstddef>
#include <cstdint>
#include <sys/types.h>

namespace xodk::network::socket_api {

// An IPv4 address and port, both in network byte order, as sockaddr_in holds them.
struct Ipv4Endpoint {
    uint32_t address;
    uint16_t port;
};

enum class SocketType : uint8_t {
    STREAM,
    DATAGRAM,
    RAW,
};

// --- Sockets

[[nodiscard]] int OpenStackSocket(SocketType type, int protocol);
int CloseStackSocket(int socket);
[[nodiscard]] int BindStackSocket(int socket, Ipv4Endpoint local);
[[nodiscard]] int ListenOnStackSocket(int socket, int backlog);
// A new stack socket for the next connection, and its peer (or null).
[[nodiscard]] int AcceptOnStackSocket(int socket, Ipv4Endpoint *peer);
[[nodiscard]] int ConnectStackSocket(int socket, Ipv4Endpoint remote);
[[nodiscard]] int ShutdownStackSocket(int socket, bool stopReceiving, bool stopSending);
[[nodiscard]] int GetStackSocketAddress(int socket, Ipv4Endpoint *local);
[[nodiscard]] int GetStackSocketPeer(int socket, Ipv4Endpoint *peer);
[[nodiscard]] int SetStackSocketNonBlocking(int socket, bool nonBlocking);
[[nodiscard]] int GetStackSocketReadableBytes(int socket, int *count);

// --- Transfers

// What a transfer is asked to do beyond the plain call.
struct TransferFlags {
    bool peek;           // receive without taking the data (MSG_PEEK)
    bool waitForAll;     // receive until the buffer is full (MSG_WAITALL)
    bool dontWait;       // fail with EWOULDBLOCK rather than wait (MSG_DONTWAIT)
    bool outOfBand;      // MSG_OOB: refused with EOPNOTSUPP
};

[[nodiscard]] ssize_t SendOnStackSocket(int socket, const void *data, size_t length, TransferFlags flags);
[[nodiscard]] ssize_t ReceiveOnStackSocket(int socket, void *buffer, size_t length, TransferFlags flags);
[[nodiscard]] ssize_t SendToOnStackSocket(int socket, const void *data, size_t length, TransferFlags flags, Ipv4Endpoint remote);
// from (or null) gets where the datagram came from.
[[nodiscard]] ssize_t ReceiveFromOnStackSocket(int socket, void *buffer, size_t length, TransferFlags flags, Ipv4Endpoint *from);

// --- Options

enum class SocketOption : uint8_t {
    REUSE_ADDRESS,      // SO_REUSEADDR
    KEEP_ALIVE,         // SO_KEEPALIVE
    BROADCAST,          // SO_BROADCAST
    RECEIVE_BUFFER,     // SO_RCVBUF, in bytes
    SEND_BUFFER,        // SO_SNDBUF, in bytes (read-only: lwIP's send buffer is fixed)
    RECEIVE_TIMEOUT,    // SO_RCVTIMEO, in milliseconds (0: none)
    SEND_TIMEOUT,       // SO_SNDTIMEO, in milliseconds (0: none)
    LINGER,             // SO_LINGER: value on or off, second the seconds
    PENDING_ERROR,      // SO_ERROR (read-only, read clears it)
    TYPE,               // SO_TYPE (read-only): 1 stream, 2 datagram, 3 raw
    ACCEPTING,          // SO_ACCEPTCONN (read-only)
    NO_DELAY,           // TCP_NODELAY
    KEEP_IDLE,          // TCP_KEEPIDLE, in seconds
    KEEP_INTERVAL,      // TCP_KEEPINTVL, in seconds
    KEEP_COUNT,         // TCP_KEEPCNT
    TIME_TO_LIVE,       // IP_TTL
    TYPE_OF_SERVICE,    // IP_TOS
};

[[nodiscard]] int SetStackSocketOption(int socket, SocketOption option, int value, int second);
[[nodiscard]] int GetStackSocketOption(int socket, SocketOption option, int *value, int *second);

// --- Waiting

// One stack socket to wait on and what it came to.
struct StackWait {
    int socket;
    bool wantRead;
    bool wantWrite;
    bool readable;    // data, a connection to accept, or the end of the connection
    bool writable;
    bool failed;      // an error is pending (a failed connect)
    bool invalid;     // not a stack socket
};

// Waits up to timeout milliseconds (-1: as long as it takes) until one of waits is ready; the number ready, 0 on
// time-out, -1 with errno.
[[nodiscard]] int WaitOnStackSockets(StackWait *waits, size_t count, int timeout);

// --- Names

enum class LookupResult : uint8_t {
    FOUND,
    NO_SUCH_NAME,     // the DNS servers have no address for it
    FAILED,           // no answer (no DNS server, or it did not reply)
    OUT_OF_MEMORY,
};

// Looks name up with the DNS servers ("localhost" too); address gets it in network byte order.
[[nodiscard]] LookupResult LookUpName(const char *name, uint32_t *address);

}  // namespace xodk::network::socket_api
