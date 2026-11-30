// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2016 Matt Borgerson
// SPDX-FileCopyrightText: 2018-2022 Stefan Schmidt
// SPDX-FileCopyrightText: 2019 Lucas Eriksson
// SPDX-FileCopyrightText: 2021 Kosmas Raptis
// SPDX-FileCopyrightText: 2026 XODK contributors

// HTTP Server: starts the network (DHCP, or the console's own settings), shows the address, and serves a page on port 80
// with the console's time, to any number of clients from one thread: it waits on the listener and every client's
// socket at once and serves whichever is ready, so a slow client holds up nobody. GET /quit reboots the console.

#include <array>
#include <chrono>
#include <cstddef>
#include <format>
#include <xodk.hpp>
#include <string>
#include <string_view>
#include <vector>

using namespace xodk;
using debug::screen::Print;

namespace {

constexpr std::string_view QUIT_PAGE = "<html><head><title>Restarting...</title></head><body>Restarting...</body></html>";

// A connected client and what it has sent of its current request.
struct Client {
    network::TcpConnection connection;
    network::Endpoint peer;
    std::string request;
};

// The index page: a greeting, the console's UTC time and a link that restarts it.
std::string IndexPage()
{
    auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    return std::format("<html><head><title>XODK</title></head><body><h1>Welcome to the XODK HTTP server!</h1>"
                       "<p>The console's time is {:%Y-%m-%d %H:%M:%S} UTC.</p><hr /><a href=\"/quit\">Restart</a></body></html>",
                       now);
}

std::string Response(std::string_view body)
{
    return std::format("HTTP/1.1 200 OK\r\nContent-type: text/html\r\nContent-Length: {}\r\n\r\n{}", body.size(), body);
}

// Reads what client has sent; answers once its request ends with a blank line. False when the client is gone.
bool ServeClient(Client &client)
{
    std::array<std::byte, 512> buffer;
    size_t received = 0;
    if (network::Receive(client.connection, buffer, &received, std::chrono::milliseconds::zero()) != network::Result::SUCCESS)
        return false;
    client.request.append(reinterpret_cast<const char *>(buffer.data()), received);
    if (!client.request.ends_with("\r\n\r\n"))
        return true;
    std::string_view firstLine(client.request.data(), client.request.find("\r\n"));
    Print("%s: %.*s\n", network::FormatAddress(client.peer.address).c_str(), static_cast<int>(firstLine.size()), firstLine.data());
    bool quit = client.request.starts_with("GET /quit");
    client.request.clear();
    bool sent = network::Send(client.connection, Response(quit ? std::string(QUIT_PAGE) : IndexPage())) == network::Result::SUCCESS;
    if (quit) {
        network::Close(client.connection);
        title::Reboot();
    }
    return sent;
}

}  // namespace

int main()
{
    if (!graphics::video::SetMode(640, 480, 32, graphics::video::DEFAULT_REFRESH_HZ))
        return 1;
    network::InitializeResult started = network::Initialize(nullptr);
    if (started != network::InitializeResult::SUCCESS) {
        Print("Network: %s\n", network::DescribeInitializeResult(started));
        return 1;
    }
    network::InterfaceAddresses addresses = network::GetAddresses();
    Print("\nIP address.. %s\n", network::FormatAddress(addresses.address).c_str());
    Print("Mask........ %s\n", network::FormatAddress(addresses.subnetMask).c_str());
    Print("Gateway..... %s\n\n", network::FormatAddress(addresses.gateway).c_str());

    network::TcpListener listener;
    network::Result listening = network::Listen(listener, 80);
    if (listening != network::Result::SUCCESS) {
        Print("Error: %s\n", network::DescribeResult(listening));
        return 1;
    }
    std::vector<Client> clients;
    std::vector<network::SocketWait> waits;
    for (;;) {
        waits.clear();
        waits.push_back({&listener, false});
        for (Client &client : clients)
            waits.push_back({&client.connection, false});
        network::Result waited = network::WaitForSockets(waits);
        if (waited != network::Result::SUCCESS) {
            Print("Error: %s\n", network::DescribeResult(waited));
            return 1;
        }
        // Clients first: accepting adds to the list the waits were made from.
        for (size_t index = clients.size(); index-- > 0;) {
            if (waits[index + 1].ready && !ServeClient(clients[index]))
                clients.erase(clients.begin() + static_cast<std::ptrdiff_t>(index));
        }
        if (waits[0].ready) {
            Client client;
            if (network::Accept(listener, client.connection, &client.peer) == network::Result::SUCCESS)
                clients.push_back(std::move(client));
        }
    }
}
