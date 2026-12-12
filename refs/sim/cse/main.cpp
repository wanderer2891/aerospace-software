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
//
// Builds with MinGW 8.1 (Windows) and gcc/g++ (Linux) through the Makefile.

#include "model_binding.hpp"
#include "scheduler.hpp"
#include "matlab_api.hpp"
#include "telemetry.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

static void usage(const char* exe)
{
    std::fprintf(stderr,
        "Usage: %s [--stop <s>] [--speed <x>] [--catchup] [--max-catchup <n>]\n"
        "          [--overrun-log <file>] [--timing-log <file>] [--no-priority]\n"
        "          [--list] [--watch <name,name,...>] [--udp <host:port>] [--udp-every <n>]\n", exe);
}

struct Args {
    bool        list = false;
    std::string watch;   // comma-separated names; empty = every bus member
    std::string udp;     // host:port for telemetry; empty = off
    unsigned    udpEvery = 1;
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
        if (!tm.init(host, port, args.udpEvery)) {
            std::fprintf(stderr, "%s\n", tm.error().c_str());
            MODEL_FN(terminate)();
            return 1;
        }
        opts.onStep = [&tm](double t) { tm.onStep(t); };
    }

    const bool ok = scheduler(opts);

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
