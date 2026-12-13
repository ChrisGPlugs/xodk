// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The title tests/remote_debugging/run_debugger_test.py debugs: gdb sets breakpoints in it before it loads, steps through
// StepTarget and reads its variables, sees the network start through the debugger's card (the title's echo through the
// PC's server while gdb stays connected), follows it into its second launch (it starts itself again) and stops at the
// access violation it makes there. The globals are what gdb reads.

#include <arpa/inet.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <xodk.hpp>

namespace output = xodk::debug::output;
namespace network = xodk::network;
namespace title = xodk::title;

namespace {

// The PC's echo server, as the title sees it through xemu's network (or the PC's LAN address for a console:
// make ECHO_HOST=192.0.2.1).
#ifndef REMOTE_DEBUGGING_ECHO_HOST
#define REMOTE_DEBUGGING_ECHO_HOST "10.0.2.2"
#endif
constexpr char ECHO_HOST[] = REMOTE_DEBUGGING_ECHO_HOST;
// The echo server's port: in D:\echo_port.txt when the test writes one beside the title (a free port of each run),
// else this one.
constexpr uint16_t DEFAULT_ECHO_PORT = 47123;
constexpr char ECHO_PORT_FILE[] = "D:\\echo_port.txt";
constexpr char SECOND_LAUNCH_MARK[] = "remote debugging: second launch";

}  // namespace

// Which launch this is (1, then 2 after the title started itself again).
volatile int launchNumber = 0;
// The echo through the network: 0 not tried, 1 came back, -1 failed.
volatile int networkResult = 0;
// The sum of StepTarget's results.
volatile int stepTotal = 0;

int StepTarget(int value)
{
    int doubled = value * 2;
    stepTotal += doubled;
    return doubled;
}

void AfterNetwork()
{
    output::Print("remote_debugging: network result %d\n", networkResult);
}

void MakeAccessViolation()
{
    volatile int *nowhere = nullptr;
    *nowhere = launchNumber;
}

namespace {

uint16_t EchoPort()
{
    FILE *file = std::fopen(ECHO_PORT_FILE, "rb");
    if (file == nullptr)
        return DEFAULT_ECHO_PORT;
    char text[16] = {};
    size_t read = std::fread(text, 1, sizeof(text) - 1, file);
    std::fclose(file);
    long port = read > 0 ? std::strtol(text, nullptr, 10) : 0;
    return port > 0 && port < 65536 ? static_cast<uint16_t>(port) : DEFAULT_ECHO_PORT;
}

int EchoThroughNetwork()
{
    network::Ipv4Settings settings{};
    settings.mode = network::AddressMode::DHCP;
    if (network::Initialize(&settings) != network::InitializeResult::SUCCESS)
        return -1;
    int connection = socket(AF_INET, SOCK_STREAM, 0);
    timeval timeout{5, 0};
    setsockopt(connection, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(EchoPort());
    address.sin_addr.s_addr = inet_addr(ECHO_HOST);
    char reply[4] = {};
    bool echoed = connect(connection, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0 && send(connection, "xodk", 4, 0) == 4 &&
                  recv(connection, reply, sizeof(reply), MSG_WAITALL) == 4 && std::memcmp(reply, "xodk", 4) == 0;
    close(connection);
    return echoed ? 1 : -1;
}

}  // namespace

int main()
{
    const uint8_t *data = nullptr;
    bool second = title::GetLaunchData(&data) == title::LaunchKind::BY_TITLE && data != nullptr &&
                  std::memcmp(data, SECOND_LAUNCH_MARK, sizeof(SECOND_LAUNCH_MARK)) == 0;
    launchNumber = second ? 2 : 1;
    output::Print("remote_debugging: launch %d\n", launchNumber);
    for (int value = 1; value <= 3; value++)
        StepTarget(value);
    if (second) {
        MakeAccessViolation();
        return 0;
    }
    networkResult = EchoThroughNetwork();
    AfterNetwork();
    char path[260];
    static char launchData[title::LAUNCH_DATA_BYTES];
    std::memcpy(launchData, SECOND_LAUNCH_MARK, sizeof(SECOND_LAUNCH_MARK));
    if (title::GetImagePath(path, sizeof(path)))
        static_cast<void>(title::LaunchTitle(path, launchData));
    output::Print("remote_debugging: the second launch did not start\n");
    return 1;
}
