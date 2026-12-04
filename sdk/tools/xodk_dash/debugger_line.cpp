// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The debugger's line under the logo and its transports (debugger_line.hpp).

#include "debugger_line.hpp"

#include "extensions.hpp"

#include <cctype>

namespace dash::debugger_line {

namespace {

std::string Trim(const std::string &text)
{
    size_t begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos)
        return "";
    size_t end = text.find_last_not_of(" \t\r\n");
    return text.substr(begin, end - begin + 1);
}

// "ADDRESS:PORT" as the line shows it: the port only when it is not gdb's usual one.
std::string FormatAddress(const std::string &addressAndPort)
{
    size_t colon = addressAndPort.rfind(':');
    if (colon == std::string::npos)
        return addressAndPort;
    std::string port = addressAndPort.substr(colon + 1);
    return port == std::to_string(DEFAULT_PORT) ? addressAndPort.substr(0, colon) : addressAndPort;
}

}  // namespace

std::string FirstAddress(const std::string &value)
{
    std::string trimmed = Trim(value);
    return trimmed.substr(0, trimmed.find_first_of("/ \t"));
}

std::string Describe(const Facts &facts)
{
    if (!facts.loaded)
        return "DEBUGGER: DISABLED";
    std::string status = Trim(facts.statusText);
    if (facts.cableOut)
        return (facts.ownBits & extensions::GDB_SERIAL) != 0 || status == "serial" ? "DEBUGGER: SERIAL" : "DEBUGGER: NO CABLE";
    if (status == "serial")
        return "DEBUGGER: SERIAL";
    if (!status.empty()) {
        size_t space = status.find(' ');
        if (space == std::string::npos)
            return "DEBUGGER: " + status;
        return "DEBUGGER: " + status.substr(0, space) + " / " + FormatAddress(Trim(status.substr(space + 1)));
    }
    // A kernel without status lines: the name, and the fixed address when one is set.
    std::string line = "DEBUGGER: " + facts.name + ".local";
    std::string fixed = FirstAddress(facts.staticAddress);
    return fixed.empty() ? line : line + " / " + fixed;
}

Transports DescribeTransports(const Facts &facts)
{
    Transports transports;
    std::string status = Trim(facts.statusText);
    uint32_t bits = facts.ownBits;
    bool network = (bits & extensions::GDB_NETWORK) != 0 || (bits == 0 && status != "serial");
    transports.serial = (bits & extensions::GDB_SERIAL) != 0 || status == "serial";
    size_t space = status.find(' ');
    if (facts.cableOut)
        transports.address.clear();
    else if (space != std::string::npos)
        transports.address = FormatAddress(Trim(status.substr(space + 1)));
    else if (status.empty() && network)
        transports.address = FirstAddress(facts.staticAddress);
    transports.serialHost = (bits & extensions::GDB_SERIAL_HOST) != 0;
    transports.attached = (bits & extensions::GDB_ATTACHED) != 0;
    if (!transports.attached)
        return transports;
    if ((bits & extensions::GDB_ON_SERIAL) != 0 || ((bits & extensions::GDB_ON_NETWORK) == 0 && transports.serial && !network))
        transports.attachedOver = "SERIAL";
    else if ((bits & extensions::GDB_ON_NETWORK) != 0 || (network && !transports.serial))
        transports.attachedOver = "LAN";
    transports.serialHost = transports.serialHost || transports.attachedOver == "SERIAL";
    return transports;
}

std::string ReadOxosVersion(const char *text)
{
    constexpr size_t MOST_CHARACTERS = 32;
    if (text == nullptr || std::isalnum(static_cast<unsigned char>(text[0])) == 0)
        return "";
    for (size_t index = 0; index < MOST_CHARACTERS; index++) {
        const unsigned char character = static_cast<unsigned char>(text[index]);
        if (character == '\0')
            return std::string(text, index);
        if (std::isalnum(character) == 0 && character != '.' && character != '-' && character != '+')
            return "";
    }
    return "";
}

}  // namespace dash::debugger_line
