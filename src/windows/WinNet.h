/*
 * WinNet.h — the sockets MMNet.c and MMOnline.c use, on Windows.
 *
 * Those files are written for BSD sockets. Winsock has nearly the same calls, with a few
 * differences this header hides (as PS3Net.h does on the PS3): sockets are closed with
 * closesocket(), made non-blocking with ioctlsocket(), report errors through WSAGetLastError()
 * rather than errno, take char pointers for their buffers, and there's no getifaddrs(). The
 * replacements are in WinNet.c under the usual names (macros); Winsock starts the first time a
 * socket is made.
 *
 * <winsock2.h> brings <windows.h>, whose names the game's own functions share (GetObject,
 * DrawText, FillRect...): only the parts the sockets need are let in, and the few macros that
 * would rename the game's functions are taken away again.
 */
#ifndef WINNET_H
#define WINNET_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#define NOGDI
#define NOUSER
#define NOMINMAX
#define NOSERVICE
#define NOMCX
#define NOIME
#include <winsock2.h>
#include <ws2tcpip.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>

#undef GetCurrentDirectory
#undef GetObject
#undef DrawText
#undef CreateDirectory
#undef DeleteFile
#undef CopyFile
#undef MoveFile
#undef LoadString
#undef GetUserName
#undef PlaySound
#undef CreateWindow
#undef SendMessage
#undef PostMessage
#undef GetMessage
#undef interface
#undef small
#undef near
#undef far

#ifndef F_GETFL
#define F_GETFL         3
#define F_SETFL         4
#endif
#ifndef O_NONBLOCK
#define O_NONBLOCK      0x4000
#endif
#ifndef IFF_BROADCAST
#define IFF_BROADCAST   0x2
#endif

struct ifaddrs {
    struct ifaddrs  *ifa_next;
    char            *ifa_name;
    unsigned int     ifa_flags;
    struct sockaddr *ifa_addr, *ifa_netmask, *ifa_broadaddr;
};

int     WinNet_socket(int domain, int type, int protocol);
int     WinNet_close(int sock);
int     WinNet_fcntl(int sock, int command, ...);
int     WinNet_connect(int sock, const struct sockaddr *address, int length);
int     WinNet_accept(int sock, struct sockaddr *address, socklen_t *length);
int     WinNet_recv(int sock, void *buffer, size_t length, int flags);
int     WinNet_recvfrom(int sock, void *buffer, size_t length, int flags, struct sockaddr *from,
                        socklen_t *fromLength);
int     WinNet_send(int sock, const void *buffer, size_t length, int flags);
int     WinNet_sendto(int sock, const void *buffer, size_t length, int flags, const struct sockaddr *to,
                      int toLength);
int     WinNet_setsockopt(int sock, int level, int name, const void *value, int length);
int     WinNet_getsockopt(int sock, int level, int name, void *value, socklen_t *length);
int     WinNet_select(int count, fd_set *readable, fd_set *writable, fd_set *errors, struct timeval *timeout);
int     WinNet_getaddrinfo(const char *host, const char *port, const struct addrinfo *hints,
                           struct addrinfo **result);
int     WinNet_getifaddrs(struct ifaddrs **list);
void    WinNet_freeifaddrs(struct ifaddrs *list);

#ifndef WINNET_IMPLEMENTATION
#define socket          WinNet_socket
#define close           WinNet_close
#define fcntl           WinNet_fcntl
#define connect         WinNet_connect
#define accept          WinNet_accept
#define recv            WinNet_recv
#define recvfrom        WinNet_recvfrom
#define send            WinNet_send
#define sendto          WinNet_sendto
#define setsockopt      WinNet_setsockopt
#define getsockopt      WinNet_getsockopt
#define select          WinNet_select
#define getaddrinfo     WinNet_getaddrinfo
#define getifaddrs      WinNet_getifaddrs
#define freeifaddrs     WinNet_freeifaddrs
#endif

#endif
