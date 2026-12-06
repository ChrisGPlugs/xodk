// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// TLS client connections (<xodk/network/tls.hpp>) on Mbed TLS, over a standard socket: the certificate authorities, the
// configuration each connection gets from its ClientSettings, the handshake with its verification, and the transfers.
// Every wait is a poll() on the socket with the settings' timeout.

#include <xodk/network/tls.hpp>

#include <cerrno>
#include <chrono>
#include <cstring>
#include <new>
#include <ctime>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include "network/tls/mbedtls_platform.h"
#include "network/tls/random.h"
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

namespace xodk::network::tls {

// --- Certificate authorities

// The Mbed TLS chain inside a CertificateAuthorities; the one place that reads or makes it.
struct CertificateAuthoritiesAccess {
    // The chain, made empty the first time.
    static mbedtls_x509_crt *ChainOf(CertificateAuthorities &authorities)
    {
        if (authorities.chain == nullptr) {
            auto *chain = new (std::nothrow) mbedtls_x509_crt;
            if (chain == nullptr)
                return nullptr;
            mbedtls_x509_crt_init(chain);
            authorities.chain = chain;
        }
        return static_cast<mbedtls_x509_crt *>(authorities.chain);
    }

    static const mbedtls_x509_crt *ChainOf(const CertificateAuthorities &authorities)
    {
        return static_cast<const mbedtls_x509_crt *>(authorities.chain);
    }

    static void Free(CertificateAuthorities &authorities)
    {
        if (authorities.chain == nullptr)
            return;
        auto *chain = static_cast<mbedtls_x509_crt *>(authorities.chain);
        mbedtls_x509_crt_free(chain);
        delete chain;
        authorities.chain = nullptr;
    }

    static void *Take(CertificateAuthorities &authorities)
    {
        void *chain = authorities.chain;
        authorities.chain = nullptr;
        return chain;
    }

    static void Give(CertificateAuthorities &authorities, void *chain)
    {
        Free(authorities);
        authorities.chain = chain;
    }
};

CertificateAuthorities::~CertificateAuthorities()
{
    CertificateAuthoritiesAccess::Free(*this);
}

CertificateAuthorities::CertificateAuthorities(CertificateAuthorities &&other) noexcept : chain(CertificateAuthoritiesAccess::Take(other)) {}

CertificateAuthorities &CertificateAuthorities::operator=(CertificateAuthorities &&other) noexcept
{
    if (this != &other)
        CertificateAuthoritiesAccess::Give(*this, CertificateAuthoritiesAccess::Take(other));
    return *this;
}

namespace {

// How many certificates the chain holds.
size_t CountCertificates(const mbedtls_x509_crt *chain)
{
    size_t count = 0;
    for (; chain != nullptr && chain->raw.p != nullptr; chain = chain->next)
        count++;
    return count;
}

// The result of adding certificates: mbedtls_x509_crt_parse returns how many it could not read (or an error).
Result ResultOfParse(int parsed, size_t before, size_t after, size_t *count)
{
    if (count != nullptr)
        *count = after - before;
    if (after > before)
        return Result::SUCCESS;
    if (parsed == MBEDTLS_ERR_X509_ALLOC_FAILED)
        return Result::OUT_OF_MEMORY;
    if (parsed == MBEDTLS_ERR_X509_FILE_IO_ERROR || parsed == MBEDTLS_ERR_PK_FILE_IO_ERROR)
        return Result::FILE_UNREADABLE;
    return Result::BAD_CERTIFICATE_DATA;
}

}  // namespace

Result LoadCertificateAuthorities(CertificateAuthorities &authorities, const char *path, size_t *count)
{
    if (count != nullptr)
        *count = 0;
    if (path == nullptr)
        return Result::INVALID_ARGUMENT;
    if (!StartMbedTls())
        return Result::NO_RANDOMNESS;
    mbedtls_x509_crt *chain = CertificateAuthoritiesAccess::ChainOf(authorities);
    if (chain == nullptr)
        return Result::OUT_OF_MEMORY;
    size_t before = CountCertificates(chain);
    int parsed = mbedtls_x509_crt_parse_file(chain, path);
    return ResultOfParse(parsed, before, CountCertificates(chain), count);
}

Result AddCertificateAuthorities(CertificateAuthorities &authorities, std::span<const std::byte> data, size_t *count)
{
    if (count != nullptr)
        *count = 0;
    if (data.empty())
        return Result::INVALID_ARGUMENT;
    if (!StartMbedTls())
        return Result::NO_RANDOMNESS;
    mbedtls_x509_crt *chain = CertificateAuthoritiesAccess::ChainOf(authorities);
    if (chain == nullptr)
        return Result::OUT_OF_MEMORY;
    size_t before = CountCertificates(chain);
    const auto *bytes = reinterpret_cast<const unsigned char *>(data.data());
    int parsed = 0;
    // PEM text must end in a zero, which Mbed TLS counts in its length; a copy gets one when the caller's has none.
    bool pem = data.size() > 10 && std::memcmp(bytes, "-----BEGIN", 10) == 0;
    if (pem && bytes[data.size() - 1] != 0) {
        auto *text = new (std::nothrow) unsigned char[data.size() + 1];
        if (text == nullptr)
            return Result::OUT_OF_MEMORY;
        std::memcpy(text, bytes, data.size());
        text[data.size()] = 0;
        parsed = mbedtls_x509_crt_parse(chain, text, data.size() + 1);
        delete[] text;
    } else {
        parsed = mbedtls_x509_crt_parse(chain, bytes, data.size());
    }
    return ResultOfParse(parsed, before, CountCertificates(chain), count);
}

// --- Connections

struct ConnectionState {
    int socket = -1;
    int timeoutMilliseconds = 0;
    bool datesChecked = false;
    uint32_t handshakeMilliseconds = 0;
    mbedtls_ssl_config config;
    mbedtls_ssl_context ssl;
    // What the configuration points to, which must live as long as it does.
    uint16_t groups[4];
    int cipherSuites[10];
};

// The State inside a Connection; the one place that reads or changes it.
struct ConnectionAccess {
    static ConnectionState *StateOf(const Connection &connection)
    {
        return connection.state;
    }

    static void Replace(Connection &connection, ConnectionState *state)
    {
        if (connection.state != nullptr) {
            ConnectionState *old = connection.state;
            mbedtls_ssl_close_notify(&old->ssl);
            mbedtls_ssl_free(&old->ssl);
            mbedtls_ssl_config_free(&old->config);
            if (old->socket >= 0)
                close(old->socket);
            delete old;
        }
        connection.state = state;
    }

    static ConnectionState *Take(Connection &connection)
    {
        ConnectionState *state = connection.state;
        connection.state = nullptr;
        return state;
    }
};

Connection::~Connection()
{
    ConnectionAccess::Replace(*this, nullptr);
}

Connection::Connection(Connection &&other) noexcept : state(ConnectionAccess::Take(other)) {}

Connection &Connection::operator=(Connection &&other) noexcept
{
    if (this != &other)
        ConnectionAccess::Replace(*this, ConnectionAccess::Take(other));
    return *this;
}

void Close(Connection &connection)
{
    ConnectionAccess::Replace(connection, nullptr);
}

namespace {

// --- The socket under Mbed TLS

// Waits until socket can be read (events POLLIN) or written (POLLOUT); 0, or MBEDTLS_ERR_SSL_TIMEOUT.
int WaitForSocket(int socket, short events, int timeout)
{
    pollfd waited{socket, events, 0};
    int ready = poll(&waited, 1, timeout <= 0 ? -1 : timeout);
    if (ready < 0)
        return events == POLLIN ? MBEDTLS_ERR_NET_RECV_FAILED : MBEDTLS_ERR_NET_SEND_FAILED;
    return ready == 0 ? MBEDTLS_ERR_SSL_TIMEOUT : 0;
}

int SendToSocket(void *context, const unsigned char *data, size_t length)
{
    auto *state = static_cast<ConnectionState *>(context);
    if (int waited = WaitForSocket(state->socket, POLLOUT, state->timeoutMilliseconds); waited != 0)
        return waited;
    ssize_t sent = send(state->socket, data, length, 0);
    if (sent >= 0)
        return static_cast<int>(sent);
    if (errno == EWOULDBLOCK || errno == EINTR)
        return MBEDTLS_ERR_SSL_WANT_WRITE;
    return errno == ECONNRESET || errno == EPIPE ? MBEDTLS_ERR_NET_CONN_RESET : MBEDTLS_ERR_NET_SEND_FAILED;
}

int ReceiveFromSocket(void *context, unsigned char *buffer, size_t length, uint32_t timeout)
{
    auto *state = static_cast<ConnectionState *>(context);
    if (int waited = WaitForSocket(state->socket, POLLIN, static_cast<int>(timeout)); waited != 0)
        return waited;
    ssize_t received = recv(state->socket, buffer, length, 0);
    if (received >= 0)
        return static_cast<int>(received);
    if (errno == EWOULDBLOCK || errno == EINTR)
        return MBEDTLS_ERR_SSL_WANT_READ;
    return errno == ECONNRESET ? MBEDTLS_ERR_NET_CONN_RESET : MBEDTLS_ERR_NET_RECV_FAILED;
}

// --- Verification

// Whether the certificate's dates are checked under policy, by the console's clock.
bool ChecksDates(ValidityDates policy)
{
    if (policy == ValidityDates::ALWAYS_CHECK)
        return true;
    if (policy == ValidityDates::NEVER_CHECK)
        return false;
    return static_cast<int64_t>(std::time(nullptr)) > CLOCK_PLAUSIBLE_AFTER;
}

// Mbed TLS's verification callback: takes the date errors off when the dates are not checked.
int VerifyCertificate(void *context, mbedtls_x509_crt *, int, uint32_t *flags)
{
    auto *state = static_cast<ConnectionState *>(context);
    if (!state->datesChecked)
        *flags &= ~static_cast<uint32_t>(MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE);
    return 0;
}

// The result for Mbed TLS's error after a failed handshake or transfer.
Result ResultOfError(int error, const mbedtls_ssl_context *ssl)
{
    switch (error) {
    case MBEDTLS_ERR_X509_CERT_VERIFY_FAILED: {
        uint32_t flags = mbedtls_ssl_get_verify_result(ssl);
        if ((flags & MBEDTLS_X509_BADCERT_NOT_TRUSTED) != 0)
            return Result::CERTIFICATE_UNTRUSTED;
        if ((flags & MBEDTLS_X509_BADCERT_CN_MISMATCH) != 0)
            return Result::CERTIFICATE_NAME_MISMATCH;
        if ((flags & (MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE)) != 0)
            return Result::CERTIFICATE_EXPIRED;
        return Result::CERTIFICATE_UNTRUSTED;
    }
    case MBEDTLS_ERR_SSL_TIMEOUT:
        return Result::TIMED_OUT;
    case MBEDTLS_ERR_SSL_ALLOC_FAILED:
    case MBEDTLS_ERR_X509_ALLOC_FAILED:
        return Result::OUT_OF_MEMORY;
    case MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY:
    case MBEDTLS_ERR_SSL_CONN_EOF:
    case MBEDTLS_ERR_NET_CONN_RESET:
    case MBEDTLS_ERR_NET_RECV_FAILED:
    case MBEDTLS_ERR_NET_SEND_FAILED:
        return Result::CLOSED;
    case MBEDTLS_ERR_SSL_FATAL_ALERT_MESSAGE:
    case MBEDTLS_ERR_SSL_HANDSHAKE_FAILURE:
    case MBEDTLS_ERR_SSL_BAD_PROTOCOL_VERSION:
        return Result::HANDSHAKE_FAILED;
    case MBEDTLS_ERR_SSL_BAD_INPUT_DATA:
        return Result::INVALID_ARGUMENT;
    default:
        return Result::PROTOCOL_ERROR;
    }
}

// --- The configuration

void ChooseGroups(KeyExchange keyExchange, uint16_t *groups)
{
    size_t count = 0;
    if (keyExchange == KeyExchange::ANY || keyExchange == KeyExchange::X25519)
        groups[count++] = MBEDTLS_SSL_IANA_TLS_GROUP_X25519;
    if (keyExchange == KeyExchange::ANY || keyExchange == KeyExchange::P256)
        groups[count++] = MBEDTLS_SSL_IANA_TLS_GROUP_SECP256R1;
    if (keyExchange == KeyExchange::ANY || keyExchange == KeyExchange::P384)
        groups[count++] = MBEDTLS_SSL_IANA_TLS_GROUP_SECP384R1;
    groups[count] = MBEDTLS_SSL_IANA_TLS_GROUP_NONE;
}

// TLS 1.3's suites, then TLS 1.2's with forward secrecy, ChaCha20-Poly1305 or AES-GCM first.
void ChooseCipherSuites(CipherPreference preference, int *suites)
{
    bool chacha = preference == CipherPreference::CHACHA20_POLY1305;
    const int list[] = {
        chacha ? MBEDTLS_TLS1_3_CHACHA20_POLY1305_SHA256 : MBEDTLS_TLS1_3_AES_128_GCM_SHA256,
        chacha ? MBEDTLS_TLS1_3_AES_128_GCM_SHA256 : MBEDTLS_TLS1_3_CHACHA20_POLY1305_SHA256,
        MBEDTLS_TLS1_3_AES_256_GCM_SHA384,
        chacha ? MBEDTLS_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256 : MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,
        chacha ? MBEDTLS_TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256 : MBEDTLS_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,
        chacha ? MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256 : MBEDTLS_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256,
        chacha ? MBEDTLS_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256 : MBEDTLS_TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256,
        MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384,
        MBEDTLS_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384,
        0,
    };
    static_assert(sizeof(list) == sizeof(ConnectionState::cipherSuites));
    std::memcpy(suites, list, sizeof(list));
}

mbedtls_ssl_protocol_version VersionOf(Version version)
{
    return version == Version::TLS_1_3 ? MBEDTLS_SSL_VERSION_TLS1_3 : MBEDTLS_SSL_VERSION_TLS1_2;
}

int TimeoutOf(const ClientSettings &settings)
{
    auto milliseconds = settings.timeout.count();
    return milliseconds <= 0 ? 0 : milliseconds > INT32_MAX ? INT32_MAX : static_cast<int>(milliseconds);
}

// Sets up state's configuration and context for hostName; 0 or an Mbed TLS error.
int Configure(ConnectionState *state, const char *hostName, const ClientSettings &settings)
{
    mbedtls_ssl_config *config = &state->config;
    int result = mbedtls_ssl_config_defaults(config, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    if (result != 0)
        return result;
    mbedtls_ssl_conf_rng(config, GenerateRandomBytes, nullptr);
    mbedtls_ssl_conf_min_tls_version(config, VersionOf(settings.minimumVersion));
    mbedtls_ssl_conf_max_tls_version(config, VersionOf(settings.maximumVersion));
    ChooseGroups(settings.keyExchange, state->groups);
    mbedtls_ssl_conf_groups(config, state->groups);
    ChooseCipherSuites(settings.cipher, state->cipherSuites);
    mbedtls_ssl_conf_ciphersuites(config, state->cipherSuites);
    mbedtls_ssl_conf_read_timeout(config, static_cast<uint32_t>(state->timeoutMilliseconds));
    if (settings.verification == Verification::VERIFY) {
        mbedtls_ssl_conf_authmode(config, MBEDTLS_SSL_VERIFY_REQUIRED);
        // Mbed TLS takes the chain as not const; it only reads it.
        auto *chain = const_cast<mbedtls_x509_crt *>(CertificateAuthoritiesAccess::ChainOf(*settings.authorities));
        mbedtls_ssl_conf_ca_chain(config, chain, nullptr);
        state->datesChecked = ChecksDates(settings.validityDates);
        mbedtls_ssl_conf_verify(config, VerifyCertificate, state);
    } else {
        mbedtls_ssl_conf_authmode(config, MBEDTLS_SSL_VERIFY_NONE);
    }
    result = mbedtls_ssl_setup(&state->ssl, config);
    if (result != 0)
        return result;
    result = mbedtls_ssl_set_hostname(&state->ssl, hostName);
    if (result != 0)
        return result;
    mbedtls_ssl_set_bio(&state->ssl, state, SendToSocket, nullptr, ReceiveFromSocket);
    return 0;
}

// Connects socket to address within timeout milliseconds (0: as long as it takes).
Result ConnectSocket(int socket, const sockaddr_in &address, int timeout)
{
    if (fcntl(socket, F_SETFL, O_NONBLOCK) != 0)
        return Result::FAILED;
    if (connect(socket, reinterpret_cast<const sockaddr *>(&address), sizeof(address)) != 0) {
        if (errno != EINPROGRESS && errno != EWOULDBLOCK)
            return Result::CONNECTION_FAILED;
        pollfd waited{socket, POLLOUT, 0};
        int ready = poll(&waited, 1, timeout <= 0 ? -1 : timeout);
        if (ready == 0)
            return Result::TIMED_OUT;
        int error = 0;
        socklen_t length = sizeof(error);
        if (ready < 0 || getsockopt(socket, SOL_SOCKET, SO_ERROR, &error, &length) != 0 || error != 0)
            return Result::CONNECTION_FAILED;
    }
    return fcntl(socket, F_SETFL, 0) == 0 ? Result::SUCCESS : Result::FAILED;
}

}  // namespace

Result Secure(Connection &connection, int socket, const char *hostName, const ClientSettings &settings)
{
    Close(connection);
    if (socket < 0 || hostName == nullptr) {
        if (socket >= 0)
            close(socket);
        return Result::INVALID_ARGUMENT;
    }
    if (settings.verification == Verification::VERIFY &&
        (settings.authorities == nullptr || CertificateAuthoritiesAccess::ChainOf(*settings.authorities) == nullptr)) {
        close(socket);
        return Result::NO_AUTHORITIES;
    }
    if (!StartMbedTls()) {
        close(socket);
        return Result::NO_RANDOMNESS;
    }
    auto *state = new (std::nothrow) ConnectionState;
    if (state == nullptr) {
        close(socket);
        return Result::OUT_OF_MEMORY;
    }
    state->socket = socket;
    state->timeoutMilliseconds = TimeoutOf(settings);
    mbedtls_ssl_config_init(&state->config);
    mbedtls_ssl_init(&state->ssl);
    // From here the connection owns the socket and frees the state on every path.
    ConnectionAccess::Replace(connection, state);
    int result = Configure(state, hostName, settings);
    if (result != 0) {
        Close(connection);
        return result == MBEDTLS_ERR_SSL_ALLOC_FAILED ? Result::OUT_OF_MEMORY : Result::FAILED;
    }
    auto started = std::chrono::steady_clock::now();
    do {
        result = mbedtls_ssl_handshake(&state->ssl);
    } while (result == MBEDTLS_ERR_SSL_WANT_READ || result == MBEDTLS_ERR_SSL_WANT_WRITE);
    state->handshakeMilliseconds = static_cast<uint32_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count());
    if (result != 0) {
        Result failed = ResultOfError(result, &state->ssl);
        Close(connection);
        return failed == Result::CLOSED ? Result::HANDSHAKE_FAILED : failed;
    }
    return Result::SUCCESS;
}

Result Connect(Connection &connection, const char *hostName, uint16_t port, const ClientSettings &settings)
{
    Close(connection);
    if (hostName == nullptr)
        return Result::INVALID_ARGUMENT;
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo *found = nullptr;
    int lookedUp = getaddrinfo(hostName, nullptr, &hints, &found);
    if (lookedUp == EAI_AGAIN)
        return Result::NETWORK_DOWN;
    if (lookedUp == EAI_MEMORY)
        return Result::OUT_OF_MEMORY;
    if (lookedUp != 0 || found == nullptr)
        return Result::UNKNOWN_HOST;
    sockaddr_in address;
    std::memcpy(&address, found->ai_addr, sizeof(address));
    freeaddrinfo(found);
    address.sin_port = htons(port);

    int socketDescriptor = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (socketDescriptor < 0)
        return errno == ENETDOWN ? Result::NETWORK_DOWN : errno == EMFILE || errno == ENOMEM ? Result::OUT_OF_MEMORY : Result::FAILED;
    Result connected = ConnectSocket(socketDescriptor, address, TimeoutOf(settings));
    if (connected != Result::SUCCESS) {
        close(socketDescriptor);
        return connected;
    }
    return Secure(connection, socketDescriptor, hostName, settings);
}

// --- Transfers

Result Send(Connection &connection, std::span<const std::byte> data, size_t *sent)
{
    if (sent != nullptr)
        *sent = 0;
    ConnectionState *state = ConnectionAccess::StateOf(connection);
    if (state == nullptr)
        return Result::CLOSED;
    size_t done = 0;
    while (done < data.size()) {
        int written = mbedtls_ssl_write(&state->ssl, reinterpret_cast<const unsigned char *>(data.data()) + done, data.size() - done);
        if (written == MBEDTLS_ERR_SSL_WANT_READ || written == MBEDTLS_ERR_SSL_WANT_WRITE)
            continue;
        if (written < 0)
            return ResultOfError(written, &state->ssl);
        done += static_cast<size_t>(written);
        if (sent != nullptr)
            *sent = done;
    }
    return Result::SUCCESS;
}

Result Receive(Connection &connection, std::span<std::byte> buffer, size_t *received)
{
    *received = 0;
    ConnectionState *state = ConnectionAccess::StateOf(connection);
    if (state == nullptr)
        return Result::CLOSED;
    for (;;) {
        int read = mbedtls_ssl_read(&state->ssl, reinterpret_cast<unsigned char *>(buffer.data()), buffer.size());
        // A TLS 1.3 server's session ticket, or a record that held no data: read on.
        if (read == MBEDTLS_ERR_SSL_WANT_READ || read == MBEDTLS_ERR_SSL_WANT_WRITE || read == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET)
            continue;
        if (read == 0)
            return Result::CLOSED;
        if (read < 0)
            return ResultOfError(read, &state->ssl);
        *received = static_cast<size_t>(read);
        return Result::SUCCESS;
    }
}

SessionInfo GetSessionInfo(const Connection &connection)
{
    const ConnectionState *state = ConnectionAccess::StateOf(connection);
    if (state == nullptr)
        return SessionInfo{"none", "none", 0, false};
    return SessionInfo{mbedtls_ssl_get_version(&state->ssl), mbedtls_ssl_get_ciphersuite(&state->ssl), state->handshakeMilliseconds,
                       state->datesChecked};
}

// --- Results

const char *DescribeResult(Result result)
{
    switch (result) {
    case Result::SUCCESS:
        return "success";
    case Result::TIMED_OUT:
        return "timed out";
    case Result::CLOSED:
        return "the connection is closed";
    case Result::NETWORK_DOWN:
        return "the network did not start";
    case Result::UNKNOWN_HOST:
        return "the name has no address";
    case Result::CONNECTION_FAILED:
        return "the connection could not be made";
    case Result::CERTIFICATE_UNTRUSTED:
        return "the server's certificate is not trusted";
    case Result::CERTIFICATE_NAME_MISMATCH:
        return "the server's certificate is for another name";
    case Result::CERTIFICATE_EXPIRED:
        return "the server's certificate has expired or is not valid yet";
    case Result::NO_AUTHORITIES:
        return "no certificate authorities to verify against";
    case Result::FILE_UNREADABLE:
        return "the certificate file could not be read";
    case Result::BAD_CERTIFICATE_DATA:
        return "no certificate could be read";
    case Result::HANDSHAKE_FAILED:
        return "the TLS handshake failed";
    case Result::NO_RANDOMNESS:
        return "the random generator could not be seeded";
    case Result::OUT_OF_MEMORY:
        return "out of memory";
    case Result::INVALID_ARGUMENT:
        return "invalid argument";
    case Result::PROTOCOL_ERROR:
        return "the server broke the protocol";
    case Result::FAILED:
        return "the TLS call failed";
    case Result::TOO_MANY_REDIRECTS:
        return "too many redirects";
    case Result::REDIRECT_NOT_HTTPS:
        return "redirected to a URL that is not HTTPS";
    case Result::HTTP_ERROR_STATUS:
        return "the server answered with an error status";
    case Result::WRITE_FAILED:
        return "the file could not be written";
    case Result::CHECKSUM_MISMATCH:
        return "the download's SHA-256 is not the expected one";
    case Result::STOPPED:
        return "the download was stopped";
    }
    return "unknown result";
}

}  // namespace xodk::network::tls
