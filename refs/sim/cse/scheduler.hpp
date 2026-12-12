// scheduler.hpp - quasi-real-time stepping of the generated model.
//
// The model is single-tasking (EnableMultiTasking off in main_cfg): one
// <model>_step() call per base period (Timing.stepSize0, 0.05 s for
// cubesat_adcs), and the step itself runs the slower rates (10 Hz, 5 Hz) on
// the right ticks. So the scheduler only has to release that one step on
// time, measure it, and record every step that misses its deadline.
//
// Definitions, for step k released at R_k with period P:
//   start latency = start - R_k        (OS wake-up jitter)
//   exec time     = end - start        (time spent in <model>_step)
//   deadline      = R_k + P            (the next release)
//   overrun       = end > deadline,  lateness = end - deadline
//   missed        = release instants that went by during the overrun
#ifndef CSE_SCHEDULER_HPP
#define CSE_SCHEDULER_HPP

#include <functional>
#include <string>

enum class OverrunPolicy {
    Resync,   // after an overrun, restart the period grid at "now" (wall clock
              // and model time drift apart by the lateness; never bursts)
    CatchUp   // keep the original grid: run the late steps back to back until
              // caught up (model time stays locked to the wall clock), but
              // resync if more than maxCatchUpSteps periods behind
};

struct SchedulerOptions {
    double        stopTime        = -1.0;   // model time [s] to stop after; < 0: until Ctrl+C
    double        speed           = 1.0;    // 1 = real time, 2 = twice as fast, 0 = as fast as possible
    OverrunPolicy policy          = OverrunPolicy::Resync;
    unsigned      maxCatchUpSteps = 10;     // CatchUp only
    std::string   overrunLogPath  = "overruns.csv";  // always written ("" = don't)
    std::string   timingLogPath   = "";     // every step's timing, if not empty
    bool          raisePriority   = true;   // Windows: THREAD_PRIORITY_HIGHEST while running
    unsigned      maxLiveReports  = 10;     // overruns also printed to stderr, up to this many

    // Called after every model step with the model time of that step
    // (e.g. telemetry). Its run time is not in the step's exec time, but it
    // delays the wait for the next release (keep it short).
    std::function<void(double)> onStep;
};

struct SchedulerStats {
    unsigned long long steps         = 0;
    unsigned long long overruns      = 0;
    unsigned long long missedPeriods = 0;
    unsigned long long resyncs       = 0;
    double periodSec      = 0.0;   // wall-clock period actually used (stepSize0 / speed)
    double execMinUs      = 0.0;
    double execMaxUs      = 0.0;
    double execMeanUs     = 0.0;
    double latencyMaxUs   = 0.0;
    double latenessMaxUs  = 0.0;
    double wallSec        = 0.0;   // wall-clock duration of the loop
    double modelTimeSec   = 0.0;   // model time when the loop stopped
    std::string stopReason;
};

// Runs the loop until Ctrl+C, opts.stopTime, a stop request from the model,
// or schedulerRequestStop(). The model must already be initialized.
// Returns false if the model reported an error or a log could not be written.
bool scheduler(const SchedulerOptions& opts = SchedulerOptions());

// Statistics of the last scheduler() run.
const SchedulerStats& schedulerStats();

// Asks a running scheduler() to stop after the current step (signal-safe).
void schedulerRequestStop();

#endif  // CSE_SCHEDULER_HPP
