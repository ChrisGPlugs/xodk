// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2022 Stefan Schmidt
// SPDX-FileCopyrightText: 2026 XODK contributors

// The network's start: the IPv4 set-up from the caller or the console's settings, lwIP's thread, the NIC's interface
// added and made the default, then DHCP (waiting for an address) and the DNS servers; and the addresses it runs with.

#include "network/network_start.h"
#include "network/nic/lwip_interface.h"

#include <atomic>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <mutex>

#include <lwip/dhcp.h>
#include <lwip/dns.h>
#include <lwip/netifapi.h>
#include <lwip/tcpip.h>
#include <xodk/network/network.hpp>
#include <xodk/network/nic.hpp>
#include <xodk/network/settings.hpp>
#include <xodk/debug/screen.hpp>
#include "runtime/kernel/kernel.h"

namespace xodk::network {

namespace {

// Seconds Initialize waits for a DHCP address.
constexpr int DHCP_WAIT_SECONDS = 10;

struct netif interface;
bool interfaceAdded = false;
// Initialize has succeeded (and Shutdown has not run since).
std::atomic<bool> networkStarted = false;

// What the set-up comes to: DHCP or the addresses, and the DNS servers (0 for none).
struct Ipv4Plan {
    bool dhcp;
    Ipv4Configuration addresses;
};

void SignalStarted(void *event)
{
    KeSetEvent(static_cast<PKEVENT>(event), IO_NO_INCREMENT, FALSE);
}

// lwIP keeps an address as a 32-bit value in network order, the octets in memory as they are written.
ip4_addr_t AddressOf(Ipv4Address value)
{
    ip4_addr_t address;
    std::memcpy(&address.addr, value.octets.data(), sizeof(address.addr));
    return address;
}

Ipv4Address AddressOf(const ip4_addr_t *value)
{
    Ipv4Address address = ANY_ADDRESS;
    if (value != nullptr)
        std::memcpy(address.octets.data(), &value->addr, sizeof(value->addr));
    return address;
}

void SetDnsServer(uint8_t index, Ipv4Address value)
{
    if (value == ANY_ADDRESS)
        return;
    ip_addr_t server;
    ip_addr_copy_from_ip4(server, AddressOf(value));
    dns_setserver(index, &server);
}

// The plan from the console's settings; false when they cannot be read.
bool PlanFromConsoleSettings(Ipv4Plan *plan)
{
    NetworkSettings settings;
    if (!LoadNetworkSettings(&settings))
        return false;
    plan->dhcp = (settings.flags & SETTINGS_MANUAL_ADDRESS) == 0;
    plan->addresses = Ipv4Configuration{};
    if (!plan->dhcp) {
        plan->addresses.address = settings.manual.address;
        plan->addresses.subnetMask = settings.manual.subnetMask;
        plan->addresses.gateway = settings.manual.gateway;
    }
    if ((settings.flags & SETTINGS_MANUAL_DNS) != 0) {
        plan->addresses.primaryDns = settings.manual.primaryDns;
        plan->addresses.secondaryDns = settings.manual.secondaryDns;
    }
    return true;
}

}  // namespace

// --- Addresses

std::string FormatAddress(Ipv4Address address)
{
    char text[16];
    std::snprintf(text, sizeof(text), "%u.%u.%u.%u", address.octets[0], address.octets[1], address.octets[2], address.octets[3]);
    return text;
}

std::optional<Ipv4Address> ParseAddress(std::string_view text)
{
    Ipv4Address address = ANY_ADDRESS;
    const char *position = text.data();
    const char *end = text.data() + text.size();
    for (size_t index = 0; index < address.octets.size(); index++) {
        if (index > 0) {
            if (position == end || *position != '.')
                return std::nullopt;
            position++;
        }
        unsigned int octet = 256;
        std::from_chars_result parsed = std::from_chars(position, end, octet);
        if (parsed.ec != std::errc() || parsed.ptr == position || octet > 255)
            return std::nullopt;
        address.octets[index] = static_cast<uint8_t>(octet);
        position = parsed.ptr;
    }
    if (position != end)
        return std::nullopt;
    return address;
}

// --- Starting the network

const char *DescribeInitializeResult(InitializeResult result)
{
    switch (result) {
    case InitializeResult::SUCCESS:
        return "network started";
    case InitializeResult::SETTINGS_UNREADABLE:
        return "the console's network settings could not be read";
    case InitializeResult::INTERFACE_FAILED:
        return "the network adapter did not start";
    case InitializeResult::NO_DHCP_ADDRESS:
        return "no DHCP server gave an address";
    }
    return "unknown result";
}

namespace {

// Serialises starting and stopping: Initialize, Shutdown and the standard socket functions' first use may run on
// several threads at once.
std::mutex startLock;
// lwIP's thread runs (it is started once and runs for the rest of the title).
bool stackStarted = false;
// DHCP was started on the interface.
bool dhcpRunning = false;

// How long StopInterface waits for lwIP's thread to finish the frames already handed to it.
constexpr int64_t DRAIN_WAIT_100_NANOSECONDS = -10000000;

// Starts lwIP's thread the first time.
void StartStack()
{
    if (stackStarted)
        return;
    KEVENT started;
    KeInitializeEvent(&started, SynchronizationEvent, FALSE);
    tcpip_init(SignalStarted, &started);
    KeWaitForSingleObject(&started, Executive, KernelMode, FALSE, nullptr);
    stackStarted = true;
}

// Takes the interface out of lwIP and stops the NIC, so the next Initialize starts from nothing: DHCP stopped, the
// NIC's receiver paused, the frames lwIP's thread still holds processed (while their buffers exist), then the NIC
// stopped (interrupt disconnected, rings freed) and the interface removed.
void StopInterface()
{
    if (!interfaceAdded)
        return;
    if (dhcpRunning) {
        netifapi_dhcp_stop(&interface);
        dhcpRunning = false;
    }
    netifapi_netif_set_down(&interface);
    nic::PauseTransfers();
    KEVENT drained;
    KeInitializeEvent(&drained, SynchronizationEvent, FALSE);
    if (tcpip_callback(SignalStarted, &drained) == ERR_OK) {
        LARGE_INTEGER wait;
        wait.QuadPart = DRAIN_WAIT_100_NANOSECONDS;
        KeWaitForSingleObject(&drained, Executive, KernelMode, FALSE, &wait);
    }
    nic::Stop();
    netifapi_netif_remove(&interface);
    interface = netif{};
    interfaceAdded = false;
}

}  // namespace

InitializeResult Initialize(const Ipv4Settings *settings)
{
    std::lock_guard<std::mutex> locked(startLock);
    if (networkStarted)
        return InitializeResult::SUCCESS;

    Ipv4Plan plan{};
    if (settings == nullptr || settings->mode == AddressMode::CONSOLE_SETTINGS) {
        if (!PlanFromConsoleSettings(&plan))
            return InitializeResult::SETTINGS_UNREADABLE;
    } else {
        plan.dhcp = settings->mode == AddressMode::DHCP;
        if (!plan.dhcp)
            plan.addresses = Ipv4Configuration{settings->address, settings->subnetMask, settings->gateway, ANY_ADDRESS, ANY_ADDRESS};
    }
    if (settings != nullptr && (settings->primaryDns != ANY_ADDRESS || settings->secondaryDns != ANY_ADDRESS)) {
        plan.addresses.primaryDns = settings->primaryDns;
        plan.addresses.secondaryDns = settings->secondaryDns;
    }

    StartStack();
    // An interface left by an earlier failed start (there should be none) goes first.
    StopInterface();
    ip4_addr_t address = AddressOf(plan.addresses.address);
    ip4_addr_t subnetMask = AddressOf(plan.addresses.subnetMask);
    ip4_addr_t gateway = AddressOf(plan.addresses.gateway);
    if (netifapi_netif_add(&interface, &address, &subnetMask, &gateway, nullptr, nic::InitializeInterface, tcpip_input) != ERR_OK) {
        // The NIC did not start, or stopped again (nic::InitializeInterface): nothing is left running.
        nic::Stop();
        interface = netif{};
        debug::screen::Print("network: the adapter's interface could not be added\n");
        return InitializeResult::INTERFACE_FAILED;
    }
    interfaceAdded = true;
    netifapi_netif_set_default(&interface);
    netifapi_netif_set_up(&interface);

    if (plan.dhcp) {
        netifapi_dhcp_start(&interface);
        dhcpRunning = true;
        LARGE_INTEGER second;
        second.QuadPart = -10000000;
        for (int waited = 0; dhcp_supplied_address(&interface) == 0; waited++) {
            if (waited == DHCP_WAIT_SECONDS - 1) {
                StopInterface();
                return InitializeResult::NO_DHCP_ADDRESS;
            }
            KeDelayExecutionThread(KernelMode, FALSE, &second);
        }
    }
    SetDnsServer(0, plan.addresses.primaryDns);
    SetDnsServer(1, plan.addresses.secondaryDns);
    networkStarted = true;
    return InitializeResult::SUCCESS;
}

void Shutdown()
{
    std::lock_guard<std::mutex> locked(startLock);
    StopInterface();
    networkStarted = false;
}

bool IsStarted()
{
    return networkStarted;
}

bool StartOnFirstUse()
{
    if (networkStarted)
        return true;
    return Initialize(nullptr) == InitializeResult::SUCCESS;
}

// --- The console's addresses

InterfaceAddresses GetAddresses()
{
    InterfaceAddresses addresses{};
    if (!interfaceAdded)
        return addresses;
    addresses.address = AddressOf(netif_ip4_addr(&interface));
    addresses.subnetMask = AddressOf(netif_ip4_netmask(&interface));
    addresses.gateway = AddressOf(netif_ip4_gw(&interface));
    addresses.primaryDns = AddressOf(ip_2_ip4(dns_getserver(0)));
    addresses.secondaryDns = AddressOf(ip_2_ip4(dns_getserver(1)));
    std::memcpy(addresses.macAddress.data(), nic::GetMacAddress(), addresses.macAddress.size());
    addresses.linkUp = nic::IsLinkUp();
    return addresses;
}

}  // namespace xodk::network
