// test_telemetry.cpp - unit test of the telemetry packet's integrity fields.
//
//   - crc16 matches the published check value of CRC-16/CCITT-FALSE
//   - a sealed packet passes check()
//   - every single-bit flip anywhere in the packet, CRC field included, is
//     refused (the CRC is the last field and covers everything before it)
//   - a truncated packet is refused
// No model, no sockets: header-only, runs in milliseconds.
#include "../telemetry.hpp"

#include <cstdio>
#include <cstring>

int main()
{
    int failures = 0;
#define EXPECT(cond, what) \
    do { if (!(cond)) { std::printf("FAIL: %s\n", what); ++failures; } } while (0)

    EXPECT(telemetry::crc16("123456789", 9) == 0x29B1u, "crc16(\"123456789\") != 0x29B1");
    EXPECT(sizeof(telemetry::AttitudePacket) == 280, "packet size");

    telemetry::AttitudePacket p;
    std::memset(&p, 0, sizeof p);
    p.seq = 42;
    p.t   = 123.45;
    p.q_true[0] = 1.0;
    p.alt = 500e3;
    telemetry::seal(p);

    telemetry::AttitudePacket out;
    EXPECT(telemetry::check(&p, sizeof p, out) == telemetry::Check::Ok, "sealed packet refused");
    EXPECT(out.seq == 42 && out.t == 123.45, "fields changed by check()");

    unsigned undetected = 0;
    unsigned char buf[sizeof p];
    for (std::size_t bit = 0; bit < 8 * sizeof p; ++bit) {
        std::memcpy(buf, &p, sizeof p);
        buf[bit / 8] ^= static_cast<unsigned char>(1u << (bit % 8));
        if (telemetry::check(buf, sizeof buf, out) == telemetry::Check::Ok) {
            ++undetected;
        }
    }
    EXPECT(undetected == 0, "a single-bit error went undetected");

    EXPECT(telemetry::check(&p, sizeof p - 1, out) == telemetry::Check::BadLength,
           "truncated packet accepted");

    if (failures == 0) {
        std::printf("PASS: CRC-16 check value 0x29B1, %u single-bit errors all detected, "
                    "truncation detected.\n", static_cast<unsigned>(8 * sizeof p));
    }
    return failures == 0 ? 0 : 1;
}
