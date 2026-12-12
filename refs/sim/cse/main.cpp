// main.cpp - cse harness for the GRT code generated from the model named by
// -DMODEL (cubesat_adcs today; see model_binding.hpp).
//
//   1. <model>_initialize()
//   2. (step 6, coming next) list / look up model variables through the C API
//   3. scheduler(): steps the model in quasi real time, logs overruns
//   4. <model>_terminate()
//
// Usage:  cse [--stop <s>] [--speed <x>] [--catchup] [--max-catchup <n>]
//             [--overrun-log <file>] [--timing-log <file>] [--no-priority]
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

#include <cstdio>
#include <cstdlib>
#include <cstring>

static void usage(const char* exe)
{
    std::fprintf(stderr,
        "Usage: %s [--stop <s>] [--speed <x>] [--catchup] [--max-catchup <n>]\n"
        "          [--overrun-log <file>] [--timing-log <file>] [--no-priority]\n", exe);
}

// Returns false (after printing why) on a bad command line.
static bool parseArgs(int argc, char** argv, SchedulerOptions& opts)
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
        } else {
            std::fprintf(stderr, "Unknown or incomplete option: %s\n", a);
            usage(argv[0]);
            return false;
        }
    }
    return true;
}

int main(int argc, char** argv)
{
    SchedulerOptions opts;
    if (!parseArgs(argc, argv, opts)) {
        return 2;
    }

    MODEL_FN(initialize)();
    const char_T* err = rtmGetErrorStatus(MODEL_RTM);
    if (err != NULL) {
        std::fprintf(stderr, "%s_initialize failed: %s\n", MODEL_NAME, err);
        return 1;
    }

    // Step 6 goes here: build the name -> address table from the C API
    // (rtwCAPI_*, via MODEL_RTM->DataMapInfo.mmi) and pick the bus signals
    // to log before the loop starts.

    const bool ok = scheduler(opts);

    MODEL_FN(terminate)();
    return ok ? 0 : 1;
}
