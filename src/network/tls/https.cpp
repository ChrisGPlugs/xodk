// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// HTTPS GET (<xodk/network/tls.hpp>): one HTTP/1.1 request (RFC 9112) with "Connection: close" over a TLS connection,
// the response read to its end, the body taken by Content-Length, by chunks or to the close.

#include <xodk/network/tls.hpp>

#include <charconv>
#include <cstring>
#include <string>
#include <string_view>
#include <strings.h>

namespace xodk::network::tls {

namespace {

constexpr uint16_t HTTPS_PORT = 443;
// The most the header lines may take.
constexpr size_t MOST_HEADER_BYTES = 64 * 1024;

struct Url {
    std::string host;
    uint16_t port;
    std::string path;
};

// "https://host[:port][/path]"; false for anything else.
bool ParseUrl(std::string_view url, Url *parsed)
{
    constexpr std::string_view SCHEME = "https://";
    if (!url.starts_with(SCHEME))
        return false;
    url.remove_prefix(SCHEME.size());
    size_t pathStart = url.find('/');
    std::string_view authority = url.substr(0, pathStart);
    parsed->path = pathStart == std::string_view::npos ? "/" : std::string(url.substr(pathStart));
    parsed->port = HTTPS_PORT;
    size_t colon = authority.rfind(':');
    if (colon != std::string_view::npos) {
        std::string_view port = authority.substr(colon + 1);
        unsigned int number = 0;
        std::from_chars_result read = std::from_chars(port.data(), port.data() + port.size(), number);
        if (read.ec != std::errc() || read.ptr != port.data() + port.size() || number == 0 || number > 0xFFFF)
            return false;
        parsed->port = static_cast<uint16_t>(number);
        authority = authority.substr(0, colon);
    }
    if (authority.empty())
        return false;
    parsed->host = std::string(authority);
    return true;
}

// The value of header name in headers (case does not matter), or empty.
std::string_view HeaderValue(std::string_view headers, std::string_view name)
{
    size_t start = 0;
    while (start < headers.size()) {
        size_t end = headers.find("\r\n", start);
        std::string_view line = headers.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
        if (line.size() > name.size() && line[name.size()] == ':' && strncasecmp(line.data(), name.data(), name.size()) == 0) {
            std::string_view value = line.substr(name.size() + 1);
            while (!value.empty() && (value.front() == ' ' || value.front() == '\t'))
                value.remove_prefix(1);
            return value;
        }
        if (end == std::string_view::npos)
            break;
        start = end + 2;
    }
    return {};
}

// Decodes a chunked body (RFC 9112 section 7.1) in place; false when it is broken.
bool DecodeChunks(std::string *body)
{
    std::string decoded;
    size_t position = 0;
    for (;;) {
        size_t lineEnd = body->find("\r\n", position);
        if (lineEnd == std::string::npos)
            return false;
        size_t size = 0;
        std::from_chars_result read = std::from_chars(body->data() + position, body->data() + lineEnd, size, 16);
        if (read.ec != std::errc())
            return false;
        position = lineEnd + 2;
        if (size == 0)
            break;
        if (position + size > body->size())
            return false;
        decoded.append(*body, position, size);
        position += size + 2;
    }
    *body = std::move(decoded);
    return true;
}

}  // namespace

Result HttpsGet(const char *url, const ClientSettings &settings, HttpResponse *response, size_t maximumBodyBytes)
{
    if (url == nullptr || response == nullptr)
        return Result::INVALID_ARGUMENT;
    *response = HttpResponse{};
    Url parsed;
    if (!ParseUrl(url, &parsed))
        return Result::INVALID_ARGUMENT;
    Connection connection;
    Result result = Connect(connection, parsed.host.c_str(), parsed.port, settings);
    if (result != Result::SUCCESS)
        return result;
    std::string hostHeader = parsed.port == HTTPS_PORT ? parsed.host : parsed.host + ":" + std::to_string(parsed.port);
    std::string request = "GET " + parsed.path + " HTTP/1.1\r\nHost: " + hostHeader +
                          "\r\nUser-Agent: XODK\r\nAccept: */*\r\nConnection: close\r\n\r\n";
    result = Send(connection, request);
    if (result != Result::SUCCESS)
        return result;

    std::string received;
    std::byte buffer[4096];
    for (;;) {
        size_t count = 0;
        result = Receive(connection, buffer, &count);
        if (result == Result::CLOSED)
            break;
        if (result != Result::SUCCESS)
            return result;
        if (received.size() + count > maximumBodyBytes + MOST_HEADER_BYTES)
            return Result::OUT_OF_MEMORY;
        received.append(reinterpret_cast<const char *>(buffer), count);
    }

    size_t headerEnd = received.find("\r\n\r\n");
    if (headerEnd == std::string::npos || !received.starts_with("HTTP/1."))
        return Result::PROTOCOL_ERROR;
    size_t statusStart = received.find(' ');
    if (statusStart == std::string::npos || statusStart > headerEnd)
        return Result::PROTOCOL_ERROR;
    std::from_chars(received.data() + statusStart + 1, received.data() + headerEnd, response->status);
    size_t firstHeader = received.find("\r\n") + 2;
    response->headers = received.substr(firstHeader, headerEnd > firstHeader ? headerEnd - firstHeader : 0);
    response->body = received.substr(headerEnd + 4);
    if (HeaderValue(response->headers, "Transfer-Encoding").find("chunked") != std::string_view::npos) {
        if (!DecodeChunks(&response->body))
            return Result::PROTOCOL_ERROR;
    } else if (std::string_view length = HeaderValue(response->headers, "Content-Length"); !length.empty()) {
        size_t expected = 0;
        std::from_chars(length.data(), length.data() + length.size(), expected);
        if (response->body.size() < expected)
            return Result::PROTOCOL_ERROR;
        response->body.resize(expected);
    }
    if (response->body.size() > maximumBodyBytes)
        return Result::OUT_OF_MEMORY;
    return Result::SUCCESS;
}

}  // namespace xodk::network::tls
