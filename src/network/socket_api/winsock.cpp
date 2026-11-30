// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The Winsock functions <winsock2.h> adds to the standard socket functions (socket_functions.cpp serves both):
// WSAStartup and WSACleanup, WSAGetLastError and WSASetLastError (errno as Winsock's codes), closesocket, ioctlsocket
// and WSAPoll. Written from Microsoft's public Windows Sockets documentation.

#include <winsock2.h>

#include <cerrno>
#include <cstring>
#include "network/socket_api/socket_api.h"
#include <sys/ioctl.h>
#include <unistd.h>

namespace {

// --- Errors

// errno and the Winsock code for it.
struct ErrorPair {
    int number;
    int winsock;
};

constexpr ErrorPair ERRORS[] = {
    {EINTR, WSAEINTR},
    {EBADF, WSAENOTSOCK},
    {EACCES, WSAEACCES},
    {EFAULT, WSAEFAULT},
    {EINVAL, WSAEINVAL},
    {EMFILE, WSAEMFILE},
    {ENFILE, WSAEMFILE},
    {EWOULDBLOCK, WSAEWOULDBLOCK},
    {EINPROGRESS, WSAEWOULDBLOCK},
    {EALREADY, WSAEALREADY},
    {ENOTSOCK, WSAENOTSOCK},
    {EDESTADDRREQ, WSAEDESTADDRREQ},
    {EMSGSIZE, WSAEMSGSIZE},
    {EPROTOTYPE, WSAEPROTOTYPE},
    {ENOPROTOOPT, WSAENOPROTOOPT},
    {EPROTONOSUPPORT, WSAEPROTONOSUPPORT},
    {ESOCKTNOSUPPORT, WSAESOCKTNOSUPPORT},
    {EOPNOTSUPP, WSAEOPNOTSUPP},
    {EPFNOSUPPORT, WSAEPFNOSUPPORT},
    {EAFNOSUPPORT, WSAEAFNOSUPPORT},
    {EADDRINUSE, WSAEADDRINUSE},
    {EADDRNOTAVAIL, WSAEADDRNOTAVAIL},
    {ENETDOWN, WSAENETDOWN},
    {ENETUNREACH, WSAENETUNREACH},
    {ENETRESET, WSAENETRESET},
    {ECONNABORTED, WSAECONNABORTED},
    {ECONNRESET, WSAECONNRESET},
    {EPIPE, WSAECONNRESET},
    {ENOBUFS, WSAENOBUFS},
    {ENOMEM, WSAENOBUFS},
    {EISCONN, WSAEISCONN},
    {ENOTCONN, WSAENOTCONN},
    {ESHUTDOWN, WSAESHUTDOWN},
    {ETIMEDOUT, WSAETIMEDOUT},
    {ECONNREFUSED, WSAECONNREFUSED},
    {ELOOP, WSAELOOP},
    {ENAMETOOLONG, WSAENAMETOOLONG},
    {EHOSTDOWN, WSAEHOSTDOWN},
    {EHOSTUNREACH, WSAEHOSTUNREACH},
};

// --- WSAPoll's events in poll's terms (the descriptor waits of socket_api.h)

constexpr SHORT READ_EVENTS = POLLRDNORM | POLLRDBAND | POLLPRI;
constexpr SHORT WRITE_EVENTS = POLLWRNORM | POLLWRBAND;

// The highest Winsock version there is; WSAStartup takes 1.0 and later.
constexpr WORD WINSOCK_VERSION_2_2 = MAKEWORD(2, 2);

}  // namespace

// --- Starting

extern "C" int WSAStartup(WORD version, LPWSADATA data)
{
    if (LOBYTE(version) < 1)
        return WSAVERNOTSUPPORTED;
    if (data != nullptr) {
        std::memset(data, 0, sizeof(*data));
        data->wVersion = LOBYTE(version) >= 2 ? WINSOCK_VERSION_2_2 : version;
        data->wHighVersion = WINSOCK_VERSION_2_2;
        std::strcpy(data->szDescription, "XODK sockets (lwIP)");
        std::strcpy(data->szSystemStatus, "Running");
        data->iMaxSockets = 32;
        data->iMaxUdpDg = 65467;
    }
    if (!xodk::network::socket_api::StartNetworkForSockets())
        return WSASYSNOTREADY;
    return 0;
}

// The network keeps running: other code in the title (SDL_net, XODK's sockets) may use it.
extern "C" int WSACleanup(void)
{
    return 0;
}

extern "C" int WSAGetLastError(void)
{
    int number = errno;
    if (number == 0)
        return 0;
    for (const ErrorPair &pair : ERRORS) {
        if (pair.number == number)
            return pair.winsock;
    }
    // Winsock's codes are errno's (as BSD numbered them) plus WSABASEERR; anything else is reported that way.
    return WSABASEERR + number;
}

extern "C" void WSASetLastError(int error)
{
    if (error == 0) {
        errno = 0;
        return;
    }
    for (const ErrorPair &pair : ERRORS) {
        if (pair.winsock == error) {
            errno = pair.number;
            return;
        }
    }
    errno = error > WSABASEERR ? error - WSABASEERR : error;
}

// --- Sockets

extern "C" int closesocket(SOCKET socket)
{
    return close(static_cast<int>(socket));
}

extern "C" int ioctlsocket(SOCKET socket, long request, u_long *argument)
{
    if (argument == nullptr) {
        errno = EFAULT;
        return SOCKET_ERROR;
    }
    int value = static_cast<int>(*argument);
    if (ioctl(static_cast<int>(socket), static_cast<unsigned long>(request), &value) != 0)
        return SOCKET_ERROR;
    *argument = static_cast<u_long>(value);
    return 0;
}

extern "C" int WSAPoll(LPWSAPOLLFD descriptors, ULONG count, INT timeout)
{
    namespace socket_api = xodk::network::socket_api;
    constexpr ULONG MOST_DESCRIPTORS = 256;
    if (count > MOST_DESCRIPTORS) {
        errno = EINVAL;
        return SOCKET_ERROR;
    }
    socket_api::DescriptorWait waits[MOST_DESCRIPTORS];
    for (ULONG index = 0; index < count; index++) {
        bool wantRead = (descriptors[index].events & READ_EVENTS) != 0;
        bool wantWrite = (descriptors[index].events & WRITE_EVENTS) != 0;
        waits[index] = socket_api::DescriptorWait{static_cast<int>(descriptors[index].fd), wantRead, wantWrite, false, false, false, false};
    }
    if (socket_api::WaitOnDescriptors(waits, count, timeout) < 0)
        return SOCKET_ERROR;
    int ready = 0;
    for (ULONG index = 0; index < count; index++) {
        SHORT events = descriptors[index].events;
        SHORT revents = 0;
        if (waits[index].invalid)
            revents |= POLLNVAL;
        if (waits[index].readable)
            revents |= static_cast<SHORT>(events & POLLRDNORM);
        if (waits[index].writable)
            revents |= static_cast<SHORT>(events & POLLWRNORM);
        if (waits[index].failed)
            revents |= POLLERR;
        descriptors[index].revents = revents;
        ready += revents != 0 ? 1 : 0;
    }
    return ready;
}
