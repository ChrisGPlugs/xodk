// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Names to addresses (<netdb.h>, POSIX.1-2024): getaddrinfo and getnameinfo, gethostbyname and gethostbyaddr,
// getservbyname and getservbyport, and their error texts. Names go to the stack's DNS look-up (stack.h); numeric
// addresses and the well-known services are answered here. IPv4 only (IPv6 is parked).

#include <netdb.h>

#include <arpa/inet.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include "network/socket_api/socket_api.h"
#include "network/socket_api/stack.h"

namespace xodk::network::socket_api {

namespace {

// --- Services

struct Service {
    const char *name;
    uint16_t port;
    bool tcp;
    bool udp;
};

// The services titles name most (IANA's service name registry).
constexpr Service SERVICES[] = {
    {"ftp-data", 20, true, false}, {"ftp", 21, true, false},     {"ssh", 22, true, false},     {"telnet", 23, true, false},
    {"smtp", 25, true, false},     {"domain", 53, true, true},   {"tftp", 69, false, true},    {"http", 80, true, false},
    {"pop3", 110, true, false},    {"ntp", 123, false, true},    {"imap", 143, true, false},   {"snmp", 161, false, true},
    {"https", 443, true, false},   {"submission", 587, true, false}, {"imaps", 993, true, false}, {"pop3s", 995, true, false},
};

// The service for name and protocol ("tcp", "udp" or null for either).
const Service *FindService(const char *name, const char *protocol)
{
    for (const Service &service : SERVICES) {
        if (std::strcmp(service.name, name) != 0)
            continue;
        if (protocol == nullptr || (std::strcmp(protocol, "tcp") == 0 && service.tcp) || (std::strcmp(protocol, "udp") == 0 && service.udp))
            return &service;
    }
    return nullptr;
}

const Service *FindServiceByPort(uint16_t port, const char *protocol)
{
    for (const Service &service : SERVICES) {
        if (service.port != port)
            continue;
        if (protocol == nullptr || (std::strcmp(protocol, "tcp") == 0 && service.tcp) || (std::strcmp(protocol, "udp") == 0 && service.udp))
            return &service;
    }
    return nullptr;
}

// The port (host byte order) of service, a number or a name; 0 with an EAI_ error when it is not one.
int PortOf(const char *service, int socketType, bool numericOnly, uint16_t *port)
{
    if (service == nullptr || service[0] == '\0') {
        *port = 0;
        return 0;
    }
    char *end = nullptr;
    unsigned long number = std::strtoul(service, &end, 10);
    if (*end == '\0') {
        if (number > 0xFFFF)
            return EAI_SERVICE;
        *port = static_cast<uint16_t>(number);
        return 0;
    }
    if (numericOnly)
        return EAI_NONAME;
    const char *protocol = socketType == SOCK_STREAM ? "tcp" : socketType == SOCK_DGRAM ? "udp" : nullptr;
    const Service *found = FindService(service, protocol);
    if (found == nullptr)
        return EAI_SERVICE;
    *port = found->port;
    return 0;
}

// --- Answers

// One answer with its address, allocated together with its canonical name (after it), so that freeaddrinfo frees it
// with one call.
struct Answer {
    addrinfo info;
    sockaddr_in address;
};

addrinfo *NewAnswer(uint32_t address, uint16_t port, int socketType, int protocol, const char *canonicalName)
{
    size_t nameBytes = canonicalName != nullptr ? std::strlen(canonicalName) + 1 : 0;
    auto *answer = static_cast<Answer *>(std::calloc(1, sizeof(Answer) + nameBytes));
    if (answer == nullptr)
        return nullptr;
    answer->address.sin_family = AF_INET;
    answer->address.sin_port = htons(port);
    answer->address.sin_addr.s_addr = address;
    answer->info.ai_family = AF_INET;
    answer->info.ai_socktype = socketType;
    answer->info.ai_protocol = protocol;
    answer->info.ai_addrlen = sizeof(sockaddr_in);
    answer->info.ai_addr = reinterpret_cast<sockaddr *>(&answer->address);
    if (canonicalName != nullptr) {
        char *name = reinterpret_cast<char *>(answer + 1);
        std::memcpy(name, canonicalName, nameBytes);
        answer->info.ai_canonname = name;
    }
    return &answer->info;
}

// The EAI_ error for a failed look-up.
int ErrorOf(LookupResult result)
{
    switch (result) {
    case LookupResult::FOUND:
        return 0;
    case LookupResult::NO_SUCH_NAME:
        return EAI_NONAME;
    case LookupResult::OUT_OF_MEMORY:
        return EAI_MEMORY;
    case LookupResult::FAILED:
        return EAI_FAIL;
    }
    return EAI_FAIL;
}

// The address (network byte order) of name: numeric, "localhost" or by DNS.
int AddressOf(const char *name, int flags, uint32_t *address)
{
    if (name == nullptr) {
        *address = (flags & AI_PASSIVE) != 0 ? htonl(INADDR_ANY) : htonl(INADDR_LOOPBACK);
        return 0;
    }
    in_addr numeric;
    if (inet_pton(AF_INET, name, &numeric) == 1) {
        *address = numeric.s_addr;
        return 0;
    }
    if ((flags & AI_NUMERICHOST) != 0)
        return EAI_NONAME;
    if (!StartNetworkForSockets())
        return EAI_AGAIN;
    return ErrorOf(LookUpName(name, address));
}

// --- gethostbyname's per-thread answer

struct HostAnswer {
    hostent host;
    char name[NI_MAXHOST];
    char *aliases[1];
    char *addresses[2];
    in_addr address;
};

thread_local HostAnswer hostAnswer;
thread_local int hostError;
thread_local servent serviceAnswer;
thread_local char *serviceAliases[1];

hostent *FillHostAnswer(const char *name, uint32_t address)
{
    std::snprintf(hostAnswer.name, sizeof(hostAnswer.name), "%s", name);
    hostAnswer.address.s_addr = address;
    hostAnswer.aliases[0] = nullptr;
    hostAnswer.addresses[0] = reinterpret_cast<char *>(&hostAnswer.address);
    hostAnswer.addresses[1] = nullptr;
    hostAnswer.host = hostent{hostAnswer.name, hostAnswer.aliases, AF_INET, sizeof(in_addr), hostAnswer.addresses};
    return &hostAnswer.host;
}

servent *FillServiceAnswer(const Service &service, const char *protocol)
{
    serviceAliases[0] = nullptr;
    const char *answeredProtocol = protocol != nullptr ? protocol : service.tcp ? "tcp" : "udp";
    serviceAnswer = servent{const_cast<char *>(service.name), serviceAliases, htons(service.port), const_cast<char *>(answeredProtocol)};
    return &serviceAnswer;
}

}  // namespace

}  // namespace xodk::network::socket_api

using namespace xodk::network::socket_api;

// --- getaddrinfo

extern "C" int getaddrinfo(const char *__restrict name, const char *__restrict service, const struct addrinfo *__restrict hints,
                           struct addrinfo **__restrict answers)
{
    if (answers == nullptr || (name == nullptr && service == nullptr))
        return EAI_NONAME;
    *answers = nullptr;
    int flags = hints != nullptr ? hints->ai_flags : 0;
    int family = hints != nullptr ? hints->ai_family : AF_UNSPEC;
    int socketType = hints != nullptr ? hints->ai_socktype : 0;
    int protocol = hints != nullptr ? hints->ai_protocol : 0;
    if (family != AF_UNSPEC && family != AF_INET)
        return EAI_FAMILY;
    if (socketType != 0 && socketType != SOCK_STREAM && socketType != SOCK_DGRAM && socketType != SOCK_RAW)
        return EAI_SOCKTYPE;
    if ((flags & AI_CANONNAME) != 0 && name == nullptr)
        return EAI_BADFLAGS;

    uint16_t port = 0;
    int error = PortOf(service, socketType, (flags & AI_NUMERICSERV) != 0, &port);
    if (error != 0)
        return error;
    uint32_t address = 0;
    error = AddressOf(name, flags, &address);
    if (error != 0)
        return error;

    // Without a socket type, one answer for TCP and one for UDP, as other systems give.
    const char *canonicalName = (flags & AI_CANONNAME) != 0 ? name : nullptr;
    addrinfo **next = answers;
    for (int type : {SOCK_STREAM, SOCK_DGRAM, SOCK_RAW}) {
        if (socketType != 0 ? type != socketType : type == SOCK_RAW)
            continue;
        int typeProtocol = protocol != 0 ? protocol : type == SOCK_STREAM ? IPPROTO_TCP : type == SOCK_DGRAM ? IPPROTO_UDP : 0;
        addrinfo *answer = NewAnswer(address, port, type, typeProtocol, next == answers ? canonicalName : nullptr);
        if (answer == nullptr) {
            freeaddrinfo(*answers);
            *answers = nullptr;
            return EAI_MEMORY;
        }
        *next = answer;
        next = &answer->ai_next;
    }
    return 0;
}

extern "C" void freeaddrinfo(struct addrinfo *answers)
{
    while (answers != nullptr) {
        addrinfo *next = answers->ai_next;
        // The answer's addrinfo is the first member of its block.
        std::free(answers);
        answers = next;
    }
}

extern "C" const char *gai_strerror(int error)
{
    switch (error) {
    case 0:
        return "Success";
    case EAI_AGAIN:
        return "The network is not available; try again";
    case EAI_BADFLAGS:
        return "Invalid flags";
    case EAI_FAIL:
        return "The name could not be looked up";
    case EAI_FAMILY:
        return "Address family not supported";
    case EAI_MEMORY:
        return "Out of memory";
    case EAI_NONAME:
        return "The name or service is not known";
    case EAI_SERVICE:
        return "The service is not known for this socket type";
    case EAI_SOCKTYPE:
        return "Socket type not supported";
    case EAI_OVERFLOW:
        return "The answer does not fit the buffer";
    case EAI_SYSTEM:
        return std::strerror(errno);
    default:
        return "Unknown name look-up error";
    }
}

// --- getnameinfo

namespace {

// Copies text into buffer (size bytes); false when it does not fit.
bool CopyText(const char *text, char *buffer, socklen_t size)
{
    size_t length = std::strlen(text);
    if (length + 1 > size)
        return false;
    std::memcpy(buffer, text, length + 1);
    return true;
}

}  // namespace

extern "C" int getnameinfo(const struct sockaddr *__restrict address, socklen_t length, char *__restrict host, socklen_t hostLength,
                           char *__restrict service, socklen_t serviceLength, int flags)
{
    if (address == nullptr || address->sa_family != AF_INET)
        return EAI_FAMILY;
    if (length < sizeof(sockaddr_in))
        return EAI_FAIL;
    const auto *ipv4 = reinterpret_cast<const sockaddr_in *>(address);
    if (host != nullptr && hostLength > 0) {
        // There is no reverse look-up, so a name is never found.
        if ((flags & NI_NAMEREQD) != 0)
            return EAI_NONAME;
        char text[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &ipv4->sin_addr, text, sizeof(text));
        if (!CopyText(text, host, hostLength))
            return EAI_OVERFLOW;
    }
    if (service != nullptr && serviceLength > 0) {
        uint16_t port = ntohs(ipv4->sin_port);
        const Service *known = (flags & NI_NUMERICSERV) != 0 ? nullptr : FindServiceByPort(port, (flags & NI_DGRAM) != 0 ? "udp" : "tcp");
        char number[8];
        std::snprintf(number, sizeof(number), "%u", static_cast<unsigned int>(port));
        if (!CopyText(known != nullptr ? known->name : number, service, serviceLength))
            return EAI_OVERFLOW;
    }
    return 0;
}

// --- gethostbyname and friends

extern "C" int *__xodk_h_errno(void)
{
    return &hostError;
}

extern "C" struct hostent *gethostbyname(const char *name)
{
    if (name == nullptr) {
        hostError = HOST_NOT_FOUND;
        return nullptr;
    }
    uint32_t address = 0;
    int error = AddressOf(name, 0, &address);
    if (error != 0) {
        hostError = error == EAI_AGAIN ? TRY_AGAIN : error == EAI_FAIL ? NO_RECOVERY : HOST_NOT_FOUND;
        return nullptr;
    }
    hostError = 0;
    return FillHostAnswer(name, address);
}

extern "C" struct hostent *gethostbyaddr(const void *address, socklen_t length, int family)
{
    if (address == nullptr || family != AF_INET || length != sizeof(in_addr)) {
        hostError = HOST_NOT_FOUND;
        return nullptr;
    }
    in_addr ipv4;
    std::memcpy(&ipv4, address, sizeof(ipv4));
    char text[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &ipv4, text, sizeof(text));
    hostError = 0;
    return FillHostAnswer(text, ipv4.s_addr);
}

extern "C" struct servent *getservbyname(const char *name, const char *protocol)
{
    const Service *service = name != nullptr ? FindService(name, protocol) : nullptr;
    return service != nullptr ? FillServiceAnswer(*service, protocol) : nullptr;
}

extern "C" struct servent *getservbyport(int port, const char *protocol)
{
    const Service *service = FindServiceByPort(ntohs(static_cast<uint16_t>(port)), protocol);
    return service != nullptr ? FillServiceAnswer(*service, protocol) : nullptr;
}

extern "C" const char *hstrerror(int error)
{
    switch (error) {
    case 0:
        return "Success";
    case HOST_NOT_FOUND:
        return "The host is not known";
    case TRY_AGAIN:
        return "The network is not available; try again";
    case NO_RECOVERY:
        return "The name could not be looked up";
    case NO_DATA:
        return "The host has no address";
    default:
        return "Unknown host look-up error";
    }
}
