// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// A small HTTP client written as for Linux or a BSD, with nothing of XODK in it and no #ifdef: the proof that a
// portable POSIX socket program builds and runs on the console unchanged (tests/portable_sockets/Makefile builds it for
// the console, make host builds the same file for the PC). It fetches http://HOST:PORT/PATH (10.0.2.2:5520/hello, the
// PC's server of tests/network_sockets/host_servers.py, unless given) and prints the status line and the body.

#include <arpa/inet.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <string>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

namespace {

// Connects to host:port with a non-blocking connect that waits at most five seconds; the socket, or -1.
int ConnectTo(const char *host, const char *port)
{
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo *found = nullptr;
    int error = getaddrinfo(host, port, &hints, &found);
    if (error != 0) {
        std::fprintf(stderr, "http_get: %s: %s\n", host, gai_strerror(error));
        return -1;
    }
    int connection = -1;
    for (addrinfo *answer = found; answer != nullptr && connection < 0; answer = answer->ai_next) {
        connection = socket(answer->ai_family, answer->ai_socktype, answer->ai_protocol);
        if (connection < 0)
            continue;
        int one = 1;
        setsockopt(connection, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        int flags = fcntl(connection, F_GETFL, 0);
        fcntl(connection, F_SETFL, flags | O_NONBLOCK);
        if (connect(connection, answer->ai_addr, answer->ai_addrlen) != 0 && errno != EINPROGRESS) {
            close(connection);
            connection = -1;
            continue;
        }
        fd_set writable;
        FD_ZERO(&writable);
        FD_SET(connection, &writable);
        timeval timeout = {5, 0};
        int failure = 0;
        socklen_t length = sizeof(failure);
        if (select(connection + 1, nullptr, &writable, nullptr, &timeout) != 1 ||
            getsockopt(connection, SOL_SOCKET, SO_ERROR, &failure, &length) != 0 || failure != 0) {
            std::fprintf(stderr, "http_get: connect: %s\n", std::strerror(failure != 0 ? failure : ETIMEDOUT));
            close(connection);
            connection = -1;
            continue;
        }
        fcntl(connection, F_SETFL, flags);
    }
    freeaddrinfo(found);
    return connection;
}

}  // namespace

int main(int argumentCount, char **arguments)
{
    const char *host = argumentCount > 1 ? arguments[1] : "10.0.2.2";
    const char *port = argumentCount > 2 ? arguments[2] : "5520";
    const char *path = argumentCount > 3 ? arguments[3] : "/hello";
    int connection = ConnectTo(host, port);
    if (connection < 0) {
        std::printf("http_get: FAIL no connection to %s:%s\n", host, port);
        return 1;
    }
    std::string request = std::string("GET ") + path + " HTTP/1.1\r\nHost: " + host + "\r\nConnection: close\r\n\r\n";
    if (write(connection, request.data(), request.size()) != static_cast<ssize_t>(request.size())) {
        std::printf("http_get: FAIL write: %s\n", std::strerror(errno));
        close(connection);
        return 1;
    }
    std::string response;
    char buffer[1024];
    pollfd waited = {connection, POLLIN, 0};
    while (poll(&waited, 1, 5000) == 1) {
        ssize_t count = read(connection, buffer, sizeof(buffer));
        if (count <= 0)
            break;
        response.append(buffer, static_cast<size_t>(count));
    }
    close(connection);
    size_t lineEnd = response.find("\r\n");
    size_t bodyStart = response.find("\r\n\r\n");
    if (lineEnd == std::string::npos || bodyStart == std::string::npos) {
        std::printf("http_get: FAIL no HTTP response (%zu bytes)\n", response.size());
        return 1;
    }
    std::printf("http_get: PASS %s, body: %s", response.substr(0, lineEnd).c_str(), response.substr(bodyStart + 4).c_str());
    return 0;
}
