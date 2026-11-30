// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Addresses as text and back (<arpa/inet.h>, POSIX.1-2024): inet_addr and inet_aton with the shortened forms the BSDs
// take, inet_ntoa, and inet_pton and inet_ntop for IPv4 and IPv6 text (RFC 4291 section 2.2 to read, RFC 5952 to
// write). No network is needed.

#include <arpa/inet.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <netinet/in.h>

const struct in6_addr in6addr_any = IN6ADDR_ANY_INIT;
const struct in6_addr in6addr_loopback = IN6ADDR_LOOPBACK_INIT;

namespace {

// --- IPv4

// One part of a shortened address: decimal, 0x hexadecimal or 0 octal. False when text does not start with one.
bool ReadNumber(const char **text, uint32_t *value)
{
    const char *position = *text;
    uint32_t base = 10;
    if (position[0] == '0' && (position[1] == 'x' || position[1] == 'X')) {
        base = 16;
        position += 2;
    } else if (position[0] == '0' && position[1] >= '0' && position[1] <= '9') {
        base = 8;
        position++;
    }
    uint64_t number = 0;
    const char *digits = position;
    for (;; position++) {
        char letter = *position;
        uint32_t digit;
        if (letter >= '0' && letter <= '9')
            digit = static_cast<uint32_t>(letter - '0');
        else if (base == 16 && letter >= 'a' && letter <= 'f')
            digit = static_cast<uint32_t>(letter - 'a' + 10);
        else if (base == 16 && letter >= 'A' && letter <= 'F')
            digit = static_cast<uint32_t>(letter - 'A' + 10);
        else
            break;
        if (digit >= base)
            return false;
        number = number * base + digit;
        if (number > 0xFFFFFFFFu)
            return false;
    }
    if (position == digits && base != 8)
        return false;
    *value = static_cast<uint32_t>(number);
    *text = position;
    return true;
}

// a.b.c.d, a.b.c (c 16 bits), a.b (b 24 bits) or a (32 bits), into address in host byte order.
bool ReadShortenedAddress(const char *text, uint32_t *address)
{
    uint32_t parts[4];
    int count = 0;
    while (true) {
        if (count == 4 || !ReadNumber(&text, &parts[count]))
            return false;
        count++;
        if (*text == '\0')
            break;
        if (*text != '.')
            return false;
        text++;
    }
    uint32_t value = parts[count - 1];
    uint32_t lastLimit = count == 1 ? 0xFFFFFFFFu : count == 2 ? 0xFFFFFFu : count == 3 ? 0xFFFFu : 0xFFu;
    if (value > lastLimit)
        return false;
    for (int index = 0; index < count - 1; index++) {
        if (parts[index] > 0xFF)
            return false;
        value |= parts[index] << (24 - 8 * index);
    }
    *address = value;
    return true;
}

// Dotted decimal only (four parts of 1 to 3 digits, each up to 255), as inet_pton reads it.
bool ReadDottedAddress(const char *text, uint8_t octets[4])
{
    for (int index = 0; index < 4; index++) {
        if (index > 0) {
            if (*text != '.')
                return false;
            text++;
        }
        int digits = 0;
        unsigned int value = 0;
        while (*text >= '0' && *text <= '9' && digits < 3) {
            value = value * 10 + static_cast<unsigned int>(*text - '0');
            text++;
            digits++;
        }
        if (digits == 0 || value > 255)
            return false;
        octets[index] = static_cast<uint8_t>(value);
    }
    return *text == '\0';
}

// --- IPv6

int HexadecimalDigit(char letter)
{
    if (letter >= '0' && letter <= '9')
        return letter - '0';
    if (letter >= 'a' && letter <= 'f')
        return letter - 'a' + 10;
    if (letter >= 'A' && letter <= 'F')
        return letter - 'A' + 10;
    return -1;
}

// RFC 4291 section 2.2: eight groups of up to four hexadecimal digits, one "::" for a run of zero groups, and an IPv4
// address in place of the last two groups.
bool ReadIpv6Address(const char *text, uint8_t bytes[16])
{
    uint16_t groups[8] = {};
    int count = 0;
    int gap = -1;
    if (text[0] == ':') {
        if (text[1] != ':')
            return false;
        gap = 0;
        text += 2;
    }
    while (*text != '\0') {
        if (count == 8)
            return false;
        const char *start = text;
        unsigned int value = 0;
        int digits = 0;
        while (HexadecimalDigit(*text) >= 0 && digits < 5) {
            value = value * 16 + static_cast<unsigned int>(HexadecimalDigit(*text));
            text++;
            digits++;
        }
        if (*text == '.') {
            uint8_t octets[4];
            if (count > 6 || !ReadDottedAddress(start, octets))
                return false;
            groups[count] = static_cast<uint16_t>((octets[0] << 8) | octets[1]);
            groups[count + 1] = static_cast<uint16_t>((octets[2] << 8) | octets[3]);
            count += 2;
            break;
        }
        if (digits == 0 || digits > 4)
            return false;
        groups[count] = static_cast<uint16_t>(value);
        count++;
        if (*text == '\0')
            break;
        if (*text != ':')
            return false;
        text++;
        if (*text == ':') {
            if (gap >= 0)
                return false;
            gap = count;
            text++;
        } else if (*text == '\0') {
            return false;
        }
    }
    if (gap < 0 && count != 8)
        return false;
    if (gap >= 0) {
        if (count == 8)
            return false;
        int moved = count - gap;
        for (int index = 0; index < moved; index++)
            groups[7 - index] = groups[count - 1 - index];
        for (int index = gap; index < 8 - moved; index++)
            groups[index] = 0;
    }
    for (int index = 0; index < 8; index++) {
        bytes[2 * index] = static_cast<uint8_t>(groups[index] >> 8);
        bytes[2 * index + 1] = static_cast<uint8_t>(groups[index]);
    }
    return true;
}

// RFC 5952: lower case, leading zeros left out, the longest run of two or more zero groups (the first of equal ones)
// as "::", and an IPv4-mapped address with its IPv4 part dotted.
void WriteIpv6Address(const uint8_t bytes[16], char *text)
{
    uint16_t groups[8];
    for (int index = 0; index < 8; index++)
        groups[index] = static_cast<uint16_t>((bytes[2 * index] << 8) | bytes[2 * index + 1]);
    int bestStart = -1;
    int bestLength = 1;
    for (int index = 0; index < 8;) {
        if (groups[index] != 0) {
            index++;
            continue;
        }
        int start = index;
        while (index < 8 && groups[index] == 0)
            index++;
        if (index - start > bestLength) {
            bestStart = start;
            bestLength = index - start;
        }
    }
    bool mapped = groups[0] == 0 && groups[1] == 0 && groups[2] == 0 && groups[3] == 0 && groups[4] == 0 && groups[5] == 0xFFFF;
    if (mapped) {
        std::sprintf(text, "::ffff:%u.%u.%u.%u", bytes[12], bytes[13], bytes[14], bytes[15]);
        return;
    }
    char *position = text;
    for (int index = 0; index < 8; index++) {
        if (index == bestStart) {
            position += std::sprintf(position, index == 0 ? "::" : ":");
            index += bestLength - 1;
            continue;
        }
        position += std::sprintf(position, "%x%s", groups[index], index < 7 ? ":" : "");
    }
}

}  // namespace

// --- The functions

extern "C" int inet_aton(const char *text, struct in_addr *address)
{
    uint32_t value = 0;
    if (text == nullptr || !ReadShortenedAddress(text, &value))
        return 0;
    if (address != nullptr)
        address->s_addr = htonl(value);
    return 1;
}

extern "C" in_addr_t inet_addr(const char *text)
{
    struct in_addr address;
    return inet_aton(text, &address) != 0 ? address.s_addr : INADDR_NONE;
}

extern "C" char *inet_ntoa(struct in_addr address)
{
    static thread_local char text[INET_ADDRSTRLEN];
    return const_cast<char *>(inet_ntop(AF_INET, &address, text, sizeof(text)));
}

extern "C" int inet_pton(int family, const char *__restrict text, void *__restrict address)
{
    if (family == AF_INET) {
        uint8_t octets[4];
        if (!ReadDottedAddress(text, octets))
            return 0;
        std::memcpy(address, octets, sizeof(octets));
        return 1;
    }
    if (family == AF_INET6) {
        uint8_t bytes[16];
        if (!ReadIpv6Address(text, bytes))
            return 0;
        std::memcpy(address, bytes, sizeof(bytes));
        return 1;
    }
    errno = EAFNOSUPPORT;
    return -1;
}

extern "C" const char *inet_ntop(int family, const void *__restrict address, char *__restrict buffer, socklen_t size)
{
    char text[INET6_ADDRSTRLEN];
    if (family == AF_INET) {
        const auto *octets = static_cast<const uint8_t *>(address);
        std::snprintf(text, sizeof(text), "%u.%u.%u.%u", octets[0], octets[1], octets[2], octets[3]);
    } else if (family == AF_INET6) {
        WriteIpv6Address(static_cast<const uint8_t *>(address), text);
    } else {
        errno = EAFNOSUPPORT;
        return nullptr;
    }
    size_t length = std::strlen(text);
    if (buffer == nullptr || length + 1 > size) {
        errno = ENOSPC;
        return nullptr;
    }
    std::memcpy(buffer, text, length + 1);
    return buffer;
}
