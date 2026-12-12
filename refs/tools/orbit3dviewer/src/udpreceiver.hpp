// udpreceiver.hpp - receives cse telemetry packets (telemetry.hpp) on a
// background thread, so no datagram is lost while the GUI renders.
//
//   UdpReceiver rx;
//   rx.start(5005);
//   std::vector<telemetry::AttitudePacket> pkts;
//   rx.take(pkts);              // from the GUI thread, e.g. every frame
#ifndef ORBIT3D_UDPRECEIVER_HPP
#define ORBIT3D_UDPRECEIVER_HPP

#include "telemetry.hpp"   // refs/sim/cse

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class UdpReceiver {
public:
    ~UdpReceiver() { stop(); }

    // Binds the local UDP port and starts the thread. Returns false with error().
    bool start(std::uint16_t port);
    void stop();

    // Moves the packets received since the last call into `out` (appended, in order).
    void take(std::vector<telemetry::AttitudePacket>& out);

    std::uint16_t port() const        { return port_; }
    unsigned long long valid() const  { return valid_; }    // accepted packets
    unsigned long long invalid() const { return invalid_; } // wrong magic/version/size
    std::string error() const;

private:
    void run();

    UdpSocket sock_;
    std::uint16_t port_ = 0;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<unsigned long long> valid_{0}, invalid_{0};
    mutable std::mutex mutex_;
    std::vector<telemetry::AttitudePacket> queue_;
    std::string error_;
};

#endif  // ORBIT3D_UDPRECEIVER_HPP
