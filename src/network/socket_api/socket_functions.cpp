// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The standard socket functions of <sys/socket.h> (POSIX.1-2024, socket() to getpeername()) and gethostname, on the
// network stack (stack.h). A socket is a descriptor in the C runtime's table (runtime/c/descriptors.h), which hands
// close, read, write, fcntl(O_NONBLOCK) and ioctl on it back here. The same functions serve <winsock2.h>, whose
// declarations differ only in their types (int lengths, char buffers): the option values Winsock passes differently
// (a 4-byte millisecond count for SO_RCVTIMEO and SO_SNDTIMEO, SO_DONTLINGER, SO_EXCLUSIVEADDRUSE) are told apart here.

#include <sys/socket.h>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include "network/network_start.h"
#include "network/socket_api/socket_api.h"
#include "network/socket_api/stack.h"
#include "runtime/c/descriptors.h"
#include <sys/time.h>
#include <unistd.h>

namespace xodk::network::socket_api {

namespace {

// --- The runtime's operations on sockets

ssize_t ReadFromStackSocket(int socket, void *buffer, size_t length)
{
    return ReceiveOnStackSocket(socket, buffer, length, TransferFlags{});
}

ssize_t WriteToStackSocket(int socket, const void *data, size_t length)
{
    return SendOnStackSocket(socket, data, length, TransferFlags{});
}

int ControlStackSocket(int socket, unsigned long request, void *argument)
{
    if (request != FIONREAD) {
        errno = ENOTTY;
        return -1;
    }
    if (argument == nullptr) {
        errno = EFAULT;
        return -1;
    }
    return GetStackSocketReadableBytes(socket, static_cast<int *>(argument));
}

const runtime::c::SocketOperations SOCKET_OPERATIONS = {
    CloseStackSocket, ReadFromStackSocket, WriteToStackSocket, SetStackSocketNonBlocking, ControlStackSocket,
};

// --- Addresses

// The endpoint in address; false with errno set when it is not an IPv4 address (EAFNOSUPPORT) or too short (EINVAL).
bool EndpointOf(const sockaddr *address, socklen_t length, Ipv4Endpoint *endpoint)
{
    if (address == nullptr) {
        errno = EFAULT;
        return false;
    }
    if (length < sizeof(sockaddr_in)) {
        errno = EINVAL;
        return false;
    }
    if (address->sa_family != AF_INET) {
        errno = EAFNOSUPPORT;
        return false;
    }
    const auto *ipv4 = reinterpret_cast<const sockaddr_in *>(address);
    *endpoint = Ipv4Endpoint{ipv4->sin_addr.s_addr, ipv4->sin_port};
    return true;
}

// Writes endpoint to address, cut to *length bytes, and sets *length to the whole address's size, as POSIX says.
void FillAddress(Ipv4Endpoint endpoint, sockaddr *address, socklen_t *length)
{
    if (address == nullptr || length == nullptr)
        return;
    sockaddr_in ipv4{};
    ipv4.sin_family = AF_INET;
    ipv4.sin_port = endpoint.port;
    ipv4.sin_addr.s_addr = endpoint.address;
    std::memcpy(address, &ipv4, *length < sizeof(ipv4) ? *length : sizeof(ipv4));
    *length = sizeof(ipv4);
}

TransferFlags TransferFlagsOf(int flags)
{
    TransferFlags transfer{};
    transfer.peek = (flags & MSG_PEEK) != 0;
    transfer.waitForAll = (flags & MSG_WAITALL) != 0;
    transfer.dontWait = (flags & MSG_DONTWAIT) != 0;
    transfer.outOfBand = (flags & MSG_OOB) != 0;
    return transfer;
}

// Whether the stack socket is TCP (MSG_WAITALL means something only there).
bool IsStreamSocket(int stackSocket)
{
    int type = 0;
    int unused = 0;
    return GetStackSocketOption(stackSocket, SocketOption::TYPE, &type, &unused) == 0 && type == 1;
}

// --- Options

// An option's value as an int: Winsock code may pass a one-byte BOOL.
bool IntegerOf(const void *value, socklen_t length, int *integer)
{
    if (value == nullptr) {
        errno = EFAULT;
        return false;
    }
    if (length >= sizeof(int)) {
        std::memcpy(integer, value, sizeof(int));
        return true;
    }
    if (length == 1) {
        *integer = *static_cast<const unsigned char *>(value);
        return true;
    }
    errno = EINVAL;
    return false;
}

// SO_RCVTIMEO's and SO_SNDTIMEO's value in milliseconds: a struct timeval (POSIX), or 4 bytes of milliseconds (Winsock).
bool TimeoutOf(const void *value, socklen_t length, int *milliseconds)
{
    if (length == sizeof(timeval)) {
        timeval timeout;
        std::memcpy(&timeout, value, sizeof(timeout));
        if (timeout.tv_sec < 0 || timeout.tv_usec < 0) {
            errno = EDOM;
            return false;
        }
        constexpr int MICROSECONDS_PER_MILLISECOND = 1000;
        // A timeout shorter than a millisecond is not taken for none.
        int rounded = static_cast<int>((timeout.tv_usec + MICROSECONDS_PER_MILLISECOND - 1) / MICROSECONDS_PER_MILLISECOND);
        *milliseconds = static_cast<int>(timeout.tv_sec * 1000) + rounded;
        return true;
    }
    return IntegerOf(value, length, milliseconds);
}

// The stack's option for level and option; false (errno ENOPROTOOPT) for one it does not have.
bool SocketOptionOf(int level, int option, SocketOption *socketOption)
{
    if (level == SOL_SOCKET) {
        switch (option) {
        case SO_REUSEADDR:
        case SO_REUSEPORT:
            *socketOption = SocketOption::REUSE_ADDRESS;
            return true;
        case SO_KEEPALIVE:
            *socketOption = SocketOption::KEEP_ALIVE;
            return true;
        case SO_BROADCAST:
            *socketOption = SocketOption::BROADCAST;
            return true;
        case SO_RCVBUF:
            *socketOption = SocketOption::RECEIVE_BUFFER;
            return true;
        case SO_SNDBUF:
            *socketOption = SocketOption::SEND_BUFFER;
            return true;
        case SO_RCVTIMEO:
            *socketOption = SocketOption::RECEIVE_TIMEOUT;
            return true;
        case SO_SNDTIMEO:
            *socketOption = SocketOption::SEND_TIMEOUT;
            return true;
        case SO_LINGER:
            *socketOption = SocketOption::LINGER;
            return true;
        case SO_ERROR:
            *socketOption = SocketOption::PENDING_ERROR;
            return true;
        case SO_TYPE:
            *socketOption = SocketOption::TYPE;
            return true;
        case SO_ACCEPTCONN:
            *socketOption = SocketOption::ACCEPTING;
            return true;
        default:
            break;
        }
    } else if (level == IPPROTO_TCP) {
        switch (option) {
        case TCP_NODELAY:
            *socketOption = SocketOption::NO_DELAY;
            return true;
        case TCP_KEEPIDLE:
            *socketOption = SocketOption::KEEP_IDLE;
            return true;
        case TCP_KEEPINTVL:
            *socketOption = SocketOption::KEEP_INTERVAL;
            return true;
        case TCP_KEEPCNT:
            *socketOption = SocketOption::KEEP_COUNT;
            return true;
        default:
            break;
        }
    } else if (level == IPPROTO_IP) {
        if (option == IP_TTL) {
            *socketOption = SocketOption::TIME_TO_LIVE;
            return true;
        }
        if (option == IP_TOS) {
            *socketOption = SocketOption::TYPE_OF_SERVICE;
            return true;
        }
    }
    errno = ENOPROTOOPT;
    return false;
}

// Winsock's inverted options: SO_DONTLINGER (~SO_LINGER) and SO_EXCLUSIVEADDRUSE (~SO_REUSEADDR).
constexpr int WINSOCK_DONT_LINGER = ~SO_LINGER;
constexpr int WINSOCK_EXCLUSIVE_ADDRESS_USE = ~SO_REUSEADDR;

}  // namespace

// --- Starting

bool StartNetworkForSockets()
{
    runtime::c::SetSocketOperations(&SOCKET_OPERATIONS);
    if (StartOnFirstUse())
        return true;
    errno = ENETDOWN;
    return false;
}

}  // namespace xodk::network::socket_api

namespace socket_api = xodk::network::socket_api;
using namespace socket_api;

// --- Sockets

extern "C" int socket(int family, int type, int protocol)
{
    bool nonBlocking = (type & SOCK_NONBLOCK) != 0;
    type &= ~(SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (family != AF_INET) {
        // IPv6 is parked.
        errno = EAFNOSUPPORT;
        return -1;
    }
    socket_api::SocketType socketType;
    switch (type) {
    case SOCK_STREAM:
        socketType = socket_api::SocketType::STREAM;
        if (protocol != 0 && protocol != IPPROTO_TCP) {
            errno = EPROTONOSUPPORT;
            return -1;
        }
        break;
    case SOCK_DGRAM:
        socketType = socket_api::SocketType::DATAGRAM;
        if (protocol != 0 && protocol != IPPROTO_UDP) {
            errno = EPROTONOSUPPORT;
            return -1;
        }
        break;
    case SOCK_RAW:
        socketType = socket_api::SocketType::RAW;
        break;
    default:
        errno = ESOCKTNOSUPPORT;
        return -1;
    }
    if (!socket_api::StartNetworkForSockets())
        return -1;
    int stackSocket = socket_api::OpenStackSocket(socketType, protocol);
    if (stackSocket < 0)
        return -1;
    int descriptor = xodk::runtime::c::AddSocketDescriptor(stackSocket);
    if (descriptor < 0) {
        socket_api::CloseStackSocket(stackSocket);
        errno = EMFILE;
        return -1;
    }
    if (nonBlocking && fcntl(descriptor, F_SETFL, O_NONBLOCK) != 0) {
        int error = errno;
        close(descriptor);
        errno = error;
        return -1;
    }
    return descriptor;
}

extern "C" int bind(int socket, const struct sockaddr *address, socklen_t length)
{
    int stackSocket = xodk::runtime::c::NetworkSocketOf(socket);
    socket_api::Ipv4Endpoint local;
    if (stackSocket < 0 || !EndpointOf(address, length, &local))
        return -1;
    return socket_api::BindStackSocket(stackSocket, local);
}

extern "C" int listen(int socket, int backlog)
{
    int stackSocket = xodk::runtime::c::NetworkSocketOf(socket);
    if (stackSocket < 0)
        return -1;
    return socket_api::ListenOnStackSocket(stackSocket, backlog < 0 ? 0 : backlog > SOMAXCONN ? SOMAXCONN : backlog);
}

extern "C" int accept(int socket, struct sockaddr *__restrict address, socklen_t *__restrict length)
{
    int stackSocket = xodk::runtime::c::NetworkSocketOf(socket);
    if (stackSocket < 0)
        return -1;
    socket_api::Ipv4Endpoint peer{};
    int accepted = socket_api::AcceptOnStackSocket(stackSocket, &peer);
    if (accepted < 0)
        return -1;
    int descriptor = xodk::runtime::c::AddSocketDescriptor(accepted);
    if (descriptor < 0) {
        socket_api::CloseStackSocket(accepted);
        errno = EMFILE;
        return -1;
    }
    FillAddress(peer, address, length);
    return descriptor;
}

extern "C" int connect(int socket, const struct sockaddr *address, socklen_t length)
{
    int stackSocket = xodk::runtime::c::NetworkSocketOf(socket);
    socket_api::Ipv4Endpoint remote;
    if (stackSocket < 0 || !EndpointOf(address, length, &remote))
        return -1;
    int connected = socket_api::ConnectStackSocket(stackSocket, remote);
    // lwIP reports a refused connection (a reset answering the SYN) as ECONNRESET.
    if (connected != 0 && errno == ECONNRESET)
        errno = ECONNREFUSED;
    return connected;
}

extern "C" int shutdown(int socket, int how)
{
    int stackSocket = xodk::runtime::c::NetworkSocketOf(socket);
    if (stackSocket < 0)
        return -1;
    if (how != SHUT_RD && how != SHUT_WR && how != SHUT_RDWR) {
        errno = EINVAL;
        return -1;
    }
    return socket_api::ShutdownStackSocket(stackSocket, how != SHUT_WR, how != SHUT_RD);
}

extern "C" int getsockname(int socket, struct sockaddr *__restrict address, socklen_t *__restrict length)
{
    int stackSocket = xodk::runtime::c::NetworkSocketOf(socket);
    socket_api::Ipv4Endpoint local{};
    if (stackSocket < 0 || socket_api::GetStackSocketAddress(stackSocket, &local) != 0)
        return -1;
    FillAddress(local, address, length);
    return 0;
}

extern "C" int getpeername(int socket, struct sockaddr *__restrict address, socklen_t *__restrict length)
{
    int stackSocket = xodk::runtime::c::NetworkSocketOf(socket);
    socket_api::Ipv4Endpoint peer{};
    if (stackSocket < 0 || socket_api::GetStackSocketPeer(stackSocket, &peer) != 0)
        return -1;
    FillAddress(peer, address, length);
    return 0;
}

// --- Transfers

extern "C" ssize_t send(int socket, const void *buffer, size_t length, int flags)
{
    int stackSocket = xodk::runtime::c::NetworkSocketOf(socket);
    if (stackSocket < 0)
        return -1;
    return socket_api::SendOnStackSocket(stackSocket, buffer, length, TransferFlagsOf(flags));
}

extern "C" ssize_t recv(int socket, void *buffer, size_t length, int flags)
{
    int stackSocket = xodk::runtime::c::NetworkSocketOf(socket);
    if (stackSocket < 0)
        return -1;
    TransferFlags transfer = TransferFlagsOf(flags);
    if (!transfer.waitForAll || transfer.peek || !IsStreamSocket(stackSocket))
        return socket_api::ReceiveOnStackSocket(stackSocket, buffer, length, transfer);
    // lwIP returns what it has; MSG_WAITALL waits for the rest, up to the end of the stream or an error.
    transfer.waitForAll = false;
    size_t total = 0;
    while (total < length) {
        ssize_t count = socket_api::ReceiveOnStackSocket(stackSocket, static_cast<char *>(buffer) + total, length - total, transfer);
        if (count <= 0)
            return total > 0 ? static_cast<ssize_t>(total) : count;
        total += static_cast<size_t>(count);
    }
    return static_cast<ssize_t>(total);
}

extern "C" ssize_t sendto(int socket, const void *buffer, size_t length, int flags, const struct sockaddr *to, socklen_t toLength)
{
    int stackSocket = xodk::runtime::c::NetworkSocketOf(socket);
    if (stackSocket < 0)
        return -1;
    // No address: a connected socket's send.
    if (to == nullptr)
        return socket_api::SendOnStackSocket(stackSocket, buffer, length, TransferFlagsOf(flags));
    socket_api::Ipv4Endpoint remote;
    if (!EndpointOf(to, toLength, &remote))
        return -1;
    return socket_api::SendToOnStackSocket(stackSocket, buffer, length, TransferFlagsOf(flags), remote);
}

extern "C" ssize_t recvfrom(int socket, void *__restrict buffer, size_t length, int flags, struct sockaddr *__restrict from,
                            socklen_t *__restrict fromLength)
{
    int stackSocket = xodk::runtime::c::NetworkSocketOf(socket);
    if (stackSocket < 0)
        return -1;
    socket_api::Ipv4Endpoint source{};
    ssize_t count = socket_api::ReceiveFromOnStackSocket(stackSocket, buffer, length, TransferFlagsOf(flags), &source);
    if (count >= 0)
        FillAddress(source, from, fromLength);
    return count;
}

// --- Options

extern "C" int setsockopt(int socket, int level, int option, const void *value, socklen_t length)
{
    int stackSocket = xodk::runtime::c::NetworkSocketOf(socket);
    if (stackSocket < 0)
        return -1;
    if (level == SOL_SOCKET && option == WINSOCK_DONT_LINGER) {
        int dontLinger = 0;
        if (!IntegerOf(value, length, &dontLinger))
            return -1;
        return socket_api::SetStackSocketOption(stackSocket, socket_api::SocketOption::LINGER, dontLinger == 0 ? 1 : 0, 0);
    }
    // Every address is the console's own, so no other program can share a port: exclusive use is what there is.
    if (level == SOL_SOCKET && option == WINSOCK_EXCLUSIVE_ADDRESS_USE)
        return 0;
    socket_api::SocketOption socketOption;
    if (!SocketOptionOf(level, option, &socketOption))
        return -1;
    switch (socketOption) {
    case socket_api::SocketOption::SEND_BUFFER:
        // lwIP's send buffer is fixed; the request is taken and has no effect (getsockopt reports the size).
        return 0;
    case socket_api::SocketOption::RECEIVE_TIMEOUT:
    case socket_api::SocketOption::SEND_TIMEOUT: {
        int milliseconds = 0;
        if (!TimeoutOf(value, length, &milliseconds))
            return -1;
        return socket_api::SetStackSocketOption(stackSocket, socketOption, milliseconds, 0);
    }
    case socket_api::SocketOption::LINGER: {
        if (value == nullptr || length < sizeof(struct linger)) {
            errno = EINVAL;
            return -1;
        }
        struct linger lingering;
        std::memcpy(&lingering, value, sizeof(lingering));
        return socket_api::SetStackSocketOption(stackSocket, socketOption, lingering.l_onoff != 0 ? 1 : 0, lingering.l_linger);
    }
    default: {
        int integer = 0;
        if (!IntegerOf(value, length, &integer))
            return -1;
        return socket_api::SetStackSocketOption(stackSocket, socketOption, integer, 0);
    }
    }
}

extern "C" int getsockopt(int socket, int level, int option, void *__restrict value, socklen_t *__restrict length)
{
    int stackSocket = xodk::runtime::c::NetworkSocketOf(socket);
    if (stackSocket < 0)
        return -1;
    if (value == nullptr || length == nullptr) {
        errno = EFAULT;
        return -1;
    }
    socket_api::SocketOption socketOption;
    if (!SocketOptionOf(level, option, &socketOption))
        return -1;
    int integer = 0;
    int second = 0;
    if (socket_api::GetStackSocketOption(stackSocket, socketOption, &integer, &second) != 0)
        return -1;
    // A connect that was reset before it connected was refused (lwIP says ECONNRESET, POSIX ECONNREFUSED).
    socket_api::Ipv4Endpoint peer{};
    if (socketOption == socket_api::SocketOption::PENDING_ERROR && integer == ECONNRESET && socket_api::GetStackSocketPeer(stackSocket, &peer) != 0)
        integer = ECONNREFUSED;
    switch (socketOption) {
    case socket_api::SocketOption::RECEIVE_TIMEOUT:
    case socket_api::SocketOption::SEND_TIMEOUT:
        if (*length >= sizeof(timeval)) {
            timeval timeout{};
            timeout.tv_sec = integer / 1000;
            timeout.tv_usec = (integer % 1000) * 1000;
            std::memcpy(value, &timeout, sizeof(timeout));
            *length = sizeof(timeout);
            return 0;
        }
        break;
    case socket_api::SocketOption::LINGER: {
        if (*length < sizeof(struct linger)) {
            errno = EINVAL;
            return -1;
        }
        struct linger lingering{integer, second};
        std::memcpy(value, &lingering, sizeof(lingering));
        *length = sizeof(lingering);
        return 0;
    }
    default:
        break;
    }
    if (*length < sizeof(int)) {
        errno = EINVAL;
        return -1;
    }
    std::memcpy(value, &integer, sizeof(integer));
    *length = sizeof(integer);
    return 0;
}

// --- The console's name

extern "C" int gethostname(char *name, size_t length)
{
    // The console has no name of its own on the network (DHCP asks with none either).
    constexpr char HOST_NAME[] = "xbox";
    if (name == nullptr || length < sizeof(HOST_NAME)) {
        errno = ENAMETOOLONG;
        return -1;
    }
    std::memcpy(name, HOST_NAME, sizeof(HOST_NAME));
    return 0;
}
