/*
 * WinNet.c — BSD-style sockets on Winsock, for MMNet.c and MMOnline.c (see WinNet.h).
 */
#define WINNET_IMPLEMENTATION
#include <winsock2.h>               // (here all of Windows may come in: the game's names aren't used)
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include "WinNet.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static void StartWinsock(void)
{
    static int started;
    WSADATA data;

    if (!started) {
        started = 1;
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0)
            fprintf(stderr, "Network: Winsock didn't start\n");
    }
}

/// Winsock's last error as the errno the game checks.
static int Failed(void)
{
    int error = WSAGetLastError();

    switch (error) {
        case WSAEWOULDBLOCK:    errno = EWOULDBLOCK; break;
        case WSAEINPROGRESS:    errno = EINPROGRESS; break;
        case WSAEINTR:          errno = EINTR; break;
        case WSAECONNREFUSED:   errno = ECONNREFUSED; break;
        case WSAECONNRESET:     errno = ECONNRESET; break;
        case WSAETIMEDOUT:      errno = ETIMEDOUT; break;
        default:                errno = EIO; break;
    }
    return -1;
}

int WinNet_socket(int domain, int type, int protocol)
{
    SOCKET s;

    StartWinsock();
    s = socket(domain, type, protocol);
    if (s == INVALID_SOCKET)
        return Failed();
    return (int)s;      // (Windows' socket handles are small numbers, as the game's ints expect)
}

int WinNet_close(int sock)
{
    return closesocket((SOCKET)sock) == 0 ? 0 : Failed();
}

int WinNet_fcntl(int sock, int command, ...)
{
    va_list args;
    int flags;
    u_long on;

    if (command == F_GETFL)
        return 0;
    if (command != F_SETFL)
        return 0;
    va_start(args, command);
    flags = va_arg(args, int);
    va_end(args);
    on = (flags & O_NONBLOCK) != 0;
    return ioctlsocket((SOCKET)sock, FIONBIO, &on) == 0 ? 0 : Failed();
}

int WinNet_connect(int sock, const struct sockaddr *address, int length)
{
    if (connect((SOCKET)sock, address, length) == 0)
        return 0;
    Failed();
    if (errno == EWOULDBLOCK)
        errno = EINPROGRESS;        // (a non-blocking connect on its way, as BSD says it)
    return -1;
}

int WinNet_accept(int sock, struct sockaddr *address, socklen_t *length)
{
    SOCKET s = accept((SOCKET)sock, address, length);
    return s == INVALID_SOCKET ? Failed() : (int)s;
}

int WinNet_recv(int sock, void *buffer, size_t length, int flags)
{
    int got = recv((SOCKET)sock, (char *)buffer, (int)length, flags);
    return got == SOCKET_ERROR ? Failed() : got;
}

int WinNet_recvfrom(int sock, void *buffer, size_t length, int flags, struct sockaddr *from,
                    socklen_t *fromLength)
{
    int got = recvfrom((SOCKET)sock, (char *)buffer, (int)length, flags, from, fromLength);
    return got == SOCKET_ERROR ? Failed() : got;
}

int WinNet_send(int sock, const void *buffer, size_t length, int flags)
{
    int sent = send((SOCKET)sock, (const char *)buffer, (int)length, flags);
    return sent == SOCKET_ERROR ? Failed() : sent;
}

int WinNet_sendto(int sock, const void *buffer, size_t length, int flags, const struct sockaddr *to,
                  int toLength)
{
    int sent = sendto((SOCKET)sock, (const char *)buffer, (int)length, flags, to, toLength);
    return sent == SOCKET_ERROR ? Failed() : sent;
}

int WinNet_setsockopt(int sock, int level, int name, const void *value, int length)
{
    return setsockopt((SOCKET)sock, level, name, (const char *)value, length) == 0 ? 0 : Failed();
}

int WinNet_getsockopt(int sock, int level, int name, void *value, socklen_t *length)
{
    return getsockopt((SOCKET)sock, level, name, (char *)value, length) == 0 ? 0 : Failed();
}

int WinNet_select(int count, fd_set *readable, fd_set *writable, fd_set *errors, struct timeval *timeout)
{
    int n;

    (void)count;
        // a connect that failed shows in the error set on Windows, not as writable: the game
        // asks for writable and then reads SO_ERROR, so count a failed one as "ready" too
    if (writable != NULL && errors == NULL) {
        fd_set failed = *writable;
        n = select(0, readable, writable, &failed, timeout);
        if (n > 0) {
            u_int i;
            for (i = 0; i < failed.fd_count; i++)
                if (!FD_ISSET(failed.fd_array[i], writable))
                    FD_SET(failed.fd_array[i], writable);
        }
    } else {
        n = select(0, readable, writable, errors, timeout);
    }
    return n == SOCKET_ERROR ? Failed() : n;
}

int WinNet_getaddrinfo(const char *host, const char *port, const struct addrinfo *hints,
                       struct addrinfo **result)
{
    StartWinsock();
    return getaddrinfo(host, port, hints, result);
}

/// This computer's IPv4 addresses with their netmasks and broadcast addresses (for finding
/// games on the local network).
int WinNet_getifaddrs(struct ifaddrs **list)
{
    ULONG size = 16384;
    IP_ADAPTER_ADDRESSES *adapters = NULL, *a;
    struct ifaddrs *first = NULL, **next = &first;
    ULONG result;
    int tries;

    *list = NULL;
    for (tries = 0; tries < 3; tries++) {
        adapters = (IP_ADAPTER_ADDRESSES *)malloc(size);
        if (adapters == NULL)
            return -1;
        result = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                                      GAA_FLAG_SKIP_DNS_SERVER, NULL, adapters, &size);
        if (result != ERROR_BUFFER_OVERFLOW)
            break;
        free(adapters);
        adapters = NULL;
    }
    if (adapters == NULL || result != NO_ERROR) {
        free(adapters);
        return -1;
    }
    for (a = adapters; a != NULL; a = a->Next) {
        IP_ADAPTER_UNICAST_ADDRESS *u;
        if (a->OperStatus != IfOperStatusUp)
            continue;
        for (u = a->FirstUnicastAddress; u != NULL; u = u->Next) {
            struct sockaddr_in *address, *mask, *broadcast;
            struct ifaddrs *entry;
            u_long bits, maskBits;
            if (u->Address.lpSockaddr == NULL || u->Address.lpSockaddr->sa_family != AF_INET)
                continue;
                // one block: the entry, then its three addresses, then its name
            entry = (struct ifaddrs *)calloc(1, sizeof(*entry) + 3 * sizeof(struct sockaddr_in) + 8);
            if (entry == NULL)
                break;
            address = (struct sockaddr_in *)(entry + 1);
            mask = address + 1;
            broadcast = mask + 1;
            entry->ifa_name = (char *)(broadcast + 1);
            strcpy(entry->ifa_name, "net");
            *address = *(struct sockaddr_in *)u->Address.lpSockaddr;
            bits = u->OnLinkPrefixLength <= 32 ? u->OnLinkPrefixLength : 32;
            maskBits = bits == 0 ? 0 : 0xffffffffUL << (32 - bits);
            mask->sin_family = broadcast->sin_family = AF_INET;
            mask->sin_addr.s_addr = htonl(maskBits);
            broadcast->sin_addr.s_addr = address->sin_addr.s_addr | htonl(~maskBits);
            entry->ifa_addr = (struct sockaddr *)address;
            entry->ifa_netmask = (struct sockaddr *)mask;
            entry->ifa_broadaddr = (struct sockaddr *)broadcast;
            entry->ifa_flags = a->IfType == IF_TYPE_SOFTWARE_LOOPBACK ? 0 : IFF_BROADCAST;
            *next = entry;
            next = &entry->ifa_next;
        }
    }
    free(adapters);
    *list = first;
    return 0;
}

void WinNet_freeifaddrs(struct ifaddrs *list)
{
    while (list != NULL) {
        struct ifaddrs *next = list->ifa_next;
        free(list);
        list = next;
    }
}
