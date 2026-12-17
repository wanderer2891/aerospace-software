// state_hash.cpp - see state_hash.hpp.

#include "state_hash.hpp"
#include "model_binding.hpp"
#include "matlab_api.hpp"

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

bool DetailRecorder::init(std::size_t capacity)
{
    items_.clear();
    Item b  = { "@B",  "struct", MODEL_NAME "_B (all block outputs)",  &MODEL_B,  sizeof MODEL_B };
    Item dw = { "@DW", "struct", MODEL_NAME "_DW (discrete states / RNG state)", &MODEL_DW, sizeof MODEL_DW };
    items_.push_back(b);
    items_.push_back(dw);
#if defined(NCSTATES) && NCSTATES > 0
    Item x  = { "@X",  "struct", MODEL_NAME "_X (continuous states)", &MODEL_X,  sizeof MODEL_X };
    items_.push_back(x);
#endif
    const matlab_api::Kind kinds[] = {
        matlab_api::Kind::Signal, matlab_api::Kind::RootInput, matlab_api::Kind::RootOutput,
        matlab_api::Kind::State, matlab_api::Kind::BlockParameter, matlab_api::Kind::ModelParameter
    };
    for (std::size_t k = 0; k < sizeof kinds / sizeof kinds[0]; ++k) {
        const std::vector<const matlab_api::Variable*> vars = matlab_api::leaves(kinds[k]);
        for (std::size_t i = 0; i < vars.size(); ++i) {
            const matlab_api::Variable* v = vars[i];
            if (v->address == nullptr) continue;
            Item it = { v->name, matlab_api::kindName(v->kind), v->blockPath,
                        v->address, v->elementSize * v->numel };
            items_.push_back(it);
        }
    }
    capacity_ = capacity;
    size_ = 0;
    try {
        steps_.assign(capacity_, 0);
        times_.assign(capacity_, 0.0);
        hashes_.assign(capacity_ * items_.size(), 0);   // before the loop starts
    } catch (const std::bad_alloc&) {
        capacity_ = 0;
        return false;
    }
    return true;
}

void DetailRecorder::record(unsigned long long step, double t)
{
    if (size_ >= capacity_) {
        return;   // fixed memory: no realloc in the loop
    }
    steps_[size_] = step;
    times_[size_] = t;
    std::uint64_t* row = &hashes_[size_ * items_.size()];
    for (std::size_t i = 0; i < items_.size(); ++i) {
        row[i] = fnv1a(items_[i].address, items_[i].bytes);
    }
    ++size_;
}

bool DetailRecorder::writeCsv(const std::string& path, const char* header) const
{
    std::FILE* f = std::fopen(path.c_str(), "w");
    if (f == nullptr) {
        std::fprintf(stderr, "state_hash: cannot write %s\n", path.c_str());
        return false;
    }
    std::fprintf(f, "# %s\n", header);
    std::fprintf(f, "step,t_s,name,kind,block,hash\n");
    for (std::size_t r = 0; r < size_; ++r) {
        const std::uint64_t* row = &hashes_[r * items_.size()];
        for (std::size_t i = 0; i < items_.size(); ++i) {
            char step[24];
            if (steps_[r] == kInitStep) std::snprintf(step, sizeof step, "-1");
            else std::snprintf(step, sizeof step, "%llu", steps_[r]);
            std::fprintf(f, "%s,%.6f,%s,%s,%s,%016llx\n", step, times_[r],
                         items_[i].name.c_str(), items_[i].kind.c_str(), items_[i].block.c_str(),
                         static_cast<unsigned long long>(row[i]));
        }
    }
    std::fclose(f);
    return true;
}

}  // namespace state_hash
