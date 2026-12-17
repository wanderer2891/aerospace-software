// telemetry.cpp - see telemetry.hpp.

#include "telemetry.hpp"
#include "matlab_api.hpp"

#include <cstdio>
#include <cstring>

namespace telemetry {

namespace {

// The model variables that go into the packet, resolved once by name.
struct Field {
    const char*     name;
    double*         (*dst)(AttitudePacket&);
    std::size_t     count;
    matlab_api::Ref ref;
};

double* pQTrue(AttitudePacket& p)  { return p.q_true; }
double* pWTrue(AttitudePacket& p)  { return p.w_true; }
double* pQEst(AttitudePacket& p)   { return p.q_est; }
double* pQRef(AttitudePacket& p)   { return p.q_ref; }
double* pUCmd(AttitudePacket& p)   { return p.u_cmd; }
double* pHWheel(AttitudePacket& p) { return p.h_wheel; }
double* pREci(AttitudePacket& p)   { return p.r_eci; }
double* pVEci(AttitudePacket& p)   { return p.v_eci; }
double* pAlt(AttitudePacket& p)    { return &p.alt; }
double* pLat(AttitudePacket& p)    { return &p.lat; }
double* pLon(AttitudePacket& p)    { return &p.lon; }
double* pEra(AttitudePacket& p)    { return &p.era; }

Field g_fields[] = {
    { "plantState.q_true",  pQTrue,  4, matlab_api::Ref() },
    { "plantState.w_true",  pWTrue,  3, matlab_api::Ref() },
    { "nav.q_est",          pQEst,   4, matlab_api::Ref() },
    { "ref.q_ref",          pQRef,   4, matlab_api::Ref() },
    { "ctrlCmd.u_cmd",      pUCmd,   3, matlab_api::Ref() },
    { "plantState.h_wheel", pHWheel, 3, matlab_api::Ref() },
};
const std::size_t kNumFields = sizeof g_fields / sizeof g_fields[0];

// Orbit fields: optional, all or nothing (a model without the Orbit
// subsystem still sends attitude).
Field g_orbit[] = {
    { "orbitState.r_eci", pREci, 3, matlab_api::Ref() },
    { "orbitState.v_eci", pVEci, 3, matlab_api::Ref() },
    { "orbitState.alt",   pAlt,  1, matlab_api::Ref() },
    { "orbitState.lat",   pLat,  1, matlab_api::Ref() },
    { "orbitState.lon",   pLon,  1, matlab_api::Ref() },
    { "orbitState.era",   pEra,  1, matlab_api::Ref() },
};
const std::size_t kNumOrbit = sizeof g_orbit / sizeof g_orbit[0];
bool g_haveOrbit = false;

void copyFields(Field* f, std::size_t n, AttitudePacket& p)
{
    for (std::size_t i = 0; i < n; ++i) {
        double* dst = f[i].dst(p);
        for (std::size_t k = 0; k < f[i].count; ++k) {
            dst[k] = matlab_api::read(f[i].ref, k);
        }
    }
}

matlab_api::Ref g_valid;   // stMeas.valid
matlab_api::Ref g_sat;     // ctrlCmd.sat

}  // namespace

bool Sender::init(const std::string& host, std::uint16_t port, unsigned every)
{
    error_.clear();
    every_ = every > 0 ? every : 1;
    count_ = 0;
    seq_   = 0;
    sent_  = dropped_ = 0;

    for (std::size_t i = 0; i < kNumFields; ++i) {
        std::string err;
        if (!matlab_api::resolve(g_fields[i].name, g_fields[i].ref, &err)) {
            error_ = "telemetry: " + err;
            return false;
        }
        if (g_fields[i].ref.count != g_fields[i].count) {
            error_ = std::string("telemetry: ") + g_fields[i].name + " has " +
                     std::to_string(g_fields[i].ref.count) + " elements, expected " +
                     std::to_string(g_fields[i].count);
            return false;
        }
    }
    g_haveOrbit = true;
    for (std::size_t i = 0; i < kNumOrbit; ++i) {
        if (!matlab_api::resolve(g_orbit[i].name, g_orbit[i].ref) ||
            g_orbit[i].ref.count != g_orbit[i].count) {
            g_haveOrbit = false;
        }
    }
    if (!g_haveOrbit) {
        std::printf("telemetry: no orbitState in the model, orbit fields will be 0\n");
    }
    // Flags are optional: missing ones just stay 0.
    matlab_api::resolve("stMeas.valid", g_valid);
    matlab_api::resolve("ctrlCmd.sat",  g_sat);

    if (!udpInit(sock_, host.c_str(), port)) {
        error_ = "telemetry: " + sock_.lastError;
        return false;
    }
    std::printf("telemetry: sending %u-byte attitude packets to %s:%u every %u step(s)\n",
                static_cast<unsigned>(sizeof(AttitudePacket)), host.c_str(),
                static_cast<unsigned>(port), every_);
    return true;
}

void Sender::onStep(double t)
{
    if (++count_ < every_) {
        return;
    }
    count_ = 0;

    AttitudePacket p;
    std::memset(&p, 0, sizeof p);
    // seq counts packets *built*, not packets sent: a send that fails still
    // uses its number, so the receiver sees the gap and counts it as lost.
    p.seq     = seq_++;
    p.t       = t;
    copyFields(g_fields, kNumFields, p);
    if (g_haveOrbit) {
        copyFields(g_orbit, kNumOrbit, p);
        p.flags |= kFlagOrbit;
    }
    if (g_valid.var != nullptr && matlab_api::read(g_valid) != 0.0) {
        p.flags |= kFlagStValid;
    }
    for (std::size_t k = 0; g_sat.var != nullptr && k < 3 && k < g_sat.count; ++k) {
        if (matlab_api::read(g_sat, k) != 0.0) {
            p.flags |= (kFlagSatX << k);
        }
    }

    seal(p);   // header + CRC, last
    if (udpSend(sock_, &p, sizeof p) == static_cast<int>(sizeof p)) {
        ++sent_;
    } else {
        ++dropped_;   // non-blocking: never stalls the loop
    }
}

void Sender::close()
{
    udpClose(sock_);
}

}  // namespace telemetry
