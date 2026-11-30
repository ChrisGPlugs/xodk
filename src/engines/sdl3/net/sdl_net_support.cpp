// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// What SDL_net needs beyond lwIP's socket layer (sdl_net_sockets.h): numeric getnameinfo(), gai_strerror(), and
// getifaddrs() from xodk::network's addresses; and NET_Init, which starts the network with the console's settings
// (xodk::network::Initialize) when the title has not started it, then runs SDL_net's own initialisation.

#include <SDL3/SDL.h>
#include <SDL3_net/SDL_net.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <xodk/network/network.hpp>

// Last: lwIP's socket names are macros, which must not reach the headers above.
#include <sdl_net_sockets.h>

namespace {

namespace network = xodk::network;

// The name lwIP gives the NIC's interface, for a title that cannot get it from lwIP.
constexpr const char *FALLBACK_INTERFACE_NAME = "xb0";

// One interface's entry and what it points to, allocated together so that freeifaddrs frees it with one call.
struct InterfaceBlock {
    ifaddrs entry;
    sockaddr_in address;
    sockaddr_in netmask;
    sockaddr_in broadcast;
    char name[IF_NAMESIZE];
};

sockaddr_in SocketAddressOf(uint32_t networkOrderAddress)
{
    sockaddr_in address{};
    address.sin_len = sizeof(address);
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = networkOrderAddress;
    return address;
}

uint32_t NetworkOrderOf(network::Ipv4Address address)
{
    uint32_t value = 0;
    std::memcpy(&value, address.octets.data(), sizeof(value));
    return value;
}

// Writes text to buffer (size bytes); false when it does not fit.
bool CopyText(const char *text, char *buffer, socklen_t size)
{
    size_t length = std::strlen(text);
    if (length + 1 > size)
        return false;
    std::memcpy(buffer, text, length + 1);
    return true;
}

}  // namespace

// --- Names

extern "C" int xodk_sdl_net_getnameinfo(const struct sockaddr *address, socklen_t addressLength, char *host, socklen_t hostLength,
                                        char *service, socklen_t serviceLength, int)
{
    char text[INET6_ADDRSTRLEN];
    uint16_t port = 0;
    if (address->sa_family == AF_INET && addressLength >= sizeof(sockaddr_in)) {
        const auto *ipv4 = reinterpret_cast<const sockaddr_in *>(address);
        if (lwip_inet_ntop(AF_INET, &ipv4->sin_addr, text, sizeof(text)) == nullptr)
            return EAI_FAIL;
        port = lwip_ntohs(ipv4->sin_port);
    } else if (address->sa_family == AF_INET6 && addressLength >= sizeof(sockaddr_in6)) {
        const auto *ipv6 = reinterpret_cast<const sockaddr_in6 *>(address);
        if (lwip_inet_ntop(AF_INET6, &ipv6->sin6_addr, text, sizeof(text)) == nullptr)
            return EAI_FAIL;
        port = lwip_ntohs(ipv6->sin6_port);
    } else {
        return EAI_FAMILY;
    }
    if (host != nullptr && hostLength > 0 && !CopyText(text, host, hostLength))
        return EAI_OVERFLOW;
    if (service != nullptr && serviceLength > 0) {
        char number[8];
        std::snprintf(number, sizeof(number), "%u", static_cast<unsigned int>(port));
        if (!CopyText(number, service, serviceLength))
            return EAI_OVERFLOW;
    }
    return 0;
}

extern "C" const char *xodk_sdl_net_gai_strerror(int error)
{
    switch (error) {
    case 0:
        return "Success";
    case EAI_NONAME:
        return "Name does not resolve";
    case EAI_SERVICE:
        return "Unknown service";
    case EAI_FAIL:
        return "Name lookup failed";
    case EAI_MEMORY:
        return "Out of memory";
    case EAI_FAMILY:
        return "Address family not supported";
    case EAI_OVERFLOW:
        return "Result does not fit";
    case EAI_SYSTEM:
        return std::strerror(errno);
    }
    return "Unknown name lookup error";
}

// --- Interfaces

extern "C" int xodk_sdl_net_getifaddrs(struct ifaddrs **interfaces)
{
    *interfaces = nullptr;
    if (!network::IsStarted())
        return 0;
    network::InterfaceAddresses addresses = network::GetAddresses();
    if (addresses.address == network::ANY_ADDRESS)
        return 0;
    auto *block = static_cast<InterfaceBlock *>(std::calloc(1, sizeof(InterfaceBlock)));
    if (block == nullptr) {
        errno = ENOMEM;
        return -1;
    }
    uint32_t address = NetworkOrderOf(addresses.address);
    uint32_t netmask = NetworkOrderOf(addresses.subnetMask);
    block->address = SocketAddressOf(address);
    block->netmask = SocketAddressOf(netmask);
    block->broadcast = SocketAddressOf(address | ~netmask);
    if (lwip_if_indextoname(1, block->name) == nullptr)
        std::snprintf(block->name, sizeof(block->name), "%s", FALLBACK_INTERFACE_NAME);
    block->entry.ifa_name = block->name;
    block->entry.ifa_flags = IFF_UP | IFF_BROADCAST;
    block->entry.ifa_addr = reinterpret_cast<sockaddr *>(&block->address);
    block->entry.ifa_netmask = reinterpret_cast<sockaddr *>(&block->netmask);
    block->entry.ifa_broadaddr = reinterpret_cast<sockaddr *>(&block->broadcast);
    *interfaces = &block->entry;
    return 0;
}

// The entry is the first member of its block, so the block is freed through it.
extern "C" void xodk_sdl_net_freeifaddrs(struct ifaddrs *interfaces)
{
    std::free(interfaces);
}

// --- NET_Init

extern "C" bool NET_Init(void)
{
    if (!network::IsStarted()) {
        network::InitializeResult started = network::Initialize(nullptr);
        if (started != network::InitializeResult::SUCCESS)
            return SDL_SetError("The network did not start: %s", network::DescribeInitializeResult(started));
    }
    return xodk_sdl_net_initialize_library();
}
