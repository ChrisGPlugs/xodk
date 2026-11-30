// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The network test: starting the network (on first use by socket(), again after Shutdown, a retry after a failed start,
// and in a title launched by one that left the network running), the standard socket functions (posix_checks.cpp), the
// Winsock names (winsock_checks.cpp), TLS and HTTPS against the PC's servers (tls_checks.cpp, host_servers.py) and the
// speed of the ciphers and key exchanges (cryptography_benchmark.cpp). Each check prints PASS or FAIL to the debug
// output ("network_sockets: PASS ..."); checks that need the PC print SKIP without it. Runs: with xemu's nat network
// and host_servers.py (everything), with no network or no DHCP server (the failed start and its retry). After the full
// run the title launches itself, leaving the network running as a title that does not stop it does, and the second run
// checks that the network starts again.

#include <arpa/inet.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <format>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <xodk.hpp>

#include "checks.hpp"
#include "test_status.hpp"

namespace status = tests::status;
namespace network = xodk::network;

namespace tests::network {

namespace {

int failures = 0;

// The launch data the first run gives the second.
constexpr char SECOND_RUN_MARK[] = "XODK network test: second run";

void Report(status::Verdict verdict, const char *word, const std::string &check, const std::string &detail)
{
    status::Report(verdict, "network_sockets: %s %s %s\n", word, check.c_str(), detail.c_str());
}

}  // namespace

void Check(bool passed, const std::string &check, const std::string &detail)
{
    if (!passed)
        failures++;
    Report(passed ? status::Verdict::PASS : status::Verdict::FAIL, passed ? "PASS" : "FAIL", check, detail);
}

void Info(const std::string &check, const std::string &detail)
{
    Report(status::Verdict::INFO, "INFO", check, detail);
}

void Skip(const std::string &check, const std::string &detail)
{
    Report(status::Verdict::SKIP, "SKIP", check, detail);
}

bool HostServersReachable()
{
    static int reachable = -1;
    if (reachable >= 0)
        return reachable == 1;
    int connection = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(ECHO_PORT);
    address.sin_addr.s_addr = inet_addr(HOST_ADDRESS);
    timeval timeout{3, 0};
    setsockopt(connection, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    char reply[4] = {};
    bool connected = connect(connection, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0;
    reachable = connected && send(connection, "ping", 4, 0) == 4 && recv(connection, reply, sizeof(reply), MSG_WAITALL) == 4 &&
                        std::memcmp(reply, "ping", 4) == 0
                    ? 1
                    : 0;
    close(connection);
    return reachable == 1;
}

}  // namespace tests::network

namespace {

using namespace tests::network;

// --- Starting the network

// Without a network (xemu's --no-net) or a DHCP server: a failed start leaves nothing running, so a retry gives a
// result again (it used to stop the title at an assertion), and socket() reports the network down.
void TestFailedStart()
{
    status::Begin("a failed start and its retry");
    network::InitializeResult first = network::Initialize(nullptr);
    Check(first != network::InitializeResult::SUCCESS, "start without a network", network::DescribeInitializeResult(first));
    network::InitializeResult retry = network::Initialize(nullptr);
    Check(retry == first, "retry after a failed start", network::DescribeInitializeResult(retry));
    Check(!network::IsStarted(), "not started after failures", "");
    errno = 0;
    int descriptor = socket(AF_INET, SOCK_STREAM, 0);
    Check(descriptor < 0 && errno == ENETDOWN, "socket() without a network", std::format("{} errno {}", descriptor, errno));
    if (descriptor >= 0)
        close(descriptor);
}

// The network starts on the first socket(), a later Initialize returns SUCCESS, and it starts again after Shutdown.
// False when it did not start (no network).
bool TestStart()
{
    status::Begin("starting the network");
    Check(!network::IsStarted(), "not started at first", "");
    errno = 0;
    int descriptor = socket(AF_INET, SOCK_STREAM, 0);
    if (descriptor < 0) {
        Info("socket() starts the network", std::format("no network: errno {}", errno));
        return false;
    }
    Check(network::IsStarted() && descriptor >= 3, "socket() starts the network", std::format("descriptor {}", descriptor));
    close(descriptor);
    network::InitializeResult again = network::Initialize(nullptr);
    Check(again == network::InitializeResult::SUCCESS, "Initialize while running", network::DescribeInitializeResult(again));
    network::Shutdown();
    Check(!network::IsStarted(), "Shutdown stops it", "");
    network::InitializeResult restarted = network::Initialize(nullptr);
    network::InterfaceAddresses addresses = network::GetAddresses();
    Check(restarted == network::InitializeResult::SUCCESS && addresses.address != network::ANY_ADDRESS, "start after Shutdown",
          std::format("{}, address {}", network::DescribeInitializeResult(restarted), network::FormatAddress(addresses.address)));
    Info("DNS servers", std::format("{} and {}", network::FormatAddress(addresses.primaryDns), network::FormatAddress(addresses.secondaryDns)));
    return restarted == network::InitializeResult::SUCCESS;
}

// The second run: the first left the NIC running when it launched this one.
void TestStartAfterNetworkTitle()
{
    status::Begin("starting after a network title");
    network::InitializeResult started = network::Initialize(nullptr);
    network::InterfaceAddresses addresses = network::GetAddresses();
    Check(started == network::InitializeResult::SUCCESS, "start after a title that left the network running",
          std::format("{}, address {}", network::DescribeInitializeResult(started), network::FormatAddress(addresses.address)));
    if (started == network::InitializeResult::SUCCESS)
        Check(HostServersReachable(), "echo after the relaunch", HOST_ADDRESS);
}

void Relaunch()
{
    char path[256];
    static char data[xodk::title::LAUNCH_DATA_BYTES] = {};
    std::memcpy(data, SECOND_RUN_MARK, sizeof(SECOND_RUN_MARK));
    if (!xodk::title::GetImagePath(path, sizeof(path))) {
        Check(false, "relaunch", "no image path");
        return;
    }
    std::printf("network_sockets: relaunching %s with the network left running\n", path);
    Check(xodk::title::LaunchTitle(path, data), "relaunch", path);
}

bool IsSecondRun()
{
    const uint8_t *data = nullptr;
    if (xodk::title::GetLaunchData(&data) != xodk::title::LaunchKind::BY_TITLE || data == nullptr)
        return false;
    return std::memcmp(data, SECOND_RUN_MARK, sizeof(SECOND_RUN_MARK)) == 0;
}

}  // namespace

int main()
{
    bool secondRun = IsSecondRun();
    std::printf("network_sockets: starting (%s run)\n", secondRun ? "second" : "first");
    status::Start("network_sockets", secondRun ? 1 : 6);
    bool relaunch = false;
    if (secondRun) {
        TestStartAfterNetworkTitle();
    } else if (!TestStart()) {
        TestFailedStart();
    } else {
        if (!HostServersReachable())
            Skip("the PC's servers", std::format("host_servers.py does not answer at {}: the checks that need it skip", HOST_ADDRESS));
        status::Begin("standard sockets");
        TestPosixSockets();
        status::Begin("Winsock names");
        TestWinsock();
        status::Begin("TLS");
        TestTls();
        status::Begin("cryptography speed");
        BenchmarkCryptography();
        relaunch = true;
    }
    std::printf("network_sockets: done (%s run), %d failed\n", secondRun ? "second" : "first", failures);
    status::Finish();
    if (relaunch)
        Relaunch();
    while (true)
        sleep(1);
}
