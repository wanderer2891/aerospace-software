// state_hash.cpp - see state_hash.hpp.

#include "state_hash.hpp"
#include "model_binding.hpp"

#include <new>

namespace state_hash {

std::uint64_t modelHash()
{
    // Time first, so two states that only differ in time still differ.
    const double t = rtmGetT(MODEL_RTM);
    std::uint64_t h = fnv1a(&t, sizeof t);
    // The three global structs of a GRT model. They are plain data (no
    // pointers, checked in cubesat_adcs.h), and <model>_initialize() memsets
    // them, so struct padding is 0 and cannot make two equal states differ.
    h = fnv1a(&MODEL_B,  sizeof MODEL_B,  h);   // block outputs (the buses)
    h = fnv1a(&MODEL_DW, sizeof MODEL_DW, h);   // discrete states, RNG seeds
#if defined(NCSTATES) && NCSTATES > 0
    h = fnv1a(&MODEL_X,  sizeof MODEL_X,  h);   // integrator states
#endif
    return h;
}

bool Recorder::init(unsigned every, std::size_t capacity)
{
    delete[] recs_;
    recs_ = nullptr;
    every_ = every;
    size_ = 0;
    dropped_ = 0;
    capacity_ = every > 0 ? capacity : 0;
    if (capacity_ > 0) {
        recs_ = new (std::nothrow) Record[capacity_];   // before the loop starts
        if (recs_ == nullptr) {
            return false;
        }
    }
    return true;
}

Recorder::~Recorder()
{
    delete[] recs_;
}

void Recorder::onStep(unsigned long long step, double t)
{
    // Hash the state *after* step k, at k = N-1, 2N-1, ... so "every 100"
    // means after 100, 200, ... steps.
    if (every_ == 0 || (step + 1) % every_ != 0) {
        return;
    }
    record(step, t);
}

void Recorder::record(unsigned long long step, double t)
{
    last_.step = step;
    last_.t    = t;
    last_.hash = modelHash();
    if (size_ < capacity_) {
        recs_[size_++] = last_;
    } else {
        ++dropped_;   // fixed memory: no realloc in the loop
    }
}

bool Recorder::writeCsv(const std::string& path, const char* header) const
{
    std::FILE* f = std::fopen(path.c_str(), "w");
    if (f == nullptr) {
        std::fprintf(stderr, "state_hash: cannot write %s\n", path.c_str());
        return false;
    }
    std::fprintf(f, "# %s\n", header);
    std::fprintf(f, "step,t_s,hash\n");
    for (std::size_t i = 0; i < size_; ++i) {
        std::fprintf(f, "%llu,%.6f,%016llx\n", recs_[i].step, recs_[i].t,
                     static_cast<unsigned long long>(recs_[i].hash));
    }
    std::fclose(f);
    return true;
}

}  // namespace state_hash
