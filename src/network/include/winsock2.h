// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// <winsock2.h>: Windows Sockets 2's names, for porting Windows and XDK-era network code: SOCKET, INVALID_SOCKET,
// SOCKET_ERROR, WSAStartup, WSAGetLastError, closesocket, ioctlsocket, WSAPoll, the WSAE error codes and the socket
// functions with their Winsock types (char buffers, int lengths). Written from Microsoft's public Windows Sockets
// documentation; the familiar shape, not a copy of anyone's header. The calls are XODK's sockets (src/network/socket_api),
// the very functions the POSIX headers declare, so the two families behave alike:
// - WSAStartup starts the network with the console's settings when the title has not (xodk::network::Initialize);
//   WSASYSNOTREADY when it does not start. WSACleanup does not stop it.
// - WSAGetLastError is the calling thread's errno as a WSAE code; WSASetLastError sets errno.
// - fd_set is the one in sys/_select.h, laid out as Winsock's (fd_count, fd_array); select() ignores its first argument.
// - The functions are plain C calls (WSAAPI is empty): a title builds from source, it does not link Windows' ws2_32.
// IPv4 only (IPv6 is parked). A source file uses this or the POSIX socket headers, not both. Valid C17 and C++20.
#pragma once

#ifdef _XODK_POSIX_SOCKET_NAMES
#error "A source file uses either winsock2.h or the POSIX socket headers (sys/socket.h, netdb.h, poll.h, ...), not both"
#endif
#define _XODK_WINSOCK_NAMES 1
#include <sys/_socket_definitions.h>
#include <sys/_select.h>

#ifdef __cplusplus
extern "C" {
#endif

// --- The Windows types the Winsock names use (the same definitions as the Win32 subset's)

typedef unsigned char u_char;
typedef unsigned short u_short;
typedef unsigned int u_int;
typedef unsigned long u_long;
typedef unsigned char BYTE;
typedef unsigned short WORD;
typedef unsigned long DWORD;
typedef unsigned long ULONG;
typedef int INT;
typedef int BOOL;
typedef short SHORT;
typedef char CHAR, *PCHAR;
typedef const char *PCSTR, *LPCSTR;
typedef char *PSTR, *LPSTR;
typedef void *PVOID, *LPVOID;

#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif
#define MAKEWORD(low, high) ((WORD)(((BYTE)(low)) | (((WORD)((BYTE)(high))) << 8)))
#define LOBYTE(word) ((BYTE)((word) & 0xFF))
#define HIBYTE(word) ((BYTE)(((WORD)(word) >> 8) & 0xFF))

#define WSAAPI
#define PASCAL

// --- Sockets

typedef unsigned int SOCKET;
#define INVALID_SOCKET ((SOCKET)(~0))
#define SOCKET_ERROR (-1)

typedef struct sockaddr SOCKADDR, *PSOCKADDR, *LPSOCKADDR;
typedef struct sockaddr_in SOCKADDR_IN, *PSOCKADDR_IN, *LPSOCKADDR_IN;
typedef struct sockaddr_in6 SOCKADDR_IN6, *PSOCKADDR_IN6;
typedef struct sockaddr_storage SOCKADDR_STORAGE, *PSOCKADDR_STORAGE;
typedef struct in_addr IN_ADDR, *PIN_ADDR, *LPIN_ADDR;
typedef struct in6_addr IN6_ADDR, *PIN6_ADDR;
typedef struct linger LINGER, *PLINGER;
typedef struct hostent HOSTENT, *PHOSTENT, *LPHOSTENT;
typedef struct servent SERVENT, *PSERVENT;
typedef struct timeval TIMEVAL, *PTIMEVAL;
typedef struct fd_set FD_SET, *PFD_SET, *LPFD_SET;
typedef unsigned short ADDRESS_FAMILY;

#define SD_RECEIVE 0
#define SD_SEND 1
#define SD_BOTH 2

#define SO_DONTLINGER ((int)(~SO_LINGER))
#define SO_EXCLUSIVEADDRUSE ((int)(~SO_REUSEADDR))

SOCKET socket(int family, int type, int protocol);
int bind(SOCKET socket, const struct sockaddr *address, int length);
int listen(SOCKET socket, int backlog);
SOCKET accept(SOCKET socket, struct sockaddr *address, int *length);
int connect(SOCKET socket, const struct sockaddr *address, int length);
int send(SOCKET socket, const char *buffer, int length, int flags);
int recv(SOCKET socket, char *buffer, int length, int flags);
int sendto(SOCKET socket, const char *buffer, int length, int flags, const struct sockaddr *to, int toLength);
int recvfrom(SOCKET socket, char *buffer, int length, int flags, struct sockaddr *from, int *fromLength);
int shutdown(SOCKET socket, int how);
int setsockopt(SOCKET socket, int level, int option, const char *value, int length);
int getsockopt(SOCKET socket, int level, int option, char *value, int *length);
int getsockname(SOCKET socket, struct sockaddr *address, int *length);
int getpeername(SOCKET socket, struct sockaddr *address, int *length);
int closesocket(SOCKET socket);
// FIONBIO (argument non-zero: non-blocking) and FIONREAD (gets how many bytes can be read).
int ioctlsocket(SOCKET socket, long request, u_long *argument);
// The same declaration as <unistd.h>'s, so that both can be included.
int gethostname(char *name, size_t length);
struct hostent *gethostbyname(const char *name);
struct hostent *gethostbyaddr(const char *address, int length, int family);
struct servent *getservbyname(const char *name, const char *protocol);
struct servent *getservbyport(int port, const char *protocol);
unsigned long inet_addr(const char *text);
char *inet_ntoa(struct in_addr address);

// --- Starting and errors

#define WSADESCRIPTION_LEN 256
#define WSASYS_STATUS_LEN 128

typedef struct WSAData {
    WORD wVersion;
    WORD wHighVersion;
    char szDescription[WSADESCRIPTION_LEN + 1];
    char szSystemStatus[WSASYS_STATUS_LEN + 1];
    unsigned short iMaxSockets;
    unsigned short iMaxUdpDg;
    char *lpVendorInfo;
} WSADATA, *LPWSADATA;

// Takes versions 1.0 to 2.2 (data gets 2.2); starts the network when the title has not. 0, or a WSA code.
int WSAStartup(WORD version, LPWSADATA data);
int WSACleanup(void);
int WSAGetLastError(void);
void WSASetLastError(int error);

#define WSABASEERR 10000
#define WSAEINTR 10004
#define WSAEBADF 10009
#define WSAEACCES 10013
#define WSAEFAULT 10014
#define WSAEINVAL 10022
#define WSAEMFILE 10024
#define WSAEWOULDBLOCK 10035
#define WSAEINPROGRESS 10036
#define WSAEALREADY 10037
#define WSAENOTSOCK 10038
#define WSAEDESTADDRREQ 10039
#define WSAEMSGSIZE 10040
#define WSAEPROTOTYPE 10041
#define WSAENOPROTOOPT 10042
#define WSAEPROTONOSUPPORT 10043
#define WSAESOCKTNOSUPPORT 10044
#define WSAEOPNOTSUPP 10045
#define WSAEPFNOSUPPORT 10046
#define WSAEAFNOSUPPORT 10047
#define WSAEADDRINUSE 10048
#define WSAEADDRNOTAVAIL 10049
#define WSAENETDOWN 10050
#define WSAENETUNREACH 10051
#define WSAENETRESET 10052
#define WSAECONNABORTED 10053
#define WSAECONNRESET 10054
#define WSAENOBUFS 10055
#define WSAEISCONN 10056
#define WSAENOTCONN 10057
#define WSAESHUTDOWN 10058
#define WSAETOOMANYREFS 10059
#define WSAETIMEDOUT 10060
#define WSAECONNREFUSED 10061
#define WSAELOOP 10062
#define WSAENAMETOOLONG 10063
#define WSAEHOSTDOWN 10064
#define WSAEHOSTUNREACH 10065
#define WSAENOTEMPTY 10066
#define WSAEPROCLIM 10067
#define WSAEUSERS 10068
#define WSAEDQUOT 10069
#define WSAESTALE 10070
#define WSAEREMOTE 10071
#define WSASYSNOTREADY 10091
#define WSAVERNOTSUPPORTED 10092
#define WSANOTINITIALISED 10093
#define WSAEDISCON 10101
#define WSATYPE_NOT_FOUND 10109
#define WSAHOST_NOT_FOUND 11001
#define WSATRY_AGAIN 11002
#define WSANO_RECOVERY 11003
#define WSANO_DATA 11004

// --- WSAPoll, with Winsock's event bits

typedef struct pollfd {
    SOCKET fd;
    SHORT events;
    SHORT revents;
} WSAPOLLFD, *PWSAPOLLFD, *LPWSAPOLLFD;

#define POLLERR 0x0001
#define POLLHUP 0x0002
#define POLLNVAL 0x0004
#define POLLWRNORM 0x0010
#define POLLWRBAND 0x0020
#define POLLRDNORM 0x0100
#define POLLRDBAND 0x0200
#define POLLPRI 0x0400
#define POLLIN (POLLRDNORM | POLLRDBAND)
#define POLLOUT (POLLWRNORM)

// poll() with Winsock's event bits; SOCKET_ERROR with WSAGetLastError on failure.
int WSAPoll(LPWSAPOLLFD descriptors, ULONG count, INT timeout);

#ifdef __cplusplus
}
#endif
