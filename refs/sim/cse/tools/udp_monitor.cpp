// udp_monitor.cpp - prints the attitude packets cse sends with --udp.
//
//   build\udp_monitor [port]          (default 5005; Ctrl+C to stop)
//
// One line per packet: model time, true attitude as yaw/pitch/roll (ZYX, deg),
// the MEKF error and the tracking error (deg), the orbit (altitude km,
// latitude and longitude deg) when the model has one, and the flags. Also reports
// lost or reordered packets from the sequence numbers.
// Built by "make monitor" (it is not part of cse).

#include "../telemetry.hpp"
#include "../udp.hpp"

#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static volatile std::sig_atomic_t g_stop = 0;
extern "C" void onSigint(int) { g_stop = 1; }

static const double kRad2Deg = 180.0 / 3.14159265358979323846;

// Angle (deg) of the rotation between two unit quaternions (scalar first).
static double angleBetween(const double* a, const double* b)
{
    double dot = a[0]*b[0] + a[1]*b[1] + a[2]*b[2] + a[3]*b[3];
    dot = std::fabs(dot);
    if (dot > 1.0) dot = 1.0;
    return 2.0 * std::acos(dot) * kRad2Deg;
}

// ZYX Euler angles (deg) of q = body relative to inertial, scalar first.
static void yawPitchRoll(const double* q, double& yaw, double& pitch, double& roll)
{
    const double w = q[0], x = q[1], y = q[2], z = q[3];
    yaw   = std::atan2(2.0*(w*z + x*y), 1.0 - 2.0*(y*y + z*z)) * kRad2Deg;
    double s = 2.0*(w*y - z*x);
    if (s > 1.0) s = 1.0;
    if (s < -1.0) s = -1.0;
    pitch = std::asin(s) * kRad2Deg;
    roll  = std::atan2(2.0*(w*x + y*z), 1.0 - 2.0*(x*x + y*y)) * kRad2Deg;
}

int main(int argc, char** argv)
{
    const int port = argc > 1 ? std::atoi(argv[1]) : 5005;
    if (port <= 0 || port > 65535) {
        std::fprintf(stderr, "usage: %s [port]\n", argv[0]);
        return 2;
    }
    UdpSocket s;
    if (!udpInit(s, nullptr, 0, static_cast<std::uint16_t>(port))) {
        std::fprintf(stderr, "%s\n", s.lastError.c_str());
        return 1;
    }
    std::signal(SIGINT, onSigint);
    std::printf("Listening on UDP port %d (Ctrl+C to stop)\n", port);
    std::printf("%9s %8s %8s %8s %10s %10s %8s %8s %9s  %s\n",
                "t [s]", "yaw", "pitch", "roll", "est err", "track err",
                "alt km", "lat", "lon", "flags");

    telemetry::AttitudePacket p;
    unsigned char buf[2048];
    bool haveSeq = false;
    std::uint32_t nextSeq = 0;
    double lastT = -1.0;
    unsigned long long received = 0, lost = 0, bad = 0, crcErrors = 0, timeErrors = 0;

    while (!g_stop) {
        std::string from;
        const int n = udpReceive(s, buf, sizeof buf, 200, &from);
        if (n == 0) {
            continue;
        }
        if (n < 0) {
            std::fprintf(stderr, "%s\n", s.lastError.c_str());
            break;
        }
        const telemetry::Check c = telemetry::check(buf, static_cast<std::size_t>(n), p);
        if (c == telemetry::Check::BadCrc) {
            ++crcErrors;
            std::printf("  (CRC error, packet dropped)\n");
            continue;
        }
        if (c != telemetry::Check::Ok) {
            ++bad;
            continue;
        }
        ++received;
        // Sim time must move forward: a packet older than the last one is a
        // reorder or a sim restart, not new data.
        if (p.t <= lastT) {
            ++timeErrors;
            std::printf("  (sim time went back %.3f -> %.3f s)\n", lastT, p.t);
        }
        lastT = p.t;
        if (haveSeq && p.seq != nextSeq) {
            if (p.seq > nextSeq) lost += p.seq - nextSeq;
            std::printf("  (sequence jump %u -> %u)\n", nextSeq, p.seq);
        }
        haveSeq = true;
        nextSeq = p.seq + 1;

        double yaw, pitch, roll;
        yawPitchRoll(p.q_true, yaw, pitch, roll);
        const bool orbit = (p.flags & telemetry::kFlagOrbit) != 0;
        std::printf("%9.2f %8.3f %8.3f %8.3f %10.5f %10.5f ",
                    p.t, yaw, pitch, roll,
                    angleBetween(p.q_true, p.q_est), angleBetween(p.q_true, p.q_ref));
        if (orbit) {
            std::printf("%8.2f %8.3f %9.3f ", p.alt / 1e3, p.lat * kRad2Deg, p.lon * kRad2Deg);
        } else {
            std::printf("%8s %8s %9s ", "-", "-", "-");
        }
        std::printf(" %s%s\n",
                    (p.flags & telemetry::kFlagStValid) ? "ST " : "",
                    (p.flags & (telemetry::kFlagSatX | telemetry::kFlagSatY |
                                telemetry::kFlagSatZ)) ? "SAT" : "");
        std::fflush(stdout);
    }
    std::printf("\n%llu packets, %llu lost, %llu CRC errors, %llu time reversals, %llu malformed\n",
                received, lost, crcErrors, timeErrors, bad);
    udpClose(s);
    return 0;
}
