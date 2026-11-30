// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// TLS (xodk::network::tls) against the PC's servers: the random generator, the certificate authorities (the test
// authority and Mozilla's bundle from the disc), handshakes with TLS 1.2 and 1.3, RSA and ECDSA keys and each key
// exchange (with their times), the certificate failures (expired, another name, an authority not trusted), HTTPS GET
// (Content-Length and chunked), the transfer speed with each cipher, and a real site when xemu reaches the internet.

#include <arpa/inet.h>
#include <chrono>
#include <cstring>
#include <format>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>
#include <xodk/network/tls.hpp>

#include "checks.hpp"

namespace tests::network {

namespace {

namespace tls = xodk::network::tls;

// The test authority on the disc (make_certificates.py) and the SDK's Mozilla bundle (XODK_CA_BUNDLE).
constexpr const char *TEST_AUTHORITY_PATH = "D:\\certificates\\test_ca.pem";

tls::CertificateAuthorities testAuthority;
tls::CertificateAuthorities mozillaAuthorities;

tls::ClientSettings TestSettings()
{
    tls::ClientSettings settings;
    settings.authorities = &testAuthority;
    settings.timeout = std::chrono::milliseconds(20000);
    return settings;
}

const char *NameOf(tls::KeyExchange keyExchange)
{
    switch (keyExchange) {
    case tls::KeyExchange::X25519:
        return "X25519";
    case tls::KeyExchange::P256:
        return "P-256";
    case tls::KeyExchange::P384:
        return "P-384";
    default:
        return "any";
    }
}

void TestRandom()
{
    std::byte first[32];
    std::byte second[32];
    bool generated = tls::GenerateRandom(first) == tls::Result::SUCCESS && tls::GenerateRandom(second) == tls::Result::SUCCESS;
    tls::RandomInfo info = tls::GetRandomInfo();
    Check(generated && info.seeded && std::memcmp(first, second, sizeof(first)) != 0, "random generator seeded",
          std::format("{} ms, seed file read {}, written {}", info.seedingMilliseconds, info.seedFileRead, info.seedFileWritten));
}

void TestAuthorities()
{
    size_t count = 0;
    tls::Result loaded = tls::LoadCertificateAuthorities(testAuthority, TEST_AUTHORITY_PATH, &count);
    Check(loaded == tls::Result::SUCCESS && count == 1, "load the test authority", std::format("{}, {}", tls::DescribeResult(loaded), count));
    auto started = std::chrono::steady_clock::now();
    loaded = tls::LoadCertificateAuthorities(mozillaAuthorities, tls::DISC_CA_BUNDLE_PATH, &count);
    auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
    Check(loaded == tls::Result::SUCCESS && count > 100, "load Mozilla's bundle", std::format("{} certificates in {} ms", count, milliseconds));
    tls::CertificateAuthorities missing;
    Check(tls::LoadCertificateAuthorities(missing, "D:\\no_such_file.pem") == tls::Result::FILE_UNREADABLE, "a missing file",
          "FILE_UNREADABLE");
    const char garbage[] = "-----BEGIN CERTIFICATE-----\nnot base64\n-----END CERTIFICATE-----\n";
    Check(tls::AddCertificateAuthorities(missing, std::as_bytes(std::span(garbage))) == tls::Result::BAD_CERTIFICATE_DATA, "bad PEM",
          "BAD_CERTIFICATE_DATA");
}

// A handshake, an echo over it, and its time.
void TestHandshake(uint16_t port, const char *server, tls::Version version, tls::KeyExchange keyExchange)
{
    tls::ClientSettings settings = TestSettings();
    settings.minimumVersion = version;
    settings.maximumVersion = version;
    settings.keyExchange = keyExchange;
    tls::Connection connection;
    tls::Result result = tls::Connect(connection, HOST_ADDRESS, port, settings);
    std::string check = std::format("handshake {} {} {}", version == tls::Version::TLS_1_3 ? "TLS 1.3" : "TLS 1.2", server, NameOf(keyExchange));
    if (result != tls::Result::SUCCESS) {
        Check(false, check, tls::DescribeResult(result));
        return;
    }
    tls::SessionInfo info = tls::GetSessionInfo(connection);
    const char message[] = "over TLS";
    size_t received = 0;
    std::byte reply[sizeof(message)];
    bool echoed = tls::Send(connection, std::as_bytes(std::span(message))) == tls::Result::SUCCESS &&
                  tls::Receive(connection, reply, &received) == tls::Result::SUCCESS && received > 0;
    Check(echoed, check, std::format("{} {}, {} ms", info.version, info.cipherSuite, info.handshakeMilliseconds));
}

void TestHandshakes()
{
    TestHandshake(TLS13_RSA_PORT, "RSA-2048", tls::Version::TLS_1_3, tls::KeyExchange::X25519);
    TestHandshake(TLS13_RSA_PORT, "RSA-2048", tls::Version::TLS_1_3, tls::KeyExchange::P256);
    TestHandshake(TLS13_ECDSA_PORT, "ECDSA P-256", tls::Version::TLS_1_3, tls::KeyExchange::X25519);
    TestHandshake(TLS13_ECDSA_PORT, "ECDSA P-256", tls::Version::TLS_1_3, tls::KeyExchange::P256);
    TestHandshake(TLS12_RSA_PORT, "RSA-2048", tls::Version::TLS_1_2, tls::KeyExchange::X25519);
    TestHandshake(TLS12_RSA_PORT, "RSA-2048", tls::Version::TLS_1_2, tls::KeyExchange::P256);
    // TLS 1.2 ties the certificate's curve to the groups offered: an ECDSA P-256 server needs P-256 among them.
    TestHandshake(TLS12_ECDSA_PORT, "ECDSA P-256", tls::Version::TLS_1_2, tls::KeyExchange::ANY);
    TestHandshake(TLS12_ECDSA_PORT, "ECDSA P-256", tls::Version::TLS_1_2, tls::KeyExchange::P256);
    TestHandshake(TLS13_ECDSA_PORT, "ECDSA P-256", tls::Version::TLS_1_3, tls::KeyExchange::P384);
}

// Over a socket the test connects itself, verified for the certificate's name rather than its address.
void TestSecureByName()
{
    int socket = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(TLS13_ECDSA_PORT);
    inet_pton(AF_INET, HOST_ADDRESS, &address.sin_addr);
    if (connect(socket, reinterpret_cast<sockaddr *>(&address), sizeof(address)) != 0) {
        close(socket);
        Check(false, "Secure over a connected socket", "connect failed");
        return;
    }
    tls::Connection connection;
    tls::Result result = tls::Secure(connection, socket, TEST_SERVER_NAME, TestSettings());
    Check(result == tls::Result::SUCCESS, "Secure over a connected socket, by name", tls::DescribeResult(result));
}

void TestFailures()
{
    tls::Connection connection;
    tls::Result result = tls::Connect(connection, HOST_ADDRESS, TLS_EXPIRED_PORT, TestSettings());
    Check(result == tls::Result::CERTIFICATE_EXPIRED, "expired certificate refused", tls::DescribeResult(result));
    tls::ClientSettings ignoreDates = TestSettings();
    ignoreDates.validityDates = tls::ValidityDates::NEVER_CHECK;
    result = tls::Connect(connection, HOST_ADDRESS, TLS_EXPIRED_PORT, ignoreDates);
    Check(result == tls::Result::SUCCESS && !tls::GetSessionInfo(connection).datesChecked, "expired certificate with dates not checked",
          tls::DescribeResult(result));
    result = tls::Connect(connection, HOST_ADDRESS, TLS_OTHER_NAME_PORT, TestSettings());
    Check(result == tls::Result::CERTIFICATE_NAME_MISMATCH, "certificate for another name refused", tls::DescribeResult(result));
    result = tls::Connect(connection, HOST_ADDRESS, TLS_UNTRUSTED_PORT, TestSettings());
    Check(result == tls::Result::CERTIFICATE_UNTRUSTED, "untrusted authority refused", tls::DescribeResult(result));
    tls::ClientSettings mozilla = TestSettings();
    mozilla.authorities = &mozillaAuthorities;
    result = tls::Connect(connection, HOST_ADDRESS, TLS13_ECDSA_PORT, mozilla);
    Check(result == tls::Result::CERTIFICATE_UNTRUSTED, "test server against Mozilla's bundle", tls::DescribeResult(result));
    tls::ClientSettings none = TestSettings();
    none.verification = tls::Verification::DO_NOT_VERIFY;
    none.authorities = nullptr;
    result = tls::Connect(connection, HOST_ADDRESS, TLS_UNTRUSTED_PORT, none);
    Check(result == tls::Result::SUCCESS, "DO_NOT_VERIFY connects anyway", tls::DescribeResult(result));
    tls::ClientSettings noAuthorities = TestSettings();
    noAuthorities.authorities = nullptr;
    result = tls::Connect(connection, HOST_ADDRESS, TLS13_ECDSA_PORT, noAuthorities);
    Check(result == tls::Result::NO_AUTHORITIES, "verification without authorities", tls::DescribeResult(result));
    result = tls::Connect(connection, HOST_ADDRESS, CLOSED_PORT, TestSettings());
    Check(result == tls::Result::CONNECTION_FAILED, "nothing listening", tls::DescribeResult(result));
    // Nothing in common: TLS 1.2 with an ECDSA P-256 server and only X25519 offered. The server's alert ends it, and the
    // next connection must work (a reset like this once stalled the console's receiving in xemu, 2026-11-27).
    tls::ClientSettings x25519Only = TestSettings();
    x25519Only.minimumVersion = tls::Version::TLS_1_2;
    x25519Only.maximumVersion = tls::Version::TLS_1_2;
    x25519Only.keyExchange = tls::KeyExchange::X25519;
    result = tls::Connect(connection, HOST_ADDRESS, TLS12_ECDSA_PORT, x25519Only);
    Check(result == tls::Result::HANDSHAKE_FAILED, "nothing in common with the server", tls::DescribeResult(result));
    result = tls::Connect(connection, HOST_ADDRESS, TLS12_ECDSA_PORT, TestSettings());
    Check(result == tls::Result::SUCCESS, "a handshake after a refused one", tls::DescribeResult(result));
    tls::ClientSettings shortWait = TestSettings();
    shortWait.timeout = std::chrono::milliseconds(500);
    result = tls::Connect(connection, HOST_ADDRESS, SILENT_PORT, shortWait);
    Check(result == tls::Result::TIMED_OUT, "a server that never answers", tls::DescribeResult(result));
}

void TestHttps()
{
    std::string base = std::format("https://{}:{}", HOST_ADDRESS, HTTPS_PORT);
    tls::HttpResponse response;
    tls::Result result = tls::HttpsGet((base + "/hello").c_str(), TestSettings(), &response);
    Check(result == tls::Result::SUCCESS && response.status == 200 && response.body == "Hello from the XODK test server.\n",
          "HTTPS GET", std::format("{}, status {}, {} bytes", tls::DescribeResult(result), response.status, response.body.size()));
    result = tls::HttpsGet((base + "/chunked").c_str(), TestSettings(), &response);
    Check(result == tls::Result::SUCCESS && response.body == "Hello from the XODK test server.\n", "HTTPS GET chunked",
          tls::DescribeResult(result));
    result = tls::HttpsGet((base + "/missing").c_str(), TestSettings(), &response);
    Check(result == tls::Result::SUCCESS && response.status == 404, "HTTPS GET 404", std::format("status {}", response.status));
    for (tls::CipherPreference cipher : {tls::CipherPreference::CHACHA20_POLY1305, tls::CipherPreference::AES_GCM}) {
        tls::ClientSettings settings = TestSettings();
        settings.cipher = cipher;
        // The server picks the cipher; TLS 1.2 with ECDSA lets the console's order decide with OpenSSL's defaults.
        auto started = std::chrono::steady_clock::now();
        result = tls::HttpsGet((base + "/big").c_str(), settings, &response);
        auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
        bool intact = response.body.size() == 1024 * 1024 && static_cast<uint8_t>(response.body[300]) == 300 % 256;
        Check(result == tls::Result::SUCCESS && intact,
              std::format("HTTPS 1 MiB, {} preferred", cipher == tls::CipherPreference::AES_GCM ? "AES-GCM" : "ChaCha20-Poly1305"),
              std::format("{} ms, {:.2f} MB/s", milliseconds, milliseconds > 0 ? 1048.576 / static_cast<double>(milliseconds) : 0.0));
    }
}

void TestRealSite()
{
    tls::ClientSettings settings;
    settings.authorities = &mozillaAuthorities;
    tls::HttpResponse response;
    auto started = std::chrono::steady_clock::now();
    tls::Result result = tls::HttpsGet("https://example.com/", settings, &response);
    auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
    if (result == tls::Result::UNKNOWN_HOST || result == tls::Result::CONNECTION_FAILED || result == tls::Result::TIMED_OUT ||
        result == tls::Result::NETWORK_DOWN) {
        Skip("HTTPS to example.com", std::format("{} (no internet through xemu?)", tls::DescribeResult(result)));
        return;
    }
    Check(result == tls::Result::SUCCESS && response.status == 200 && response.body.find("Example Domain") != std::string::npos,
          "HTTPS to example.com with Mozilla's bundle",
          std::format("{}, status {}, {} bytes, {} ms", tls::DescribeResult(result), response.status, response.body.size(), milliseconds));
}

}  // namespace

void TestTls()
{
    TestRandom();
    TestAuthorities();
    if (!HostServersReachable()) {
        Skip("TLS to the PC", "host_servers.py is not running");
    } else {
        TestHandshakes();
        TestSecureByName();
        TestFailures();
        TestHttps();
    }
    TestRealSite();
}

}  // namespace tests::network
