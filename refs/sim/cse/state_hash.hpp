// state_hash.hpp - a fingerprint of the whole simulation state, every N steps.
//
// WHY: "the run is deterministic" is a claim you can only trust if you can
// check it cheaply. Hashing every byte of the model's state (block outputs B,
// discrete states / RNG seeds DW, continuous states X, and the model time) at
// fixed steps gives a short list of 64-bit numbers per run. Two runs with the
// same binary, inputs and seed must give the same list; the first step where
// they differ tells you *when* the runs diverged, without logging gigabytes.
// Flight-software equivalent: the lockstep / cross-channel compare that
// redundant flight computers do on a state checksum each frame, and the
// "golden run" regression of a HIL bench.
//
// Bit-exact on purpose: FNV-1a over raw bytes, so 0.0 vs -0.0 or a last-bit
// rounding difference counts as a difference. That is what you want for
// "same build, same machine"; across compilers or CPUs expect differences in
// libm and in floating-point contraction (see the README).
//
// No heap after init(): the records live in a fixed array sized up front, so
// record() is safe to call from the real-time loop.
#ifndef CSE_STATE_HASH_HPP
#define CSE_STATE_HASH_HPP

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace state_hash {

// FNV-1a 64-bit. Simple, no tables, stable across platforms; not
// cryptographic (it only has to detect accidental differences).
inline std::uint64_t fnv1a(const void* data, std::size_t n,
                           std::uint64_t h = 1469598103934665603ULL)
{
    const unsigned char* p = static_cast<const unsigned char*>(data);
    for (std::size_t i = 0; i < n; ++i) {
        h ^= p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

// Hash of the model's current state (time, B, DW, X).
std::uint64_t modelHash();

struct Record {
    unsigned long long step;
    double             t;
    std::uint64_t      hash;
};

class Recorder {
public:
    // every: hash after every N-th step (0 = off). capacity: records kept;
    // further ones only update last(). Allocates here, never in record().
    bool init(unsigned every, std::size_t capacity);
    ~Recorder();

    // Call after each model step (step = 0-based index of the step just run);
    // records when step + 1 is a multiple of `every`.
    void onStep(unsigned long long step, double t);
    // Records now (the caller decides the rate, e.g. a scheduler task).
    void record(unsigned long long step, double t);

    unsigned every() const          { return every_; }
    std::size_t size() const        { return size_; }
    const Record& last() const      { return last_; }
    unsigned long long dropped() const { return dropped_; }

    // CSV "step,t,hash": no wall-clock data, so two runs can be compared
    // byte for byte (fc /b, cmp, diff).
    bool writeCsv(const std::string& path, const char* header) const;

private:
    Record*     recs_     = nullptr;
    std::size_t capacity_ = 0;
    std::size_t size_     = 0;
    unsigned    every_    = 0;
    unsigned long long dropped_ = 0;
    Record      last_     = Record();
};

// Per-variable hashes, to trace a divergence back to a signal, a state, a
// parameter and the model block that owns it (--hash-detail).
//
// WHY: the whole-state hash says *when* two runs diverge, not *where*. This
// keeps, at every checkpoint, one hash per variable the C API exposes
// (signals and bus members, states, model and block parameters) plus one
// per global struct (@B block outputs, @DW discrete states / RNG state,
// @X continuous states). Comparing two such files (tools/hash_trace.sh)
// gives the first checkpoint where each variable differs, in the order the
// difference spread through the model, and the block path of each one.
//
// Coverage: @B, @DW and @X cover the whole state; the named rows cover what
// the C API exposes (test points, states, tunable parameters). A difference
// seen only in @B or @DW is in a signal that is not a test point: make it one
// in the model to see it by name.
//
// Same rules as Recorder: allocates in init() only, record() is safe in the loop.
// Step number of a checkpoint taken before the first step (written as -1).
const unsigned long long kInitStep = ~0ULL;

class DetailRecorder {
public:
    // capacity: checkpoints kept. Needs matlab_api::init() first.
    bool init(std::size_t capacity);

    void record(unsigned long long step, double t);

    std::size_t numVariables() const { return items_.size(); }
    std::size_t size() const         { return size_; }

    // Long CSV "step,t_s,name,kind,block,hash", one row per variable per
    // checkpoint; like the whole-state log, no wall-clock data.
    bool writeCsv(const std::string& path, const char* header) const;

private:
    struct Item {
        std::string name;    // C API name, or @B / @DW / @X
        std::string kind;    // signal, state, block param, ...
        std::string block;   // owning block path ("" for model parameters)
        const void* address;
        std::size_t bytes;
    };
    std::vector<Item>               items_;
    std::vector<unsigned long long> steps_;
    std::vector<double>             times_;
    std::vector<std::uint64_t>      hashes_;   // capacity x items, row-major
    std::size_t capacity_ = 0;
    std::size_t size_     = 0;
};

}  // namespace state_hash

#endif  // CSE_STATE_HASH_HPP
