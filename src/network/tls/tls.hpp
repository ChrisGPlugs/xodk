// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// TLS 1.2 and 1.3 client connections (Mbed TLS inside, its names private) and HTTPS GET, over the standard sockets
// (<sys/socket.h>). The server's certificate is verified against the certificate authorities the title loads: the
// SDK ships Mozilla's bundle as share/certificates/mozilla_ca_bundle.pem (MPL-2.0, a data file the title puts on its
// disc: XODK_CA_BUNDLE = yes copies it to D:\ca_bundle.pem), or the title brings its own. The C API is
// <xodk/network/tls.h>.
//
// Two things a title must know (sdk/docs/networking.md "TLS and HTTPS"):
// - Time: a certificate is valid between two dates, and the console's clock may be wrong (a console whose clock
//   battery ran out starts in 2000 or 2001). By default the dates are checked only when the clock is plausible
//   (ValidityDates::CHECK_WHEN_CLOCK_SET); the chain and the name are always checked.
// - Randomness: the console has no random-number hardware. XODK seeds its generator from the processor's timing
//   jitter, conditioned with SHA-256 and health-checked, plus a seed file kept in the title's save folder
//   (E:\UDATA\<title ID>\xodk_random_seed.bin) that carries what earlier runs gathered. It is the best the hardware
//   allows, not a certified source.
//
//     tls::CertificateAuthorities authorities;
//     tls::LoadCertificateAuthorities(authorities, tls::DISC_CA_BUNDLE_PATH);
//     tls::ClientSettings settings;
//     settings.authorities = &authorities;
//     tls::HttpResponse response;
//     if (tls::HttpsGet("https://example.com/", settings, &response) == tls::Result::SUCCESS)
//         debug::screen::Print("%d, %u bytes\n", response.status, static_cast<unsigned>(response.body.size()));

#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <xodk/crypto/hash.hpp>

namespace xodk::network::tls {

// --- Results

enum class Result : uint8_t {
    SUCCESS,
    TIMED_OUT,                 // nothing came within the timeout
    CLOSED,                    // the other end closed the connection
    NETWORK_DOWN,              // the network did not start
    UNKNOWN_HOST,              // the name has no address
    CONNECTION_FAILED,         // the TCP connection could not be made (refused, unreachable)
    CERTIFICATE_UNTRUSTED,     // the server's chain does not end at a trusted authority
    CERTIFICATE_NAME_MISMATCH, // the certificate is for another name
    CERTIFICATE_EXPIRED,       // outside its validity dates (or not valid yet)
    NO_AUTHORITIES,            // verification was asked for without authorities to verify against
    FILE_UNREADABLE,           // a certificate file could not be read
    BAD_CERTIFICATE_DATA,      // a certificate file held no certificate that could be read
    HANDSHAKE_FAILED,          // the server and the console found nothing in common, or the server sent an alert
    NO_RANDOMNESS,             // the random generator could not be seeded
    OUT_OF_MEMORY,
    INVALID_ARGUMENT,
    PROTOCOL_ERROR,            // the server broke the protocol (TLS or HTTP)
    FAILED,                    // anything else
    TOO_MANY_REDIRECTS,        // HTTPS: more redirects than HttpRequestOptions::mostRedirects allows
    REDIRECT_NOT_HTTPS,        // HTTPS: a redirect to a URL that is not https://
    HTTP_ERROR_STATUS,         // a download: the server answered with a status other than 2xx (the status says which)
    WRITE_FAILED,              // a download: the file could not be written; the old one is unchanged
    CHECKSUM_MISMATCH,         // a download: its SHA-256 is not the expected one; the old file is unchanged
    STOPPED,                   // a download: the progress function asked to stop; the old file is unchanged
};

[[nodiscard]] const char *DescribeResult(Result result);

// --- Certificate authorities

// Where XODK_CA_BUNDLE = yes puts Mozilla's bundle on the title's disc.
inline constexpr const char *DISC_CA_BUNDLE_PATH = "D:\\ca_bundle.pem";

// A set of trusted certificates. Moves, does not copy; frees them when destroyed.
class CertificateAuthorities {
public:
    CertificateAuthorities() = default;
    ~CertificateAuthorities();
    CertificateAuthorities(CertificateAuthorities &&other) noexcept;
    CertificateAuthorities &operator=(CertificateAuthorities &&other) noexcept;
    CertificateAuthorities(const CertificateAuthorities &) = delete;
    CertificateAuthorities &operator=(const CertificateAuthorities &) = delete;

private:
    friend struct CertificateAuthoritiesAccess;
    void *chain = nullptr;
};

// Adds the certificates of a PEM bundle or a DER file at path. A bundle whose certificates are partly unreadable keeps
// the readable ones and succeeds; count (or null) gets how many were added.
[[nodiscard]] Result LoadCertificateAuthorities(CertificateAuthorities &authorities, const char *path, size_t *count = nullptr);

// Adds the certificates of PEM text or one DER certificate in memory.
[[nodiscard]] Result AddCertificateAuthorities(CertificateAuthorities &authorities, std::span<const std::byte> data, size_t *count = nullptr);

// --- Settings

enum class Verification : uint8_t {
    VERIFY,         // the chain, the name and (see ValidityDates) the dates
    DO_NOT_VERIFY,  // anyone can pretend to be the server: for tests only
};

enum class ValidityDates : uint8_t {
    CHECK_WHEN_CLOCK_SET,  // checked when the console's clock is past XODK's release (CLOCK_PLAUSIBLE_AFTER)
    ALWAYS_CHECK,
    NEVER_CHECK,
};

enum class Version : uint8_t {
    TLS_1_2,
    TLS_1_3,
};

// The key exchange the console offers (ANY: X25519, then P-256, then P-384). With TLS 1.2 the groups offered also limit
// the curves of the server's ECDSA certificate: one on P-256 needs ANY or P256.
enum class KeyExchange : uint8_t {
    ANY,
    X25519,
    P256,
    P384,
};

// The cipher the console prefers (both are offered, the server picks).
enum class CipherPreference : uint8_t {
    CHACHA20_POLY1305,  // the faster on the Pentium III, which has no AES instructions
    AES_GCM,
};

// The console's clock counts as set after this (2026-01-01 00:00 UTC, seconds since 1970).
inline constexpr int64_t CLOCK_PLAUSIBLE_AFTER = 1767225600;

struct ClientSettings {
    const CertificateAuthorities *authorities = nullptr;
    Verification verification = Verification::VERIFY;
    ValidityDates validityDates = ValidityDates::CHECK_WHEN_CLOCK_SET;
    Version minimumVersion = Version::TLS_1_2;
    Version maximumVersion = Version::TLS_1_3;
    KeyExchange keyExchange = KeyExchange::ANY;
    CipherPreference cipher = CipherPreference::CHACHA20_POLY1305;
    // For each wait: connecting, the handshake, a read, a write.
    std::chrono::milliseconds timeout{30000};
};

// --- Connections

// What a Connection holds (connection.cpp).
struct ConnectionState;

// A TLS connection the caller owns; closed (with a close_notify) when it is destroyed. Moves, does not copy. One
// thread uses it at a time.
class Connection {
public:
    Connection() = default;
    ~Connection();
    Connection(Connection &&other) noexcept;
    Connection &operator=(Connection &&other) noexcept;
    Connection(const Connection &) = delete;
    Connection &operator=(const Connection &) = delete;

    [[nodiscard]] bool IsOpen() const
    {
        return state != nullptr;
    }

private:
    friend struct ConnectionAccess;
    ConnectionState *state = nullptr;
};

// Looks hostName up, connects to port and makes the TLS handshake, verifying the certificate is hostName's.
[[nodiscard]] Result Connect(Connection &connection, const char *hostName, uint16_t port, const ClientSettings &settings);

// Makes the TLS handshake over socket, a connected TCP socket (a descriptor of <sys/socket.h>), which the connection
// then owns (and closes, even when the handshake fails). The certificate must be hostName's (a name or an address).
[[nodiscard]] Result Secure(Connection &connection, int socket, const char *hostName, const ClientSettings &settings);

// Sends all of data; sent (or null) gets how much went.
[[nodiscard]] Result Send(Connection &connection, std::span<const std::byte> data, size_t *sent = nullptr);

[[nodiscard]] inline Result Send(Connection &connection, std::string_view text, size_t *sent = nullptr)
{
    return Send(connection, std::as_bytes(std::span(text)), sent);
}

// Receives what has arrived, up to buffer's size, waiting for at least one byte. CLOSED when the server has closed the
// connection and everything it sent has been received.
[[nodiscard]] Result Receive(Connection &connection, std::span<std::byte> buffer, size_t *received);

// Sends a close_notify and closes the socket (as the destructor does).
void Close(Connection &connection);

// What the handshake agreed on.
struct SessionInfo {
    const char *version;              // "TLSv1.2", "TLSv1.3"
    const char *cipherSuite;          // the IANA name, "TLS1-3-CHACHA20-POLY1305-SHA256"
    uint32_t handshakeMilliseconds;   // from the first handshake message to the end (not the TCP connection)
    bool datesChecked;                // whether the certificate's validity dates were checked
};

[[nodiscard]] SessionInfo GetSessionInfo(const Connection &connection);

// --- HTTPS

struct HttpResponse {
    int status;           // 200, 404, ...
    std::string headers;  // the header lines as the server sent them
    std::string body;     // chunked transfer decoded
};

// A header line a request adds, "Accept: application/vnd.github+json" for example. The text must stay valid for the call.
struct HttpHeader {
    std::string_view name;
    std::string_view value;
};

// What an HTTPS request sends and how it follows redirects. Every request sends Host, "User-Agent: XODK", "Accept: */*"
// and "Connection: close"; a header given here with the name User-Agent or Accept takes that one's place.
struct HttpRequestOptions {
    std::span<const HttpHeader> headers;
    // Redirects (301, 302, 303, 307, 308) followed to an https:// URL or a path on the same server, at most this many
    // (TOO_MANY_REDIRECTS past it); 0 returns the redirect itself.
    uint8_t mostRedirects = 5;
};

// GETs url ("https://host[:port]/path") with HTTP/1.1 and reads the whole response (at most maximumBodyBytes of
// body, else OUT_OF_MEMORY). Redirects are not followed: the status says so.
[[nodiscard]] Result HttpsGet(const char *url, const ClientSettings &settings, HttpResponse *response, size_t maximumBodyBytes = 1u << 20);

// The same, with the request's headers and redirects as options say: response is the last one's.
[[nodiscard]] Result HttpsGet(const char *url, const ClientSettings &settings, const HttpRequestOptions &options, HttpResponse *response,
                              size_t maximumBodyBytes = 1u << 20);

// --- Downloads

// Called as a download's body arrives: the bytes so far and the total the server announced (0 when it did not say).
// Returning false stops the download (STOPPED).
using DownloadProgressFunction = std::function<bool(uint64_t receivedBytes, uint64_t totalBytes)>;

struct DownloadSettings {
    HttpRequestOptions request;
    DownloadProgressFunction reportProgress;  // or empty
    // The SHA-256 the file must have (GitHub's release API gives each asset's as "digest"), or null for no check.
    const crypto::hash::SHA256Digest *expectedSHA256 = nullptr;
};

// GETs url (following redirects as settings.request says) and saves the body as the file at path, streamed: whatever
// its size, it needs little memory. The body goes to a temporary file beside path (safe_save::MakeTemporaryPath), is
// flushed to the disk and renamed over path only when it arrived whole and its SHA-256 (hashed as it streams) is the
// expected one, so path is the old file or the new one, as with <xodk/runtime/files/safe_save.hpp>. status (or null) gets the last response's status: with
// HTTP_ERROR_STATUS, the reason.
[[nodiscard]] Result DownloadFileOverHttps(const char *url, const ClientSettings &settings, const DownloadSettings &download, const char *path,
                                           int *status = nullptr);

// --- Randomness

// Where the generator keeps its seed between runs: a file path, or null for none. Call before the first TLS use; the
// default is xodk_random_seed.bin in the title's save folder (E:\UDATA\<title ID>\).
void SetRandomSeedFile(const char *path);

// count random bytes from the generator TLS uses (seeding it first).
[[nodiscard]] Result GenerateRandom(std::span<std::byte> output);

struct RandomInfo {
    bool seeded;
    bool seedFileRead;               // an earlier run's seed was mixed in
    bool seedFileWritten;            // the next run will have one
    uint32_t seedingMilliseconds;    // how long gathering the jitter took
};

[[nodiscard]] RandomInfo GetRandomInfo();

}  // namespace xodk::network::tls
