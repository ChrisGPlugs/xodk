// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// TCP and UDP sockets (<xodk/network/sockets.hpp>) on lwIP's socket API. Every wait is a poll on the socket with the
// caller's timeout, and the transfer after it does not block (MSG_DONTWAIT), so no call waits longer than asked.

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstring>
#include <xodk/network/sockets.hpp>
#include <vector>

// lwIP's socket header defines macros with POSIX names (close, send, poll ...); it comes after every other header.
#include <lwip/netdb.h>
#include <lwip/sockets.h>

namespace xodk::network {

// --- Socket handles

// The lwIP descriptor inside a Socket; the one place that reads or changes it.
struct SocketHandle {
    static int Of(const Socket &socket)
    {
        return socket.handle;
    }

    // Closes what socket held and gives it handle.
    static void Replace(Socket &socket, int handle)
    {
        if (socket.handle >= 0)
            lwip_close(socket.handle);
        socket.handle = handle;
    }

    static int Take(Socket &socket)
    {
        int handle = socket.handle;
        socket.handle = -1;
        return handle;
    }
};

Socket::~Socket()
{
    SocketHandle::Replace(*this, -1);
}

Socket::Socket(Socket &&other) noexcept : handle(SocketHandle::Take(other)) {}

Socket &Socket::operator=(Socket &&other) noexcept
{
    if (this != &other)
        SocketHandle::Replace(*this, SocketHandle::Take(other));
    return *this;
}

void Close(Socket &socket)
{
    SocketHandle::Replace(socket, -1);
}

namespace {

// --- Results, addresses and waiting

// The result for lwIP's errno after a failed call.
Result ResultOfError(int error)
{
    switch (error) {
    case EADDRINUSE:
        return Result::ADDRESS_IN_USE;
    case ECONNREFUSED:
        return Result::CONNECTION_REFUSED;
    case ECONNRESET:
    case ECONNABORTED:
    case EPIPE:
        return Result::CONNECTION_RESET;
    case EHOSTUNREACH:
    case ENETUNREACH:
        return Result::UNREACHABLE;
    case ENOMEM:
    case ENOBUFS:
    case ENFILE:
    case EMFILE:
        return Result::OUT_OF_RESOURCES;
    case EINVAL:
    case EBADF:
        return Result::INVALID_ARGUMENT;
    case ETIMEDOUT:
    case EWOULDBLOCK:
        return Result::TIMED_OUT;
    case ENOTCONN:
        return Result::CLOSED;
    default:
        return Result::FAILED;
    }
}

Result LastError()
{
    return ResultOfError(errno);
}

sockaddr_in SocketAddressOf(Endpoint endpoint)
{
    sockaddr_in address{};
    address.sin_len = sizeof(address);
    address.sin_family = AF_INET;
    address.sin_port = lwip_htons(endpoint.port);
    std::memcpy(&address.sin_addr.s_addr, endpoint.address.octets.data(), sizeof(address.sin_addr.s_addr));
    return address;
}

Endpoint EndpointOf(const sockaddr_in &address)
{
    Endpoint endpoint{};
    std::memcpy(endpoint.address.octets.data(), &address.sin_addr.s_addr, sizeof(address.sin_addr.s_addr));
    endpoint.port = lwip_ntohs(address.sin_port);
    return endpoint;
}

// poll's timeout for a std::chrono one: -1 for WAIT_FOREVER, at most INT_MAX milliseconds.
int PollTimeout(std::chrono::milliseconds timeout)
{
    if (timeout < std::chrono::milliseconds::zero())
        return -1;
    return static_cast<int>(std::min<std::chrono::milliseconds::rep>(timeout.count(), INT_MAX));
}

// Waits until handle has events (POLLIN or POLLOUT); also returns when it has an error or was hung up, which the next
// transfer then reports.
Result WaitFor(int handle, short events, std::chrono::milliseconds timeout)
{
    pollfd waited{handle, events, 0};
    int ready = lwip_poll(&waited, 1, PollTimeout(timeout));
    if (ready < 0)
        return LastError();
    return ready == 0 ? Result::TIMED_OUT : Result::SUCCESS;
}

// A new socket of type (SOCK_STREAM, SOCK_DGRAM) into socket, closing what it held.
Result OpenSocket(Socket &socket, int type)
{
    if (!IsStarted())
        return Result::NOT_STARTED;
    int handle = lwip_socket(AF_INET, type, 0);
    if (handle < 0)
        return LastError();
    SocketHandle::Replace(socket, handle);
    return Result::SUCCESS;
}

// Binds socket to port on every address; closes it on failure.
Result BindToPort(Socket &socket, uint16_t port)
{
    sockaddr_in address = SocketAddressOf({ANY_ADDRESS, port});
    if (lwip_bind(SocketHandle::Of(socket), reinterpret_cast<const sockaddr *>(&address), sizeof(address)) == 0)
        return Result::SUCCESS;
    Result result = LastError();
    Close(socket);
    return result;
}

}  // namespace

const char *DescribeResult(Result result)
{
    switch (result) {
    case Result::SUCCESS:
        return "success";
    case Result::TIMED_OUT:
        return "timed out";
    case Result::CLOSED:
        return "the connection is closed";
    case Result::NOT_STARTED:
        return "the network has not been started";
    case Result::ADDRESS_IN_USE:
        return "the port is in use";
    case Result::CONNECTION_REFUSED:
        return "the connection was refused";
    case Result::CONNECTION_RESET:
        return "the connection was dropped";
    case Result::UNREACHABLE:
        return "the other end cannot be reached";
    case Result::UNKNOWN_HOST:
        return "the name has no address";
    case Result::OUT_OF_RESOURCES:
        return "out of sockets or memory";
    case Result::INVALID_ARGUMENT:
        return "invalid argument";
    case Result::FAILED:
        return "the network call failed";
    }
    return "unknown result";
}

// --- TCP

Result Listen(TcpListener &listener, uint16_t port, int backlog)
{
    Result opened = OpenSocket(listener, SOCK_STREAM);
    if (opened != Result::SUCCESS)
        return opened;
    Result bound = BindToPort(listener, port);
    if (bound != Result::SUCCESS)
        return bound;
    if (lwip_listen(SocketHandle::Of(listener), backlog) == 0)
        return Result::SUCCESS;
    Result result = LastError();
    Close(listener);
    return result;
}

Result Accept(TcpListener &listener, TcpConnection &connection, Endpoint *peer, std::chrono::milliseconds timeout)
{
    if (!listener.IsOpen())
        return Result::CLOSED;
    Result waited = WaitFor(SocketHandle::Of(listener), POLLIN, timeout);
    if (waited != Result::SUCCESS)
        return waited;
    sockaddr_in address{};
    socklen_t length = sizeof(address);
    int handle = lwip_accept(SocketHandle::Of(listener), reinterpret_cast<sockaddr *>(&address), &length);
    if (handle < 0)
        return LastError();
    SocketHandle::Replace(connection, handle);
    if (peer != nullptr)
        *peer = EndpointOf(address);
    return Result::SUCCESS;
}

// Connects without blocking, waits for the connection to be writable within the timeout, then reads the connection's
// outcome and makes the socket blocking again.
Result Connect(TcpConnection &connection, Endpoint remote, std::chrono::milliseconds timeout)
{
    Result opened = OpenSocket(connection, SOCK_STREAM);
    if (opened != Result::SUCCESS)
        return opened;
    int handle = SocketHandle::Of(connection);
    lwip_fcntl(handle, F_SETFL, O_NONBLOCK);
    sockaddr_in address = SocketAddressOf(remote);
    if (lwip_connect(handle, reinterpret_cast<const sockaddr *>(&address), sizeof(address)) != 0 && errno != EINPROGRESS) {
        Result result = LastError();
        Close(connection);
        return result;
    }
    Result waited = WaitFor(handle, POLLOUT, timeout);
    int error = 0;
    socklen_t length = sizeof(error);
    if (waited == Result::SUCCESS && lwip_getsockopt(handle, SOL_SOCKET, SO_ERROR, &error, &length) == 0 && error != 0)
        waited = ResultOfError(error);
    if (waited != Result::SUCCESS) {
        Close(connection);
        return waited;
    }
    lwip_fcntl(handle, F_SETFL, 0);
    return Result::SUCCESS;
}

Result Send(TcpConnection &connection, std::span<const std::byte> data, size_t *sent, std::chrono::milliseconds timeout)
{
    size_t done = 0;
    Result result = connection.IsOpen() ? Result::SUCCESS : Result::CLOSED;
    while (result == Result::SUCCESS && done < data.size()) {
        result = WaitFor(SocketHandle::Of(connection), POLLOUT, timeout);
        if (result != Result::SUCCESS)
            break;
        ssize_t written = lwip_send(SocketHandle::Of(connection), data.data() + done, data.size() - done, MSG_DONTWAIT);
        if (written < 0 && errno != EWOULDBLOCK)
            result = LastError();
        else if (written > 0)
            done += static_cast<size_t>(written);
    }
    if (sent != nullptr)
        *sent = done;
    return result;
}

Result Receive(TcpConnection &connection, std::span<std::byte> buffer, size_t *received, std::chrono::milliseconds timeout)
{
    *received = 0;
    if (!connection.IsOpen())
        return Result::CLOSED;
    Result waited = WaitFor(SocketHandle::Of(connection), POLLIN, timeout);
    if (waited != Result::SUCCESS)
        return waited;
    ssize_t count = lwip_recv(SocketHandle::Of(connection), buffer.data(), buffer.size(), MSG_DONTWAIT);
    if (count < 0)
        return errno == EWOULDBLOCK ? Result::TIMED_OUT : LastError();
    if (count == 0 && !buffer.empty())
        return Result::CLOSED;
    *received = static_cast<size_t>(count);
    return Result::SUCCESS;
}

Result GetPeer(const TcpConnection &connection, Endpoint *peer)
{
    if (!connection.IsOpen())
        return Result::CLOSED;
    sockaddr_in address{};
    socklen_t length = sizeof(address);
    if (lwip_getpeername(SocketHandle::Of(connection), reinterpret_cast<sockaddr *>(&address), &length) != 0)
        return LastError();
    *peer = EndpointOf(address);
    return Result::SUCCESS;
}

// --- UDP

Result Bind(UdpSocket &socket, uint16_t port)
{
    Result opened = OpenSocket(socket, SOCK_DGRAM);
    if (opened != Result::SUCCESS)
        return opened;
    return BindToPort(socket, port);
}

Result SendTo(UdpSocket &socket, Endpoint remote, std::span<const std::byte> data)
{
    if (!socket.IsOpen())
        return Result::CLOSED;
    sockaddr_in address = SocketAddressOf(remote);
    ssize_t written = lwip_sendto(SocketHandle::Of(socket), data.data(), data.size(), 0, reinterpret_cast<const sockaddr *>(&address), sizeof(address));
    return written < 0 ? LastError() : Result::SUCCESS;
}

Result ReceiveFrom(UdpSocket &socket, std::span<std::byte> buffer, size_t *received, Endpoint *from, std::chrono::milliseconds timeout)
{
    *received = 0;
    if (!socket.IsOpen())
        return Result::CLOSED;
    Result waited = WaitFor(SocketHandle::Of(socket), POLLIN, timeout);
    if (waited != Result::SUCCESS)
        return waited;
    sockaddr_in address{};
    socklen_t length = sizeof(address);
    ssize_t count = lwip_recvfrom(SocketHandle::Of(socket), buffer.data(), buffer.size(), MSG_DONTWAIT, reinterpret_cast<sockaddr *>(&address), &length);
    if (count < 0)
        return errno == EWOULDBLOCK ? Result::TIMED_OUT : LastError();
    *received = static_cast<size_t>(count);
    if (from != nullptr)
        *from = EndpointOf(address);
    return Result::SUCCESS;
}

// --- Waiting on several sockets

Result WaitForSockets(std::span<SocketWait> sockets, std::chrono::milliseconds timeout)
{
    std::vector<pollfd> waited;
    waited.reserve(sockets.size());
    for (SocketWait &entry : sockets) {
        entry.ready = false;
        if (entry.socket == nullptr || !entry.socket->IsOpen())
            return Result::INVALID_ARGUMENT;
        waited.push_back({SocketHandle::Of(*entry.socket), POLLIN, 0});
    }
    int ready = lwip_poll(waited.data(), static_cast<nfds_t>(waited.size()), PollTimeout(timeout));
    if (ready < 0)
        return LastError();
    if (ready == 0)
        return Result::TIMED_OUT;
    for (size_t index = 0; index < sockets.size(); index++)
        sockets[index].ready = waited[index].revents != 0;
    return Result::SUCCESS;
}

// --- Names

Result ResolveHost(const char *name, Ipv4Address *address)
{
    if (name == nullptr || address == nullptr)
        return Result::INVALID_ARGUMENT;
    if (!IsStarted())
        return Result::NOT_STARTED;
    addrinfo hints{};
    hints.ai_family = AF_INET;
    addrinfo *found = nullptr;
    int error = lwip_getaddrinfo(name, nullptr, &hints, &found);
    if (error == EAI_MEMORY)
        return Result::OUT_OF_RESOURCES;
    if (error != 0 || found == nullptr)
        return Result::UNKNOWN_HOST;
    *address = EndpointOf(*reinterpret_cast<const sockaddr_in *>(found->ai_addr)).address;
    lwip_freeaddrinfo(found);
    return Result::SUCCESS;
}

}  // namespace xodk::network
