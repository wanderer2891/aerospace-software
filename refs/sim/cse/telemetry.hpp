// telemetry.hpp - attitude telemetry sent by cse over UDP, one datagram per send.
//
// Wire format: little-endian (x86 on both ends), no padding, 272 bytes.
// Receivers check magic, version and size before using a packet.
// Version 2 adds the orbit (BUS_OrbitState). With a model that has no Orbit
// subsystem yet, the orbit fields are 0 and kFlagOrbit is clear.
#ifndef CSE_TELEMETRY_HPP
#define CSE_TELEMETRY_HPP

#include <cstdint>
#include <string>

#include "udp.hpp"

namespace telemetry {

const std::uint32_t kMagic   = 0x54415343u;   // bytes "CSAT"
const std::uint16_t kVersion = 2;

// flags bits
const std::uint32_t kFlagStValid = 1u << 0;   // stMeas.valid
const std::uint32_t kFlagSatX    = 1u << 1;   // ctrlCmd.sat[0..2]
const std::uint32_t kFlagSatY    = 1u << 2;
const std::uint32_t kFlagSatZ    = 1u << 3;
const std::uint32_t kFlagOrbit   = 1u << 4;   // orbit fields are valid

struct AttitudePacket {
    std::uint32_t magic;       // kMagic
    std::uint16_t version;     // kVersion
    std::uint16_t size;        // sizeof(AttitudePacket)
    std::uint32_t seq;         // packet counter, from 0
    std::uint32_t flags;       // kFlag* bits
    double t;                  // model time, s
    double q_true[4];          // true attitude, body rel. inertial, scalar first
    double w_true[3];          // true body rate, rad/s
    double q_est[4];           // MEKF estimate, scalar first
    double q_ref[4];           // guidance reference, scalar first
    double u_cmd[3];           // commanded torque, N m
    double h_wheel[3];         // wheel momentum, N m s
    // --- version 2: orbit (orbitState) ---
    double r_eci[3];           // position, ECI (= inertial frame I), m
    double v_eci[3];           // velocity, ECI, m/s
    double alt;                // altitude above R_E, m
    double lat;                // geocentric latitude, rad
    double lon;                // longitude, rad (-pi..pi)
    double era;                // Earth rotation angle (Greenwich from X_I), rad
};
static_assert(sizeof(AttitudePacket) == 272, "AttitudePacket layout changed");

// Fills AttitudePacket from the model through matlab_api names and sends it.
class Sender {
public:
    // host:port destination; sends every `every`-th call of onStep().
    // Needs matlab_api::init() first. Returns false (with error()) on failure.
    bool init(const std::string& host, std::uint16_t port, unsigned every = 1);
    // Called by the scheduler after each model step; t = model time of that step.
    void onStep(double t);
    void close();

    unsigned long long sent() const    { return sent_; }
    unsigned long long dropped() const { return dropped_; }
    const std::string& error() const   { return error_; }

private:
    UdpSocket sock_;
    unsigned  every_ = 1;
    unsigned  count_ = 0;
    std::uint32_t seq_ = 0;
    unsigned long long sent_ = 0, dropped_ = 0;
    std::string error_;
};

}  // namespace telemetry

#endif  // CSE_TELEMETRY_HPP
