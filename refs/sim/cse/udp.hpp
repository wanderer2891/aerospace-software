// udp.hpp - minimal UDP sockets for the cse harness (Windows Winsock2 / POSIX).
//
//   UdpSocket s;
//   udpInit(s, "127.0.0.1", 5005);          // sender: default destination
//   udpSend(s, &packet, sizeof packet);
//
//   UdpSocket r;
//   udpInit(r, nullptr, 0, 5005);           // receiver: bind local port 5005
//   int n = udpReceive(r, buf, sizeof buf, 100);   // wait up to 100 ms
//
// Sockets are non-blocking: udpSend never stalls the real-time loop (a full
// send buffer drops the datagram and returns -1), and udpReceive only waits
// as long as its timeout.
#ifndef CSE_UDP_HPP
#define CSE_UDP_HPP

#include <cstddef>
#include <cstdint>
#include <string>

struct UdpSocket {
#if defined(_WIN32)
    std::uintptr_t handle = ~static_cast<std::uintptr_t>(0);   // SOCKET (INVALID_SOCKET)
#else
    int handle = -1;
#endif
    unsigned char remote[16] = {0};   // sockaddr_in of the default destination
    bool hasRemote = false;
    std::string lastError;
};

// Opens a UDP socket.
//   remoteHost/remotePort: default destination for udpSend (nullptr/0: none).
//                          Host is an IPv4 address or a name ("localhost").
//   localPort:             port to bind for receiving (0: any free port).
//   broadcast:             allow sending to a broadcast address.
// Returns false and fills s.lastError on failure.
bool udpInit(UdpSocket& s, const char* remoteHost, std::uint16_t remotePort,
             std::uint16_t localPort = 0, bool broadcast = false);

// Sends one datagram to the default destination. Returns bytes sent, or -1.
int udpSend(UdpSocket& s, const void* data, std::size_t size);

// Receives one datagram. timeoutMs: 0 = poll, < 0 = wait forever.
// Returns bytes received, 0 if nothing arrived in time, -1 on error.
// fromAddr (optional) gets "a.b.c.d:port" of the sender.
int udpReceive(UdpSocket& s, void* buffer, std::size_t capacity, int timeoutMs = 0,
               std::string* fromAddr = nullptr);

void udpClose(UdpSocket& s);

// "host:port" -> host, port. Returns false if the port is missing or invalid.
bool udpParseHostPort(const std::string& text, std::string& host, std::uint16_t& port);

#endif  // CSE_UDP_HPP
