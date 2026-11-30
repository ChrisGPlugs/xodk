// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The Winsock names as Windows code uses them: WSAStartup, SOCKET and INVALID_SOCKET, ioctlsocket, WSAGetLastError's
// codes, select() with Winsock's fd_set (fd_count, fd_array, a failed connect in the except set), WSAPoll,
// getaddrinfo and inet_pton from <ws2tcpip.h>, closesocket and WSACleanup.

#include <winsock2.h>
#include <ws2tcpip.h>

#include <cstring>
#include <format>
#include <unistd.h>

#include "checks.hpp"

namespace tests::network {

namespace {

SOCKADDR_IN AddressOf(const char *text, u_short port)
{
    SOCKADDR_IN address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.S_un.S_addr = inet_addr(text);
    return address;
}

void TestStartAndErrors()
{
    WSADATA data;
    int started = WSAStartup(MAKEWORD(2, 2), &data);
    Check(started == 0 && data.wVersion == MAKEWORD(2, 2), "WSAStartup 2.2", data.szDescription);
    SOCKET wrong = socket(AF_INET6, SOCK_STREAM, 0);
    Check(wrong == INVALID_SOCKET && WSAGetLastError() == WSAEAFNOSUPPORT, "INVALID_SOCKET and WSAEAFNOSUPPORT",
          std::format("{}", WSAGetLastError()));
    WSASetLastError(WSAECONNREFUSED);
    Check(WSAGetLastError() == WSAECONNREFUSED, "WSASetLastError", "");
    char name[64];
    Check(gethostname(name, sizeof(name)) == 0, "gethostname with unistd.h", name);
}

void TestNames()
{
    ADDRINFOA hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    PADDRINFOA found = nullptr;
    int error = getaddrinfo("localhost", "80", &hints, &found);
    Check(error == 0 && found != nullptr && found->ai_addrlen == sizeof(SOCKADDR_IN), "ws2tcpip getaddrinfo", gai_strerror(error));
    freeaddrinfo(found);
    IN_ADDR address{};
    Check(inet_pton(AF_INET, "10.0.2.2", &address) == 1 && address.S_un.S_un_b.s_b1 == 10 && address.S_un.S_un_b.s_b4 == 2,
          "inet_pton and S_un_b", "");
    char text[INET_ADDRSTRLEN];
    Check(std::strcmp(inet_ntop(AF_INET, &address, text, sizeof(text)), "10.0.2.2") == 0, "inet_ntop", text);
}

void TestRefusedConnect()
{
    SOCKET refused = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    u_long nonBlocking = 1;
    Check(ioctlsocket(refused, FIONBIO, &nonBlocking) == 0, "ioctlsocket FIONBIO", "");
    SOCKADDR_IN closed = AddressOf(HOST_ADDRESS, CLOSED_PORT);
    int connected = connect(refused, reinterpret_cast<SOCKADDR *>(&closed), sizeof(closed));
    Check(connected == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK, "non-blocking connect", "WSAEWOULDBLOCK");
    fd_set failed;
    FD_ZERO(&failed);
    FD_SET(refused, &failed);
    TIMEVAL timeout{5, 0};
    int ready = select(0, nullptr, nullptr, &failed, &timeout);
    Check(ready == 1 && failed.fd_count == 1 && failed.fd_array[0] == refused, "select's except set has the refused connect",
          std::format("ready {}", ready));
    int error = 0;
    int length = sizeof(error);
    getsockopt(refused, SOL_SOCKET, SO_ERROR, reinterpret_cast<char *>(&error), &length);
    Check(error != 0, "SO_ERROR after the refusal", std::format("{}", error));
    Check(closesocket(refused) == 0, "closesocket", "");
}

void TestEcho()
{
    SOCKET connection = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    DWORD timeout = 3000;
    Check(setsockopt(connection, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char *>(&timeout), sizeof(timeout)) == 0,
          "SO_RCVTIMEO in milliseconds", "3000");
    BOOL noDelay = TRUE;
    Check(setsockopt(connection, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&noDelay), sizeof(noDelay)) == 0,
          "TCP_NODELAY as a BOOL", "");
    SOCKADDR_IN echo = AddressOf(HOST_ADDRESS, ECHO_PORT);
    Check(connect(connection, reinterpret_cast<SOCKADDR *>(&echo), sizeof(echo)) == 0, "connect", "");
    const char message[] = "Winsock";
    Check(send(connection, message, sizeof(message), 0) == static_cast<int>(sizeof(message)), "send", "");
    fd_set readable;
    FD_ZERO(&readable);
    FD_SET(connection, &readable);
    TIMEVAL wait{5, 0};
    int ready = select(0, &readable, nullptr, nullptr, &wait);
    bool found = false;
    for (u_int index = 0; index < readable.fd_count; index++)
        found = found || readable.fd_array[index] == connection;
    Check(ready == 1 && found, "select read set, walked through fd_array", "");
    WSAPOLLFD polled{connection, POLLRDNORM, 0};
    Check(WSAPoll(&polled, 1, 1000) == 1 && (polled.revents & POLLRDNORM) != 0, "WSAPoll", std::format("revents {:#x}", polled.revents));
    char reply[sizeof(message)] = {};
    int total = 0;
    while (total < static_cast<int>(sizeof(reply))) {
        int count = recv(connection, reply + total, static_cast<int>(sizeof(reply)) - total, 0);
        if (count <= 0)
            break;
        total += count;
    }
    Check(total == static_cast<int>(sizeof(message)) && std::memcmp(reply, message, sizeof(message)) == 0, "recv", reply);
    LINGER lingering{1, 0};
    Check(setsockopt(connection, SOL_SOCKET, SO_LINGER, reinterpret_cast<const char *>(&lingering), sizeof(lingering)) == 0, "SO_LINGER",
          "");
    BOOL exclusive = TRUE;
    Check(setsockopt(connection, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char *>(&exclusive), sizeof(exclusive)) == 0,
          "SO_EXCLUSIVEADDRUSE", "");
    Check(shutdown(connection, SD_BOTH) == 0, "shutdown SD_BOTH", "");
    closesocket(connection);
    Check(WSACleanup() == 0, "WSACleanup", "");
}

}  // namespace

void TestWinsock()
{
    TestStartAndErrors();
    TestNames();
    if (!HostServersReachable()) {
        Skip("Winsock to the PC", "host_servers.py is not running");
        return;
    }
    TestRefusedConnect();
    TestEcho();
}

}  // namespace tests::network
