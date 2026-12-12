// udpreceiver.cpp - see udpreceiver.hpp.
#include "udpreceiver.hpp"

#include <cstring>

bool UdpReceiver::start(std::uint16_t port)
{
    stop();
    if (!udpInit(sock_, nullptr, 0, port)) {
        std::lock_guard<std::mutex> lock(mutex_);
        error_ = sock_.lastError;
        return false;
    }
    port_ = port;
    running_ = true;
    thread_ = std::thread(&UdpReceiver::run, this);
    return true;
}

void UdpReceiver::stop()
{
    running_ = false;
    if (thread_.joinable()) thread_.join();
    udpClose(sock_);
}

void UdpReceiver::take(std::vector<telemetry::AttitudePacket>& out)
{
    std::lock_guard<std::mutex> lock(mutex_);
    out.insert(out.end(), queue_.begin(), queue_.end());
    queue_.clear();
}

std::string UdpReceiver::error() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return error_;
}

void UdpReceiver::run()
{
    unsigned char buf[2048];
    while (running_) {
        // Short timeout so stop() returns quickly.
        const int n = udpReceive(sock_, buf, sizeof buf, 100);
        if (n < 0) {
            std::lock_guard<std::mutex> lock(mutex_);
            error_ = sock_.lastError;
            continue;
        }
        if (n == 0) continue;

        telemetry::AttitudePacket p;
        if (n != static_cast<int>(sizeof p)) { ++invalid_; continue; }
        std::memcpy(&p, buf, sizeof p);
        if (p.magic != telemetry::kMagic || p.version != telemetry::kVersion ||
            p.size != sizeof p) {
            ++invalid_;
            continue;
        }
        ++valid_;
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.size() < 100000) queue_.push_back(p);   // GUI stalled: drop the excess
    }
}
