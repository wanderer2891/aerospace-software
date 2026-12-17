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
//
// RTOS-style task table (added for the demo). On top of the model step, the
// loop runs a fixed table of periodic tasks (telemetry, state hash, ...):
//   - fixed rates: each task runs every `divider` base ticks (+ `offset`), the
//     same harmonic-rate idea as the model's own rate_scheduler();
//   - fixed priorities: in one tick, due tasks run in priority order (0 =
//     highest; the model step is always first). Rate-monotonic advice: the
//     faster the task, the higher its priority; the start-up table says if not;
//   - overrun detection, per task (exec > budget: "budget overrun") and per
//     frame (all of the tick's work ends after the next release: "overrun");
//   - load shedding: a task marked sheddable is skipped when the frame is
//     already past its deadline before the task starts;
//   - no heap in the loop: the table is a fixed array, the logs are
//     preallocated, and the scheduler counts operator new calls made while
//     the loop runs (reported as "heap allocations in loop", must be 0).
// RTOS equivalent: one task per rate with priorities set by rate-monotonic
// assignment (VxWorks taskSpawn priority, FreeRTOS xTaskCreateStatic),
// budgets like ARINC 653 partition windows, and static allocation only
// (FreeRTOS configSUPPORT_DYNAMIC_ALLOCATION 0). Difference to know: this is
// one thread, non-preemptive (a cyclic executive). A long low-priority task
// delays the next tick instead of being preempted by it.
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

// A periodic task. Plain data and a function pointer (no std::function), so
// the table needs no heap and can be checked before the loop starts.
struct SchedulerTask {
    const char* name     = "";
    unsigned    divider  = 1;       // runs every `divider` base ticks (>= 1)
    unsigned    offset   = 0;       // ... at ticks where (tick + offset) % divider == 0
    unsigned    priority = 1;       // 0 = highest (reserved for the model step)
    double      budgetUs = 0.0;     // WCET budget; exec above it counts as a
                                    // budget overrun (0 = no budget)
    bool        sheddable = false;  // may be skipped when the frame is late
    void (*fn)(void* ctx, unsigned long long tick, double t) = nullptr;
    void*       ctx      = nullptr;
};

const unsigned kMaxSchedulerTasks = 8;

struct SchedulerTaskStats {
    unsigned long long runs = 0;
    unsigned long long budgetOverruns = 0;
    unsigned long long skipped = 0;      // shed because the frame was late
    double execMaxUs  = 0.0;
    double execSumUs  = 0.0;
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

    // Called after every model step with the model time of that step, at the
    // step's priority (refs uses it for the shared-memory I/O). Its run time
    // is not in the step's exec time but counts toward the frame's lateness.
    std::function<void(double)> onStep;

    // Periodic tasks run after the model step and onStep, by priority.
    SchedulerTask tasks[kMaxSchedulerTasks];
    unsigned      numTasks = 0;
    // Adds a task; false if the table is full.
    bool addTask(const SchedulerTask& t) {
        if (numTasks >= kMaxSchedulerTasks) return false;
        tasks[numTasks++] = t;
        return true;
    }

    // Overrun / timing logs are preallocated to this many rows; rows past
    // it are counted, not stored (no realloc in the loop).
    unsigned      maxLogRows = 100000;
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
    unsigned long long heapAllocsInLoop = 0;   // operator new calls while looping
    unsigned long long logRowsDropped   = 0;   // log full (maxLogRows)
    std::string stopReason;
    // Same order as SchedulerOptions::tasks.
    SchedulerTaskStats tasks[kMaxSchedulerTasks];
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
