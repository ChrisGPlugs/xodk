// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The standard socket functions' calls into lwIP's socket layer (stack.h): the one file of the socket API that sees
// lwIP's headers, which define the standard names (sockaddr_in, AF_INET, SOL_SOCKET) with lwIP's own layouts and
// values. Here XODK's plain types become lwIP's and back; errno is lwIP's, which is the C library's (LWIP_ERRNO_STDINCLUDE).

#include "network/socket_api/stack.h"

#include <cerrno>
#include <cstring>
#include <new>

// lwIP's socket header defines macros with the standard names; it comes after every other header.
#include <lwip/netdb.h>
#include <lwip/sockets.h>

namespace xodk::network::socket_api {

namespace {

// --- Addresses and flags in lwIP's terms

sockaddr_in SocketAddressOf(Ipv4Endpoint endpoint)
{
    sockaddr_in address{};
    address.sin_len = sizeof(address);
    address.sin_family = AF_INET;
    address.sin_port = endpoint.port;
    address.sin_addr.s_addr = endpoint.address;
    return address;
}

Ipv4Endpoint EndpointOf(const sockaddr_in &address)
{
    return Ipv4Endpoint{address.sin_addr.s_addr, address.sin_port};
}

// lwIP's MSG_ flags for flags; false (errno EOPNOTSUPP) for what lwIP cannot do.
bool StackFlagsOf(TransferFlags flags, int *stackFlags)
{
    if (flags.outOfBand) {
        errno = EOPNOTSUPP;
        return false;
    }
    *stackFlags = (flags.peek ? MSG_PEEK : 0) | (flags.waitForAll ? MSG_WAITALL : 0) | (flags.dontWait ? MSG_DONTWAIT : 0);
    return true;
}

// The level and option name lwIP uses for option.
struct StackOptionName {
    int level;
    int name;
};

StackOptionName StackOptionOf(SocketOption option)
{
    switch (option) {
    case SocketOption::REUSE_ADDRESS:
        return {SOL_SOCKET, SO_REUSEADDR};
    case SocketOption::KEEP_ALIVE:
        return {SOL_SOCKET, SO_KEEPALIVE};
    case SocketOption::BROADCAST:
        return {SOL_SOCKET, SO_BROADCAST};
    case SocketOption::RECEIVE_BUFFER:
        return {SOL_SOCKET, SO_RCVBUF};
    case SocketOption::SEND_BUFFER:
        return {SOL_SOCKET, SO_SNDBUF};
    case SocketOption::RECEIVE_TIMEOUT:
        return {SOL_SOCKET, SO_RCVTIMEO};
    case SocketOption::SEND_TIMEOUT:
        return {SOL_SOCKET, SO_SNDTIMEO};
    case SocketOption::LINGER:
        return {SOL_SOCKET, SO_LINGER};
    case SocketOption::PENDING_ERROR:
        return {SOL_SOCKET, SO_ERROR};
    case SocketOption::TYPE:
        return {SOL_SOCKET, SO_TYPE};
    case SocketOption::ACCEPTING:
        return {SOL_SOCKET, SO_ACCEPTCONN};
    case SocketOption::NO_DELAY:
        return {IPPROTO_TCP, TCP_NODELAY};
    case SocketOption::KEEP_IDLE:
        return {IPPROTO_TCP, TCP_KEEPIDLE};
    case SocketOption::KEEP_INTERVAL:
        return {IPPROTO_TCP, TCP_KEEPINTVL};
    case SocketOption::KEEP_COUNT:
        return {IPPROTO_TCP, TCP_KEEPCNT};
    case SocketOption::TIME_TO_LIVE:
        return {IPPROTO_IP, IP_TTL};
    case SocketOption::TYPE_OF_SERVICE:
        return {IPPROTO_IP, IP_TOS};
    }
    return {SOL_SOCKET, 0};
}

constexpr int MILLISECONDS_PER_SECOND = 1000;
constexpr int MICROSECONDS_PER_MILLISECOND = 1000;

}  // namespace

// --- Sockets

int OpenStackSocket(SocketType type, int protocol)
{
    int stackType = type == SocketType::STREAM ? SOCK_STREAM : type == SocketType::DATAGRAM ? SOCK_DGRAM : SOCK_RAW;
    return lwip_socket(AF_INET, stackType, protocol);
}

int CloseStackSocket(int socket)
{
    return lwip_close(socket);
}

int BindStackSocket(int socket, Ipv4Endpoint local)
{
    sockaddr_in address = SocketAddressOf(local);
    return lwip_bind(socket, reinterpret_cast<const sockaddr *>(&address), sizeof(address));
}

int ListenOnStackSocket(int socket, int backlog)
{
    return lwip_listen(socket, backlog);
}

int AcceptOnStackSocket(int socket, Ipv4Endpoint *peer)
{
    sockaddr_in address{};
    socklen_t length = sizeof(address);
    int accepted = lwip_accept(socket, reinterpret_cast<sockaddr *>(&address), &length);
    if (accepted >= 0 && peer != nullptr)
        *peer = EndpointOf(address);
    return accepted;
}

int ConnectStackSocket(int socket, Ipv4Endpoint remote)
{
    sockaddr_in address = SocketAddressOf(remote);
    return lwip_connect(socket, reinterpret_cast<const sockaddr *>(&address), sizeof(address));
}

int ShutdownStackSocket(int socket, bool stopReceiving, bool stopSending)
{
    int how = stopReceiving && stopSending ? SHUT_RDWR : stopReceiving ? SHUT_RD : SHUT_WR;
    return lwip_shutdown(socket, how);
}

int GetStackSocketAddress(int socket, Ipv4Endpoint *local)
{
    sockaddr_in address{};
    socklen_t length = sizeof(address);
    if (lwip_getsockname(socket, reinterpret_cast<sockaddr *>(&address), &length) != 0)
        return -1;
    *local = EndpointOf(address);
    return 0;
}

int GetStackSocketPeer(int socket, Ipv4Endpoint *peer)
{
    sockaddr_in address{};
    socklen_t length = sizeof(address);
    if (lwip_getpeername(socket, reinterpret_cast<sockaddr *>(&address), &length) != 0)
        return -1;
    *peer = EndpointOf(address);
    return 0;
}

int SetStackSocketNonBlocking(int socket, bool nonBlocking)
{
    int value = nonBlocking ? 1 : 0;
    return lwip_ioctl(socket, FIONBIO, &value);
}

int GetStackSocketReadableBytes(int socket, int *count)
{
    return lwip_ioctl(socket, FIONREAD, count);
}

// --- Transfers

ssize_t SendOnStackSocket(int socket, const void *data, size_t length, TransferFlags flags)
{
    int stackFlags = 0;
    if (!StackFlagsOf(flags, &stackFlags))
        return -1;
    return lwip_send(socket, data, length, stackFlags);
}

ssize_t ReceiveOnStackSocket(int socket, void *buffer, size_t length, TransferFlags flags)
{
    int stackFlags = 0;
    if (!StackFlagsOf(flags, &stackFlags))
        return -1;
    return lwip_recv(socket, buffer, length, stackFlags);
}

ssize_t SendToOnStackSocket(int socket, const void *data, size_t length, TransferFlags flags, Ipv4Endpoint remote)
{
    int stackFlags = 0;
    if (!StackFlagsOf(flags, &stackFlags))
        return -1;
    sockaddr_in address = SocketAddressOf(remote);
    return lwip_sendto(socket, data, length, stackFlags, reinterpret_cast<const sockaddr *>(&address), sizeof(address));
}

ssize_t ReceiveFromOnStackSocket(int socket, void *buffer, size_t length, TransferFlags flags, Ipv4Endpoint *from)
{
    int stackFlags = 0;
    if (!StackFlagsOf(flags, &stackFlags))
        return -1;
    sockaddr_in address{};
    socklen_t addressLength = sizeof(address);
    ssize_t count = lwip_recvfrom(socket, buffer, length, stackFlags, reinterpret_cast<sockaddr *>(&address), &addressLength);
    if (count >= 0 && from != nullptr)
        *from = EndpointOf(address);
    return count;
}

// --- Options

int SetStackSocketOption(int socket, SocketOption option, int value, int second)
{
    StackOptionName name = StackOptionOf(option);
    switch (option) {
    case SocketOption::RECEIVE_TIMEOUT:
    case SocketOption::SEND_TIMEOUT: {
        timeval timeout{};
        timeout.tv_sec = value / MILLISECONDS_PER_SECOND;
        timeout.tv_usec = (value % MILLISECONDS_PER_SECOND) * MICROSECONDS_PER_MILLISECOND;
        return lwip_setsockopt(socket, name.level, name.name, &timeout, sizeof(timeout));
    }
    case SocketOption::LINGER: {
        linger lingering{value, second};
        return lwip_setsockopt(socket, name.level, name.name, &lingering, sizeof(lingering));
    }
    case SocketOption::SEND_BUFFER:
    case SocketOption::PENDING_ERROR:
    case SocketOption::TYPE:
    case SocketOption::ACCEPTING:
        errno = ENOPROTOOPT;
        return -1;
    default:
        return lwip_setsockopt(socket, name.level, name.name, &value, sizeof(value));
    }
}

int GetStackSocketOption(int socket, SocketOption option, int *value, int *second)
{
    StackOptionName name = StackOptionOf(option);
    *second = 0;
    switch (option) {
    case SocketOption::RECEIVE_TIMEOUT:
    case SocketOption::SEND_TIMEOUT: {
        timeval timeout{};
        socklen_t length = sizeof(timeout);
        if (lwip_getsockopt(socket, name.level, name.name, &timeout, &length) != 0)
            return -1;
        *value = static_cast<int>(timeout.tv_sec * MILLISECONDS_PER_SECOND + timeout.tv_usec / MICROSECONDS_PER_MILLISECOND);
        return 0;
    }
    case SocketOption::LINGER: {
        linger lingering{};
        socklen_t length = sizeof(lingering);
        if (lwip_getsockopt(socket, name.level, name.name, &lingering, &length) != 0)
            return -1;
        *value = lingering.l_onoff;
        *second = lingering.l_linger;
        return 0;
    }
    case SocketOption::SEND_BUFFER:
        *value = TCP_SND_BUF;
        return 0;
    case SocketOption::TYPE: {
        int stackType = 0;
        socklen_t length = sizeof(stackType);
        if (lwip_getsockopt(socket, name.level, name.name, &stackType, &length) != 0)
            return -1;
        *value = stackType == SOCK_STREAM ? 1 : stackType == SOCK_DGRAM ? 2 : 3;
        return 0;
    }
    default: {
        *value = 0;
        socklen_t length = sizeof(*value);
        return lwip_getsockopt(socket, name.level, name.name, value, &length);
    }
    }
}

// --- Waiting

int WaitOnStackSockets(StackWait *waits, size_t count, int timeout)
{
    // lwIP's poll takes an array of its own pollfd; a small one is on the stack.
    constexpr size_t ON_STACK = 16;
    pollfd onStack[ON_STACK];
    pollfd *polled = count <= ON_STACK ? onStack : new (std::nothrow) pollfd[count];
    if (polled == nullptr) {
        errno = ENOMEM;
        return -1;
    }
    for (size_t index = 0; index < count; index++) {
        short events = static_cast<short>((waits[index].wantRead ? POLLIN : 0) | (waits[index].wantWrite ? POLLOUT : 0));
        polled[index] = pollfd{waits[index].socket, events, 0};
    }
    int ready = lwip_poll(polled, static_cast<nfds_t>(count), timeout);
    if (ready >= 0) {
        for (size_t index = 0; index < count; index++) {
            short events = polled[index].revents;
            waits[index].readable = (events & POLLIN) != 0;
            waits[index].writable = (events & POLLOUT) != 0;
            waits[index].failed = (events & POLLERR) != 0;
            waits[index].invalid = (events & POLLNVAL) != 0;
        }
    }
    int error = errno;
    if (polled != onStack)
        delete[] polled;
    errno = error;
    return ready;
}

// --- Names

LookupResult LookUpName(const char *name, uint32_t *address)
{
    addrinfo hints{};
    hints.ai_family = AF_INET;
    addrinfo *found = nullptr;
    int error = lwip_getaddrinfo(name, nullptr, &hints, &found);
    if (error == EAI_MEMORY)
        return LookupResult::OUT_OF_MEMORY;
    if (error == EAI_NONAME)
        return LookupResult::NO_SUCH_NAME;
    if (error != 0 || found == nullptr)
        return LookupResult::FAILED;
    *address = reinterpret_cast<const sockaddr_in *>(found->ai_addr)->sin_addr.s_addr;
    lwip_freeaddrinfo(found);
    return LookupResult::FOUND;
}

}  // namespace xodk::network::socket_api
