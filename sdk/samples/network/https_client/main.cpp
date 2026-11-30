// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// HTTPS Client: fetches a page over HTTPS with xodk::network::tls and shows how it went: the TLS version and cipher the
// server agreed to, the handshake's time, the HTTP status and the start of the page. The server's certificate is
// verified against Mozilla's certificate authorities, which the SDK puts on the disc (XODK_CA_BUNDLE = yes in the
// Makefile). The network starts by itself on first use, with the console's settings.

#include <chrono>
#include <initializer_list>
#include <string>
#include <string_view>
#include <xodk.hpp>

using namespace xodk;
using debug::screen::Print;
namespace tls = network::tls;

namespace {

// The page to fetch, and how many characters of it to show.
constexpr const char *PAGE = "https://example.com/";
constexpr size_t SHOWN_CHARACTERS = 900;

constexpr uint32_t GREEN = 0x60FF60;
constexpr uint32_t RED = 0xFF6060;
constexpr uint32_t WHITE = 0xFFFFFF;
constexpr uint32_t GREY = 0xA0A0A0;

// The page's text without its markup (and without its style sheets and scripts), blank runs made single, for a quick
// look on the screen.
std::string TextOf(std::string_view html)
{
    std::string text;
    size_t position = 0;
    while (position < html.size()) {
        char character = html[position];
        if (character == '<') {
            size_t tagEnd = html.find('>', position);
            if (tagEnd == std::string_view::npos)
                break;
            std::string_view tag = html.substr(position + 1, tagEnd - position - 1);
            position = tagEnd + 1;
            // What a style or script element holds is not text.
            for (std::string_view hidden : {"style", "script"}) {
                if (tag.starts_with(hidden)) {
                    size_t closing = html.find(std::string("</") + std::string(hidden), position);
                    position = closing == std::string_view::npos ? html.size() : closing;
                }
            }
            if (!text.empty() && text.back() != ' ')
                text.push_back(' ');
            continue;
        }
        position++;
        bool blank = character == ' ' || character == '\n' || character == '\r' || character == '\t';
        if (blank && (text.empty() || text.back() == ' '))
            continue;
        text.push_back(blank ? ' ' : character);
    }
    return text;
}

}  // namespace

int main()
{
    if (!graphics::video::SetMode(640, 480, 32, graphics::video::DEFAULT_REFRESH_HZ))
        return 1;
    debug::screen::SetTextColor(WHITE);
    Print("HTTPS client\n\n");

    tls::CertificateAuthorities authorities;
    size_t count = 0;
    tls::Result loaded = tls::LoadCertificateAuthorities(authorities, tls::DISC_CA_BUNDLE_PATH, &count);
    if (loaded != tls::Result::SUCCESS) {
        debug::screen::SetTextColor(RED);
        Print("Certificate authorities: %s\n", tls::DescribeResult(loaded));
        return 1;
    }
    Print("Trusting %u certificate authorities (Mozilla's)\n", static_cast<unsigned>(count));
    Print("Fetching %s ...\n\n", PAGE);

    // One connection by hand to show what the handshake agreed on; HttpsGet below makes its own.
    tls::ClientSettings settings;
    settings.authorities = &authorities;
    tls::Connection connection;
    tls::Result connected = tls::Connect(connection, "example.com", 443, settings);
    if (connected == tls::Result::SUCCESS) {
        tls::SessionInfo session = tls::GetSessionInfo(connection);
        Print("Connected: %s, %s\n", session.version, session.cipherSuite);
        Print("Handshake: %u ms%s\n", static_cast<unsigned>(session.handshakeMilliseconds),
              session.datesChecked ? "" : " (the console's clock looks unset: certificate dates not checked)");
        tls::Close(connection);
    }

    auto started = std::chrono::steady_clock::now();
    tls::HttpResponse response;
    tls::Result fetched = tls::HttpsGet(PAGE, settings, &response);
    auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
    if (fetched != tls::Result::SUCCESS) {
        debug::screen::SetTextColor(RED);
        Print("\nFailed: %s\n", tls::DescribeResult(fetched));
        if (!network::IsStarted())
            Print("The network did not start: is a cable in?\n");
        while (true)
            graphics::video::WaitForVerticalBlank();
    }
    debug::screen::SetTextColor(GREEN);
    Print("HTTP %d, %u bytes in %lld ms\n\n", response.status, static_cast<unsigned>(response.body.size()), static_cast<long long>(milliseconds));
    debug::screen::SetTextColor(GREY);
    std::string text = TextOf(response.body);
    Print("%s\n", text.substr(0, SHOWN_CHARACTERS).c_str());
    while (true)
        graphics::video::WaitForVerticalBlank();
}
