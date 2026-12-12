// udp.cpp - see udp.hpp. Windows links with -lws2_32 (setupWindows.mk).

#include "udp.hpp"

#include <cerrno>
#include <cstdlib>
#include <cstring>

#if defined(_WIN32)
#  if !defined(_WIN32_WINNT) || _WIN32_WINNT < 0x0600
#    undef  _WIN32_WINNT
#    define _WIN32_WINNT 0x0601   // inet_pton / inet_ntop need Vista or later
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
typedef SOCKET sock_t;
typedef int    socklen_t_;
#  define CSE_BAD_SOCKET INVALID_SOCKET
#else
#  include <arpa/inet.h>
#  include <fcntl.h>
#  include <netdb.h>
#  include <netinet/in.h>
#  include <poll.h>
#  include <sys/socket.h>
#  include <unistd.h>
typedef int       sock_t;
typedef socklen_t socklen_t_;
#  define CSE_BAD_SOCKET (-1)
#endif

namespace {

#if defined(_WIN32)
int g_wsaUsers = 0;   // WSAStartup/WSACleanup reference count

std::string lastSocketError(const char* what)
{
    return std::string(what) + " failed (WSA error " + std::to_string(WSAGetLastError()) + ")";
}
bool wouldBlock() { return WSAGetLastError() == WSAEWOULDBLOCK; }
void closeSock(sock_t s) { closesocket(s); }
#else
std::string lastSocketError(const char* what)
{
    return std::string(what) + " failed: " + std::strerror(errno);
}
bool wouldBlock() { return errno == EAGAIN || errno == EWOULDBLOCK; }
void closeSock(sock_t s) { close(s); }
#endif

sock_t sockOf(const UdpSocket& s) { return static_cast<sock_t>(s.handle); }

bool resolveIPv4(const char* host, std::uint16_t port, sockaddr_in& out, std::string& err)
{
    std::memset(&out, 0, sizeof out);
    out.sin_family = AF_INET;
    out.sin_port   = htons(port);
    if (inet_pton(AF_INET, host, &out.sin_addr) == 1) {
        return true;
    }
    addrinfo hints;
    std::memset(&hints, 0, sizeof hints);
    hints.ai_family   = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo* res = nullptr;
    if (getaddrinfo(host, nullptr, &hints, &res) != 0 || res == nullptr) {
        err = std::string("cannot resolve host \"") + host + "\"";
        return false;
    }
    out.sin_addr = reinterpret_cast<sockaddr_in*>(res->ai_addr)->sin_addr;
    freeaddrinfo(res);
    return true;
}

}  // namespace

bool udpInit(UdpSocket& s, const char* remoteHost, std::uint16_t remotePort,
             std::uint16_t localPort, bool broadcast)
{
    udpClose(s);
    s.lastError.clear();

#if defined(_WIN32)
    if (g_wsaUsers++ == 0) {
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
            --g_wsaUsers;
            s.lastError = "WSAStartup failed";
            return false;
        }
    }
#endif

    const sock_t fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd == CSE_BAD_SOCKET) {
        s.lastError = lastSocketError("socket()");
#if defined(_WIN32)
        if (--g_wsaUsers == 0) WSACleanup();
#endif
        return false;
    }
    s.handle = static_cast<decltype(s.handle)>(fd);

    // Non-blocking, so a send never stalls the loop.
#if defined(_WIN32)
    u_long nb = 1;
    ioctlsocket(fd, FIONBIO, &nb);
#else
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
#endif

    if (broadcast) {
        const int on = 1;
        setsockopt(fd, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&on), sizeof on);
    }

    if (localPort != 0) {
        const int on = 1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&on), sizeof on);
        sockaddr_in local;
        std::memset(&local, 0, sizeof local);
        local.sin_family      = AF_INET;
        local.sin_addr.s_addr = htonl(INADDR_ANY);
        local.sin_port        = htons(localPort);
        if (bind(fd, reinterpret_cast<sockaddr*>(&local), sizeof local) != 0) {
            s.lastError = lastSocketError("bind()") + " on port " + std::to_string(localPort);
            udpClose(s);
            return false;
        }
    }

    if (remoteHost != nullptr && remotePort != 0) {
        sockaddr_in remote;
        if (!resolveIPv4(remoteHost, remotePort, remote, s.lastError)) {
            udpClose(s);
            return false;
        }
        static_assert(sizeof remote <= sizeof s.remote, "sockaddr_in does not fit");
        std::memcpy(s.remote, &remote, sizeof remote);
        s.hasRemote = true;
    }
    return true;
}

int udpSend(UdpSocket& s, const void* data, std::size_t size)
{
    if (s.handle == UdpSocket().handle || !s.hasRemote) {
        s.lastError = "udpSend: socket not open or no destination";
        return -1;
    }
    const int n = static_cast<int>(sendto(sockOf(s), static_cast<const char*>(data),
                                          static_cast<int>(size), 0,
                                          reinterpret_cast<const sockaddr*>(s.remote),
                                          sizeof(sockaddr_in)));
    if (n < 0) {
        s.lastError = wouldBlock() ? "udpSend: send buffer full, datagram dropped"
                                   : lastSocketError("sendto()");
        return -1;
    }
    return n;
}

int udpReceive(UdpSocket& s, void* buffer, std::size_t capacity, int timeoutMs,
               std::string* fromAddr)
{
    if (s.handle == UdpSocket().handle) {
        s.lastError = "udpReceive: socket not open";
        return -1;
    }
    const sock_t fd = sockOf(s);

    // Wait for data (poll / select) unless the caller only polls.
    if (timeoutMs != 0) {
#if defined(_WIN32)
        fd_set set;
        FD_ZERO(&set);
        FD_SET(fd, &set);
        timeval tv;
        tv.tv_sec  = timeoutMs / 1000;
        tv.tv_usec = (timeoutMs % 1000) * 1000;
        const int r = select(0, &set, nullptr, nullptr, timeoutMs < 0 ? nullptr : &tv);
#else
        pollfd p;
        p.fd = fd;  p.events = POLLIN;  p.revents = 0;
        const int r = poll(&p, 1, timeoutMs);
#endif
        if (r == 0) {
            return 0;
        }
        if (r < 0) {
            s.lastError = lastSocketError("select/poll");
            return -1;
        }
    }

    sockaddr_in from;
    socklen_t_  fromLen = sizeof from;
    const int n = static_cast<int>(recvfrom(fd, static_cast<char*>(buffer),
                                            static_cast<int>(capacity), 0,
                                            reinterpret_cast<sockaddr*>(&from), &fromLen));
    if (n < 0) {
        if (wouldBlock()) {
            return 0;
        }
#if defined(_WIN32)
        // A datagram larger than the buffer: report it as truncated data.
        if (WSAGetLastError() == WSAEMSGSIZE) {
            return static_cast<int>(capacity);
        }
#endif
        s.lastError = lastSocketError("recvfrom()");
        return -1;
    }
    if (fromAddr != nullptr) {
        char ip[INET_ADDRSTRLEN] = "?";
        inet_ntop(AF_INET, &from.sin_addr, ip, sizeof ip);
        *fromAddr = std::string(ip) + ":" + std::to_string(ntohs(from.sin_port));
    }
    return n;
}

void udpClose(UdpSocket& s)
{
    if (s.handle != UdpSocket().handle) {
        closeSock(sockOf(s));
        s.handle = UdpSocket().handle;
#if defined(_WIN32)
        if (g_wsaUsers > 0 && --g_wsaUsers == 0) {
            WSACleanup();
        }
#endif
    }
    s.hasRemote = false;
}

bool udpParseHostPort(const std::string& text, std::string& host, std::uint16_t& port)
{
    const std::size_t colon = text.rfind(':');
    if (colon == std::string::npos || colon + 1 >= text.size()) {
        return false;
    }
    char* end = nullptr;
    const unsigned long p = std::strtoul(text.c_str() + colon + 1, &end, 10);
    if (*end != '\0' || p == 0 || p > 65535) {
        return false;
    }
    host = colon == 0 ? std::string("127.0.0.1") : text.substr(0, colon);
    port = static_cast<std::uint16_t>(p);
    return true;
}
