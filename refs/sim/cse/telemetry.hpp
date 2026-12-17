// telemetry.hpp - attitude telemetry sent by cse over UDP, one datagram per send.
//
// Wire format: little-endian (x86 on both ends), no padding, 280 bytes.
// Receivers check magic, version, size and CRC before using a packet
// (telemetry::valid()).
// Version 2 adds the orbit (BUS_OrbitState). With a model that has no Orbit
// subsystem yet, the orbit fields are 0 and kFlagOrbit is clear.
// Version 3 adds a CRC-16 at the end (see crc16()).
//
// What each integrity field answers, and its flight equivalent (CCSDS 133.0
// Space Packet / 132.0 TM frames):
//   seq   "did I lose or reorder packets?"   -> packet sequence count
//   t     "when, in sim time, is this from?" -> secondary-header time code
//   crc   "is this packet corrupted?"        -> frame error control field
// UDP has its own checksum, but it can be off (IPv4), it is end-to-end only
// for one hop, and it says nothing about the sender's buffer: the CRC is the
// application's own proof that what it decodes is what was sent.
#ifndef CSE_TELEMETRY_HPP
#define CSE_TELEMETRY_HPP

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include "udp.hpp"

namespace telemetry {

const std::uint32_t kMagic   = 0x54415343u;   // bytes "CSAT"
const std::uint16_t kVersion = 3;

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
    // --- version 3: integrity ---
    std::uint32_t spare32;     // 0 (explicit, so there is no hidden padding)
    std::uint16_t spare16;     // 0
    std::uint16_t crc;         // CRC-16/CCITT-FALSE of every byte before it; last,
                               // like the CCSDS frame error control field
};
static_assert(sizeof(AttitudePacket) == 280, "AttitudePacket layout changed");

// CRC-16/CCITT-FALSE: polynomial 0x1021, init 0xFFFF, no reflection, no final
// XOR; crc16("123456789") = 0x29B1. The same CRC as the CCSDS TC/TM frame
// error control field. Why a CRC and not a sum: it catches every 1- and
// 2-bit error and every burst up to 16 bits in packets this size.
// Bitwise (no table): ~2 us for 272 bytes, small next to the 50 ms frame,
// and nothing to initialize or allocate.
inline std::uint16_t crc16(const void* data, std::size_t n, std::uint16_t crc = 0xFFFFu)
{
    const unsigned char* p = static_cast<const unsigned char*>(data);
    for (std::size_t i = 0; i < n; ++i) {
        crc = static_cast<std::uint16_t>(crc ^ (static_cast<std::uint16_t>(p[i]) << 8));
        for (int b = 0; b < 8; ++b) {
            crc = static_cast<std::uint16_t>((crc & 0x8000u) ? (crc << 1) ^ 0x1021u : (crc << 1));
        }
    }
    return crc;
}

// Bytes covered by the CRC: everything before the crc field (278 bytes).
const std::size_t kCrcSpan = offsetof(AttitudePacket, crc);

// Sender side: fills the header fields that every sender must get right and
// computes the CRC last (any change to the packet after this invalidates it).
inline void seal(AttitudePacket& p)
{
    p.magic   = kMagic;
    p.version = kVersion;
    p.size    = static_cast<std::uint16_t>(sizeof p);
    p.spare16 = 0;
    p.spare32 = 0;
    p.crc     = crc16(&p, kCrcSpan);
}

// Receiver side: the order of the checks says why a packet was refused.
enum class Check { Ok, BadLength, BadMagic, BadVersion, BadCrc };

inline Check check(const void* data, std::size_t n, AttitudePacket& out)
{
    if (n != sizeof(AttitudePacket)) return Check::BadLength;
    std::memcpy(&out, data, sizeof out);
    if (out.magic != kMagic)                                  return Check::BadMagic;
    if (out.version != kVersion || out.size != sizeof out)    return Check::BadVersion;
    if (out.crc != crc16(&out, kCrcSpan))                     return Check::BadCrc;
    return Check::Ok;
}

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
