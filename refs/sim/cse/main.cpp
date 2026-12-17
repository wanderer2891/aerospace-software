// main.cpp - cse harness for the GRT code generated from the model named by
// -DMODEL (cubesat_adcs today; see model_binding.hpp).
//
//   1. <model>_initialize()
//   2. matlab_api::init(): name -> address table from the C API
//   3. scheduler(): steps the model in quasi real time, logs overruns,
//      and (with --udp) sends attitude telemetry after the steps
//   4. <model>_terminate()
//
// Usage:  cse [--stop <s>] [--speed <x>] [--catchup] [--max-catchup <n>]
//             [--overrun-log <file>] [--timing-log <file>] [--no-priority]
//             [--list] [--watch <name,name,...>] [--udp <host:port>] [--udp-every <n>]
//             [--seed <n>] [--hash-every <n>] [--hash-log <file>] [--hash-detail <file>]
//             [--burn <us>]
//   --list             print every variable the C API exposes, then exit
//   --watch <names>    print these variables at the end of the run, e.g.
//                      plantState.q_true,nav.sig_att[2],ctrlCmd
//                      (default: every bus member)
//   --udp <host:port>  send an attitude packet (telemetry.hpp) over UDP,
//                      e.g. --udp 127.0.0.1:5005 (":5005" = localhost)
//   --udp-every <n>    send every n-th step (default 1 = 20 Hz)
//   --stop <s>         stop after model time s (default: run until Ctrl+C)
//   --speed <x>        1 = real time (default), 2 = twice as fast, 0 = no pacing
//   --catchup          after an overrun, run late steps back to back to stay
//                      locked to the wall clock (default: resync the grid)
//   --max-catchup <n>  resync anyway when more than n periods behind (default 10)
//   --overrun-log <f>  overrun CSV (default overruns.csv, "" to disable)
//   --timing-log <f>   CSV with the timing of every step (default: off)
//   --no-priority      keep the normal thread priority (Windows)
//   --seed <n>         noise seed set: adds n*1000 to every RandomNumber block's
//                      Seed parameter (0 = the model's own seeds, default)
//   --hash-every <n>   hash the model state after every n-th step (default 20
//                      = 1 s; 0 = off). See state_hash.hpp.
//   --hash-log <f>     write those hashes as CSV (step,t,hash): compare two
//                      runs with fc /b or cmp (test_determinism.bat / .sh)
//   --hash-detail <f>  also write one hash per C API variable (signals, states,
//                      parameters, with their block paths) at each of those
//                      checkpoints: compare two runs with tools/hash_trace.sh to
//                      see which variable diverged first and where it is in the
//                      model and the generated code
//   --burn <us>        add a 5 Hz "payload" task that busy-waits <us> microseconds
//                      (budget 1000 us): shows budget overruns, frame overruns
//                      and load shedding on demand
//
// Builds with MinGW 8.1 (Windows) and gcc/g++ (Linux) through the Makefile.

#include "model_binding.hpp"
#include "scheduler.hpp"
#include "matlab_api.hpp"
#include "telemetry.hpp"
#include "state_hash.hpp"

#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <cstring>
#include <string>
#include <vector>

static void usage(const char* exe)
{
    std::fprintf(stderr,
        "Usage: %s [--stop <s>] [--speed <x>] [--catchup] [--max-catchup <n>]\n"
        "          [--overrun-log <file>] [--timing-log <file>] [--no-priority]\n"
        "          [--list] [--watch <name,name,...>] [--udp <host:port>] [--udp-every <n>]\n"
        "          [--seed <n>] [--hash-every <n>] [--hash-log <file>] [--hash-detail <file>]\n"
        "          [--burn <us>]\n", exe);
}

struct Args {
    bool        list = false;
    std::string watch;   // comma-separated names; empty = every bus member
    std::string udp;     // host:port for telemetry; empty = off
    unsigned    udpEvery = 1;
    unsigned    seed = 0;        // 0 = the model's own seeds
    unsigned    hashEvery = 20;  // steps between state hashes (0 = off)
    std::string hashLog;         // CSV of the hashes; empty = off
    std::string hashDetail;      // CSV of per-variable hashes; empty = off
    double      burnUs = 0.0;    // > 0: add the synthetic 5 Hz load task
};

// Returns false (after printing why) on a bad command line.
static bool parseArgs(int argc, char** argv, SchedulerOptions& opts, Args& args)
{
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        const bool  hasValue = (i + 1 < argc);
        if (std::strcmp(a, "--stop") == 0 && hasValue) {
            opts.stopTime = std::atof(argv[++i]);
        } else if (std::strcmp(a, "--speed") == 0 && hasValue) {
            opts.speed = std::atof(argv[++i]);
        } else if (std::strcmp(a, "--catchup") == 0) {
            opts.policy = OverrunPolicy::CatchUp;
        } else if (std::strcmp(a, "--max-catchup") == 0 && hasValue) {
            opts.maxCatchUpSteps = static_cast<unsigned>(std::atoi(argv[++i]));
        } else if (std::strcmp(a, "--overrun-log") == 0 && hasValue) {
            opts.overrunLogPath = argv[++i];
        } else if (std::strcmp(a, "--timing-log") == 0 && hasValue) {
            opts.timingLogPath = argv[++i];
        } else if (std::strcmp(a, "--no-priority") == 0) {
            opts.raisePriority = false;
        } else if (std::strcmp(a, "--list") == 0) {
            args.list = true;
        } else if (std::strcmp(a, "--watch") == 0 && hasValue) {
            args.watch = argv[++i];
        } else if (std::strcmp(a, "--udp") == 0 && hasValue) {
            args.udp = argv[++i];
        } else if (std::strcmp(a, "--udp-every") == 0 && hasValue) {
            args.udpEvery = static_cast<unsigned>(std::atoi(argv[++i]));
        } else if (std::strcmp(a, "--seed") == 0 && hasValue) {
            args.seed = static_cast<unsigned>(std::strtoul(argv[++i], nullptr, 10));
        } else if (std::strcmp(a, "--hash-every") == 0 && hasValue) {
            args.hashEvery = static_cast<unsigned>(std::atoi(argv[++i]));
        } else if (std::strcmp(a, "--hash-log") == 0 && hasValue) {
            args.hashLog = argv[++i];
        } else if (std::strcmp(a, "--hash-detail") == 0 && hasValue) {
            args.hashDetail = argv[++i];
        } else if (std::strcmp(a, "--burn") == 0 && hasValue) {
            args.burnUs = std::atof(argv[++i]);
        } else {
            std::fprintf(stderr, "Unknown or incomplete option: %s\n", a);
            usage(argv[0]);
            return false;
        }
    }
    return true;
}

// Names to print at the end: the --watch list, or every bus member signal.
static std::vector<std::string> watchList(const std::string& csv)
{
    std::vector<std::string> names;
    if (csv.empty()) {
        const std::vector<const matlab_api::Variable*> l = matlab_api::leaves(matlab_api::Kind::Signal);
        for (std::size_t i = 0; i < l.size(); ++i) {
            if (l[i]->parent >= 0) {
                names.push_back(l[i]->name);
            }
        }
        return names;
    }
    std::size_t start = 0;
    while (start <= csv.size()) {
        const std::size_t comma = csv.find(',', start);
        const std::string n = csv.substr(start, comma == std::string::npos ? std::string::npos
                                                                           : comma - start);
        if (!n.empty()) names.push_back(n);
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    return names;
}

// --seed: one integer selects a whole set of noise seeds, so a Monte Carlo
// run is reproducible from (binary, seed) alone.
// WHY offset rather than replace: the model's seeds differ per block and per
// axis (101..106, 201..203); adding seed*1000 keeps them all distinct, and
// seed 0 is exactly the model as built. Generic: every block parameter whose
// C API name ends in "/Seed" (RandomNumber blocks), no model-specific code.
// The RNG state (DWork RandSeed) is derived from the Seed parameters inside
// <model>_initialize(), so we run initialize() again afterwards; it memsets
// every state, so the second call starts from scratch.
// RTOS equivalent: seeding is configuration loaded before the scheduler
// starts, never changed while tasks run.
static bool applySeed(unsigned seed)
{
    if (seed == 0) {
        return true;
    }
    const std::string suffix = "/Seed";
    unsigned blocks = 0;
    const std::vector<matlab_api::Variable>& vars = matlab_api::variables();
    for (std::size_t i = 0; i < vars.size(); ++i) {
        const matlab_api::Variable& v = vars[i];
        if (v.kind != matlab_api::Kind::BlockParameter || v.name.size() < suffix.size() ||
            v.name.compare(v.name.size() - suffix.size(), suffix.size(), suffix) != 0) {
            continue;
        }
        matlab_api::Ref r;
        r.var = &v;
        r.first = 0;
        r.count = v.numel;
        for (std::size_t k = 0; k < r.count; ++k) {
            matlab_api::write(r, k, matlab_api::read(r, k) + 1000.0 * seed);
        }
        ++blocks;
    }
    if (blocks == 0) {
        std::fprintf(stderr, "--seed: the model has no RandomNumber Seed parameters\n");
        return false;
    }
    MODEL_FN(initialize)();
    std::printf("seed %u: %u RandomNumber blocks reseeded (+%u)\n", seed, blocks, 1000u * seed);
    return rtmGetErrorStatus(MODEL_RTM) == NULL;
}

// --- Scheduler tasks ---------------------------------------------------------
// Plain functions + a context pointer: the scheduler's table holds no
// std::function, so building it allocates nothing and running it neither.
static void telemetryTask(void* ctx, unsigned long long, double t)
{
    static_cast<telemetry::Sender*>(ctx)->onStep(t);
}

struct HashTaskCtx {
    state_hash::Recorder*       whole;
    state_hash::DetailRecorder* detail;   // nullptr without --hash-detail
};

static void hashTask(void* ctx, unsigned long long tick, double t)
{
    HashTaskCtx* c = static_cast<HashTaskCtx*>(ctx);
    c->whole->record(tick, t);
    if (c->detail != nullptr) c->detail->record(tick, t);
}

// Stand-in for a payload or housekeeping job whose run time we control.
static void burnTask(void* ctx, unsigned long long, double)
{
    const double us = *static_cast<const double*>(ctx);
    const std::chrono::steady_clock::time_point until =
        std::chrono::steady_clock::now() + std::chrono::microseconds(static_cast<long long>(us));
    while (std::chrono::steady_clock::now() < until) {
        // busy: like a CPU-bound task, it does not yield
    }
}

int main(int argc, char** argv)
{
    SchedulerOptions opts;
    Args args;
    if (!parseArgs(argc, argv, opts, args)) {
        return 2;
    }

    MODEL_FN(initialize)();
    const char_T* err = rtmGetErrorStatus(MODEL_RTM);
    if (err != NULL) {
        std::fprintf(stderr, "%s_initialize failed: %s\n", MODEL_NAME, err);
        return 1;
    }

    // Name -> address table from the C API. The bus members found here are
    // what the logger / shared memory will record later.
    if (!matlab_api::init()) {
        return 1;
    }
    if (args.list) {
        matlab_api::printCatalog(stdout);
        MODEL_FN(terminate)();
        return 0;
    }
    if (!applySeed(args.seed)) {
        MODEL_FN(terminate)();
        return 1;
    }
    const std::size_t nSignals = matlab_api::leaves(matlab_api::Kind::Signal).size();
    std::printf("matlab_api: %lu variables, %lu signal leaves (run with --list to see them)\n",
                static_cast<unsigned long>(matlab_api::variables().size()),
                static_cast<unsigned long>(nSignals));

    // Resolve the watch list before running, so a typo fails fast.
    const std::vector<std::string> names = watchList(args.watch);
    std::vector<matlab_api::Ref> refs(names.size());
    for (std::size_t i = 0; i < names.size(); ++i) {
        std::string err;
        if (!matlab_api::resolve(names[i], refs[i], &err)) {
            std::fprintf(stderr, "--watch: %s\n", err.c_str());
            MODEL_FN(terminate)();
            return 2;
        }
    }

    // Attitude telemetry over UDP, sent from the scheduler after each step.
    telemetry::Sender tm;
    if (!args.udp.empty()) {
        std::string host;
        std::uint16_t port = 0;
        if (!udpParseHostPort(args.udp, host, port)) {
            std::fprintf(stderr, "--udp: expected host:port, got \"%s\"\n", args.udp.c_str());
            MODEL_FN(terminate)();
            return 2;
        }
        // The rate is the task's divider, so the sender itself sends every call.
        if (!tm.init(host, port, 1)) {
            std::fprintf(stderr, "%s\n", tm.error().c_str());
            MODEL_FN(terminate)();
            return 1;
        }
        // Priority 1: right after the step. Sheddable: a late packet is worth
        // less than an on-time step; the sequence number shows the gap.
        SchedulerTask t;
        t.name = "telemetry";
        t.divider = args.udpEvery > 0 ? args.udpEvery : 1;
        t.priority = 1;
        t.budgetUs = 500.0;
        t.sheddable = true;
        t.fn = telemetryTask;
        t.ctx = &tm;
        opts.addTask(t);
    }

    // State hash every N steps (recorded in memory, written after the run).
    state_hash::Recorder hashes;
    const double baseStep = MODEL_RTM->Timing.stepSize0;
    const std::size_t hashCap = (args.hashEvery == 0) ? 0 :
        (opts.stopTime > 0.0 ? static_cast<std::size_t>(opts.stopTime / baseStep) / args.hashEvery + 2
                             : 100000);
    if (!hashes.init(args.hashEvery, hashCap)) {
        std::fprintf(stderr, "state_hash: out of memory\n");
        MODEL_FN(terminate)();
        return 1;
    }
    state_hash::DetailRecorder detail;
    HashTaskCtx hashCtx = { &hashes, nullptr };
    if (!args.hashDetail.empty() && args.hashEvery > 0) {
        if (!detail.init(hashCap + 1)) {   // + the initial checkpoint
            std::fprintf(stderr, "state_hash: out of memory for --hash-detail\n");
            MODEL_FN(terminate)();
            return 1;
        }
        hashCtx.detail = &detail;
        // Checkpoint "-1": the state after initialize() and --seed, before the
        // first step, so a difference in configuration (a seed, a parameter)
        // shows up alone, before the first step spreads it.
        detail.record(state_hash::kInitStep, rtmGetT(MODEL_RTM));
        std::printf("state_hash: detail on, %lu variables per checkpoint\n",
                    static_cast<unsigned long>(detail.numVariables()));
    }
    if (args.burnUs > 0.0) {
        // Priority 2 at 5 Hz: rate-monotonic between telemetry (20 Hz) and
        // the hash (1 Hz). Budget 1 ms: --burn 1500 shows budget overruns,
        // --burn 60000 (> the 50 ms frame) shows frame overruns and shedding.
        SchedulerTask t;
        t.name = "burn";
        t.divider = static_cast<unsigned>(0.2 / baseStep + 0.5);
        t.priority = 2;
        t.budgetUs = 1000.0;
        t.sheddable = true;
        t.fn = burnTask;
        t.ctx = &args.burnUs;
        opts.addTask(t);
    }
    if (args.hashEvery > 0) {
        // Lowest priority but never shed: a missing hash would make two runs
        // look different when they are not. Offset so it runs after steps
        // N, 2N, ... (tick N-1, 2N-1, ...).
        SchedulerTask t;
        t.name = "state hash";
        t.divider = args.hashEvery;
        t.offset = 1;
        t.priority = 3;
        t.budgetUs = hashCtx.detail ? 300.0 : 100.0;
        t.sheddable = false;
        t.fn = hashTask;
        t.ctx = &hashCtx;
        opts.addTask(t);
    }

    const bool ok = scheduler(opts);

    // Final hash: one number that sums up the whole run.
    std::printf("state hash: %016llx at t = %.3f s (seed %u)\n",
                static_cast<unsigned long long>(state_hash::modelHash()),
                rtmGetT(MODEL_RTM), args.seed);
    if (!args.hashLog.empty()) {
        char header[160];
        std::snprintf(header, sizeof header, "cse state hashes: model %s, seed %u, every %u steps",
                      MODEL_NAME, args.seed, args.hashEvery);
        if (hashes.writeCsv(args.hashLog, header)) {
            std::printf("Wrote %s (%lu hashes)\n", args.hashLog.c_str(),
                        static_cast<unsigned long>(hashes.size()));
        }
    }
    if (hashCtx.detail != nullptr) {
        char header[160];
        std::snprintf(header, sizeof header, "cse state hash detail: model %s, seed %u, every %u steps",
                      MODEL_NAME, args.seed, args.hashEvery);
        if (detail.writeCsv(args.hashDetail, header)) {
            std::printf("Wrote %s (%lu checkpoints x %lu variables)\n", args.hashDetail.c_str(),
                        static_cast<unsigned long>(detail.size()),
                        static_cast<unsigned long>(detail.numVariables()));
        }
    }

    if (!args.udp.empty()) {
        std::printf("telemetry: %llu packets sent, %llu dropped\n", tm.sent(), tm.dropped());
        tm.close();
    }

    std::printf("\nValues at t = %.3f s:\n", rtmGetT(MODEL_RTM));
    for (std::size_t i = 0; i < refs.size(); ++i) {
        std::printf("  %-28s %s\n", names[i].c_str(), matlab_api::format(refs[i]).c_str());
    }

    MODEL_FN(terminate)();
    return ok ? 0 : 1;
}
