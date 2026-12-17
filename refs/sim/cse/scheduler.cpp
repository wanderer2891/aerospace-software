// scheduler.cpp - quasi-real-time loop for the generated model (see scheduler.hpp).
//
// Windows: QueryPerformanceCounter clock, Sleep() with 1 ms timer resolution
// (timeBeginPeriod) and a short spin before each release for accuracy.
// Linux:   CLOCK_MONOTONIC and clock_nanosleep(TIMER_ABSTIME).
//
// Nothing is written to disk inside the loop: overruns (and, optionally, every
// step's timing) are kept in memory and written as CSV after the loop ends,
// so logging never causes the overruns it is measuring.
//
// No heap inside the loop either (see scheduler.hpp): the logs are reserved
// up front and never grow past that, and this file replaces the global
// operator new with a counting one, so the run reports how many allocations
// happened while the loop was running. WHY: malloc has unbounded worst-case
// time and can fail; flight software allocates everything at start-up and
// nothing after (MISRA C:2012 rule 21.3, JPL "Power of Ten" rule 3, FreeRTOS
// static allocation). The counter turns that rule into something a test can
// check instead of something a reviewer has to trust.

#include "scheduler.hpp"
#include "model_binding.hpp"

#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdlib>
#include <new>
#include <cstdio>
#include <cstring>
#include <vector>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <mmsystem.h>   // timeBeginPeriod / timeEndPeriod (link with -lwinmm)
#else
#  include <cerrno>
#  include <pthread.h>    // SCHED_FIFO for the loop thread
#  include <sys/mman.h>   // mlockall
#  include <time.h>       // clock_gettime / clock_nanosleep
#endif

// ---------------------------------------------------------------------------
// Counting operator new (see the header comment). One relaxed atomic add per
// allocation: negligible, and it lives in the binary that runs the loop only.
// ---------------------------------------------------------------------------
namespace {
std::atomic<unsigned long long> g_heapAllocs(0);
}

void* operator new(std::size_t n)
{
    g_heapAllocs.fetch_add(1, std::memory_order_relaxed);
    if (n == 0) n = 1;
    for (;;) {
        if (void* p = std::malloc(n)) return p;
        std::new_handler h = std::get_new_handler();
        if (h == nullptr) throw std::bad_alloc();
        h();
    }
}
void operator delete(void* p) noexcept              { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

typedef long long ns_t;   // nanoseconds on a monotonic clock

namespace {

volatile std::sig_atomic_t g_stopRequested = 0;
SchedulerStats             g_stats;

extern "C" void onSigint(int /*sig*/)
{
    g_stopRequested = 1;
}

// ---------------------------------------------------------------------------
// Monotonic clock and absolute sleep, per platform
// ---------------------------------------------------------------------------
#if defined(_WIN32)

LARGE_INTEGER g_qpcFreq;
int           g_oldPriority = THREAD_PRIORITY_NORMAL;

void clockInit(bool raisePriority)
{
    QueryPerformanceFrequency(&g_qpcFreq);
    timeBeginPeriod(1);   // 1 ms Sleep() granularity instead of ~15.6 ms
    if (raisePriority) {
        g_oldPriority = GetThreadPriority(GetCurrentThread());
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    }
}

void clockShutdown(bool raisePriority)
{
    if (raisePriority) {
        SetThreadPriority(GetCurrentThread(), g_oldPriority);
    }
    timeEndPeriod(1);
}

ns_t nowNs()
{
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    const ns_t f = g_qpcFreq.QuadPart;
    // Split to avoid overflowing c * 1e9.
    return (c.QuadPart / f) * 1000000000LL + ((c.QuadPart % f) * 1000000000LL) / f;
}

// Sleep coarsely with Sleep(), then spin for the last ~1 ms for accuracy.
void sleepUntilNs(ns_t deadline)
{
    const ns_t spinMargin = 1000000LL;   // 1 ms
    for (;;) {
        const ns_t remaining = deadline - nowNs();
        if (remaining <= 0 || g_stopRequested) {
            return;
        }
        if (remaining > spinMargin) {
            Sleep(static_cast<DWORD>((remaining - spinMargin) / 1000000LL));
        } else {
            YieldProcessor();
        }
    }
}

#else  // POSIX

// Linux: SCHED_FIFO (fixed priority, no time slicing) and mlockall (no page
// faults in the loop), the two settings that make a Linux thread behave like
// an RTOS task. Both need root or CAP_SYS_NICE / CAP_IPC_LOCK; without them
// the loop runs at normal priority and says so. (Docker: --cap-add SYS_NICE.)
int                g_oldPolicy = SCHED_OTHER;
struct sched_param g_oldParam;
bool               g_fifo = false, g_locked = false;

void clockInit(bool raisePriority)
{
    if (!raisePriority) return;
    pthread_getschedparam(pthread_self(), &g_oldPolicy, &g_oldParam);
    struct sched_param sp;
    sp.sched_priority = 80;   // below the kernel's own RT threads (99)
    g_fifo   = pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp) == 0;
    g_locked = mlockall(MCL_CURRENT | MCL_FUTURE) == 0;
    if (!g_fifo || !g_locked) {
        std::fprintf(stderr, "scheduler: %s not permitted, running without "
                             "(root / CAP_SYS_NICE needed; --no-priority hides this)\n",
                     !g_fifo && !g_locked ? "SCHED_FIFO and mlockall" :
                     !g_fifo ? "SCHED_FIFO" : "mlockall");
    }
}

void clockShutdown(bool raisePriority)
{
    if (!raisePriority) return;
    if (g_locked) munlockall();
    if (g_fifo) pthread_setschedparam(pthread_self(), g_oldPolicy, &g_oldParam);
}

ns_t nowNs()
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<ns_t>(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
}

void sleepUntilNs(ns_t deadline)
{
    struct timespec ts;
    ts.tv_sec  = static_cast<time_t>(deadline / 1000000000LL);
    ts.tv_nsec = static_cast<long>(deadline % 1000000000LL);
    // Absolute sleep: no drift. Returns early on SIGINT (EINTR).
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR) {
        if (g_stopRequested) {
            return;
        }
    }
}

#endif

// ---------------------------------------------------------------------------
// Records
// ---------------------------------------------------------------------------
struct StepRecord {
    unsigned long long step;
    double modelTime;    // model time at the start of the step, s
    ns_t   release;      // scheduled release, ns since loop start
    ns_t   latency;      // start - release
    ns_t   exec;         // end - start
    ns_t   lateness;     // end - deadline (> 0: overrun)
    unsigned long long missed;
};

inline double us(ns_t ns) { return static_cast<double>(ns) * 1e-3; }

const char* policyName(OverrunPolicy p)
{
    return p == OverrunPolicy::CatchUp ? "catch-up" : "resync";
}

bool writeCsv(const std::string& path, const std::vector<StepRecord>& rows,
              const SchedulerOptions& opts, const char* what)
{
    if (path.empty()) {
        return true;
    }
    std::FILE* f = std::fopen(path.c_str(), "w");
    if (f == NULL) {
        std::fprintf(stderr, "scheduler: cannot write %s\n", path.c_str());
        return false;
    }
    std::fprintf(f, "# cse %s log: model %s, base step %g s, speed %g, policy %s\n",
                 what, MODEL_NAME, MODEL_RTM->Timing.stepSize0, opts.speed,
                 policyName(opts.policy));
    std::fprintf(f, "# %llu steps, %llu overruns, %llu missed periods, %llu resyncs, "
                    "exec min/mean/max %.1f/%.1f/%.1f us\n",
                 g_stats.steps, g_stats.overruns, g_stats.missedPeriods, g_stats.resyncs,
                 g_stats.execMinUs, g_stats.execMeanUs, g_stats.execMaxUs);
    std::fprintf(f, "step,model_time_s,release_s,start_latency_us,exec_us,lateness_us,missed_periods\n");
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const StepRecord& r = rows[i];
        std::fprintf(f, "%llu,%.6f,%.9f,%.3f,%.3f,%.3f,%llu\n",
                     r.step, r.modelTime, static_cast<double>(r.release) * 1e-9,
                     us(r.latency), us(r.exec), us(r.lateness), r.missed);
    }
    std::fclose(f);
    std::printf("Wrote %s (%lu rows)\n", path.c_str(), static_cast<unsigned long>(rows.size()));
    return true;
}

}  // namespace

// ---------------------------------------------------------------------------

void schedulerRequestStop()
{
    g_stopRequested = 1;
}

const SchedulerStats& schedulerStats()
{
    return g_stats;
}

bool scheduler(const SchedulerOptions& opts)
{
    g_stats = SchedulerStats();
    g_stopRequested = 0;

    const double baseStep = MODEL_RTM->Timing.stepSize0;
    const bool   freeRun  = !(opts.speed > 0.0);
    const double periodS  = freeRun ? 0.0 : baseStep / opts.speed;
    const ns_t   period   = static_cast<ns_t>(periodS * 1e9 + 0.5);
    g_stats.periodSec = periodS;

    // --- Task table: checked and ordered once, before the loop -------------
    // order[] holds task indices by priority (stable: equal priorities keep
    // the order they were added in). Fixed array: nothing to allocate.
    const unsigned nTasks = std::min(opts.numTasks, kMaxSchedulerTasks);
    unsigned order[kMaxSchedulerTasks];
    for (unsigned i = 0; i < nTasks; ++i) {
        const SchedulerTask& t = opts.tasks[i];
        if (t.fn == nullptr || t.divider == 0) {
            std::fprintf(stderr, "scheduler: task %u (%s) has no function or a 0 divider\n",
                         i, t.name);
            return false;
        }
        unsigned j = i;
        while (j > 0 && opts.tasks[order[j - 1]].priority > t.priority) {
            order[j] = order[j - 1];
            --j;
        }
        order[j] = i;
    }

    std::vector<StepRecord> overruns;
    std::vector<StepRecord> timing;
    const std::size_t overrunCap = std::min<std::size_t>(opts.maxLogRows, 10000);
    const std::size_t timingCap  = opts.timingLogPath.empty() ? 0 : opts.maxLogRows;
    overruns.reserve(overrunCap);   // all the log memory, before the loop
    timing.reserve(timingCap);

    // NUMST comes from the generated .mk (Sizes.numSampTimes is not filled in by GRT).
    std::printf("Scheduler: model %s, base step %g s (%g Hz), %d sample times, ",
                MODEL_NAME, baseStep, 1.0 / baseStep, static_cast<int>(NUMST));
    if (freeRun) {
        std::printf("free-running (no pacing)");
    } else {
        std::printf("period %g s (speed x%g), %s on overrun", periodS, opts.speed,
                    policyName(opts.policy));
    }
    if (opts.stopTime >= 0.0) {
        std::printf(", stop at t = %g s", opts.stopTime);
    }
    std::printf(". Ctrl+C to stop.\n");

    std::printf("  task             rate      prio  budget    shed\n");
    std::printf("  %-14s %6.2f Hz  %4d  %-8s  %s\n", "model step", 1.0 / baseStep, 0, "-", "no");
    bool rateMonotonic = true;
    for (unsigned k = 0; k < nTasks; ++k) {
        const SchedulerTask& t = opts.tasks[order[k]];
        char budget[16] = "-";
        if (t.budgetUs > 0.0) std::snprintf(budget, sizeof budget, "%.0f us", t.budgetUs);
        std::printf("  %-14s %6.2f Hz  %4u  %-8s  %s\n", t.name,
                    1.0 / (baseStep * t.divider), t.priority, budget, t.sheddable ? "yes" : "no");
        // Rate-monotonic: a slower task (bigger divider) should never have
        // a higher priority (smaller number) than a faster one.
        for (unsigned m = k + 1; m < nTasks; ++m) {
            const SchedulerTask& u = opts.tasks[order[m]];
            if (t.divider > u.divider && t.priority < u.priority) rateMonotonic = false;
        }
    }
    if (!rateMonotonic) {
        std::printf("  note: priorities are not rate-monotonic (a slower task outranks a faster one)\n");
    }

    void (*previousHandler)(int) = std::signal(SIGINT, onSigint);
    clockInit(opts.raisePriority);

    bool        ok         = true;
    double      execSumUs  = 0.0;
    const char* stopReason = nullptr;   // no std::string in the loop
    const char* modelError = nullptr;
    const unsigned long long allocs0 = g_heapAllocs.load(std::memory_order_relaxed);
    const ns_t t0    = nowNs();
    ns_t release     = t0;

    for (;;) {
        // --- Stop conditions, checked before each step ---------------------
        const double tModel = rtmGetT(MODEL_RTM);
        if (g_stopRequested) {
            stopReason = "Ctrl+C / stop request";
            break;
        }
        if (opts.stopTime >= 0.0 && tModel > opts.stopTime + 0.5 * baseStep) {
            stopReason = "stop time reached";
            break;
        }

        // --- Priority 0: the model step (always first, never shed) ---------
        const unsigned long long tick = g_stats.steps;
        const ns_t start = nowNs();
        MODEL_FN(step)();
        const ns_t end   = nowNs();
        ++g_stats.steps;

        const char_T* err = rtmGetErrorStatus(MODEL_RTM);
        if (err != NULL) {
            // GRT sets "Simulation finished" when it reaches its own stop time.
            ok = (std::strcmp(err, "Simulation finished") == 0);
            modelError = err;
        }
        if (rtmGetStopRequested(MODEL_RTM)) {
            stopReason = "model requested stop";
        }

        // Same priority as the step: the I/O hook (refs: shared memory).
        if (opts.onStep) {
            opts.onStep(tModel);
        }

        // --- Periodic tasks due this tick, highest priority first -----------
        const ns_t deadline = release + period;
        for (unsigned k = 0; k < nTasks; ++k) {
            const SchedulerTask& t = opts.tasks[order[k]];
            SchedulerTaskStats&  s = g_stats.tasks[order[k]];
            if ((tick + t.offset) % t.divider != 0) {
                continue;
            }
            const ns_t ts = nowNs();
            if (!freeRun && t.sheddable && ts > deadline) {
                ++s.skipped;   // frame already late: drop low-value work
                continue;
            }
            t.fn(t.ctx, tick, tModel);
            const double eUs = us(nowNs() - ts);
            ++s.runs;
            s.execSumUs += eUs;
            s.execMaxUs  = std::max(s.execMaxUs, eUs);
            if (t.budgetUs > 0.0 && eUs > t.budgetUs) {
                ++s.budgetOverruns;
            }
        }
        const ns_t frameEnd = nowNs();

        // --- Timing ------------------------------------------------------------
        StepRecord r;
        r.step      = tick;
        r.modelTime = tModel;
        r.release   = release - t0;
        r.latency   = freeRun ? 0 : start - release;
        r.exec      = end - start;                                // model step only
        r.lateness  = freeRun ? 0 : frameEnd - deadline;          // whole frame
        r.missed    = 0;

        const double execUs = us(r.exec);
        execSumUs += execUs;
        if (g_stats.steps == 1 || execUs < g_stats.execMinUs) g_stats.execMinUs = execUs;
        g_stats.execMaxUs    = std::max(g_stats.execMaxUs, execUs);
        g_stats.latencyMaxUs = std::max(g_stats.latencyMaxUs, us(r.latency));

        if (r.lateness > 0) {
            r.missed = static_cast<unsigned long long>(r.lateness / period) + 1ULL;
            ++g_stats.overruns;
            g_stats.missedPeriods += r.missed;
            g_stats.latenessMaxUs = std::max(g_stats.latenessMaxUs, us(r.lateness));
            if (overruns.size() < overrunCap) {
                overruns.push_back(r);   // within the reserved capacity: no realloc
            } else {
                ++g_stats.logRowsDropped;
            }
            if (g_stats.overruns <= opts.maxLiveReports) {
                std::fprintf(stderr, "Overrun %llu: step %llu (t = %.3f s) late by %.1f us "
                                     "(exec %.1f us, start latency %.1f us)%s\n",
                             g_stats.overruns, r.step, r.modelTime, us(r.lateness),
                             us(r.exec), us(r.latency),
                             g_stats.overruns == opts.maxLiveReports ?
                                 " - further overruns only in the log" : "");
            }
        }
        if (timingCap > 0) {
            if (timing.size() < timingCap) {
                timing.push_back(r);
            } else {
                ++g_stats.logRowsDropped;
            }
        }

        if (modelError != nullptr || stopReason != nullptr) {
            break;   // model error or stop request: this step is still recorded
        }

        // --- Next release --------------------------------------------------------
        if (freeRun) {
            release = nowNs();
            continue;
        }
        release += period;                          // nominal grid
        if (r.lateness > 0) {
            if (opts.policy == OverrunPolicy::Resync ||
                frameEnd - release > static_cast<ns_t>(opts.maxCatchUpSteps) * period) {
                release = frameEnd;                 // restart the grid now
                ++g_stats.resyncs;
            }
            // CatchUp within bounds: release is already in the past, so the
            // next step starts immediately.
        }
        sleepUntilNs(release);
    }

    const ns_t tEnd = nowNs();
    g_stats.heapAllocsInLoop = g_heapAllocs.load(std::memory_order_relaxed) - allocs0;
    clockShutdown(opts.raisePriority);
    std::signal(SIGINT, previousHandler == SIG_ERR ? SIG_DFL : previousHandler);

    g_stats.stopReason   = modelError != nullptr ? std::string("model: ") + modelError
                                                 : std::string(stopReason ? stopReason : "");
    g_stats.wallSec      = static_cast<double>(tEnd - t0) * 1e-9;
    g_stats.modelTimeSec = rtmGetT(MODEL_RTM);
    g_stats.execMeanUs   = g_stats.steps ? execSumUs / static_cast<double>(g_stats.steps) : 0.0;

    std::printf("\nScheduler stopped (%s): %llu steps, model t = %.3f s, wall %.3f s\n",
                g_stats.stopReason.c_str(), g_stats.steps, g_stats.modelTimeSec, g_stats.wallSec);
    std::printf("  exec min/mean/max = %.1f / %.1f / %.1f us, max start latency %.1f us\n",
                g_stats.execMinUs, g_stats.execMeanUs, g_stats.execMaxUs, g_stats.latencyMaxUs);
    std::printf("  %llu overruns (%llu missed periods, %llu resyncs), max lateness %.1f us\n",
                g_stats.overruns, g_stats.missedPeriods, g_stats.resyncs, g_stats.latenessMaxUs);
    for (unsigned k = 0; k < nTasks; ++k) {
        const SchedulerTask&      t = opts.tasks[order[k]];
        const SchedulerTaskStats& s = g_stats.tasks[order[k]];
        std::printf("  task %-12s %8llu runs, exec mean/max %.1f / %.1f us, "
                    "%llu budget overruns, %llu shed\n",
                    t.name, s.runs, s.runs ? s.execSumUs / static_cast<double>(s.runs) : 0.0,
                    s.execMaxUs, s.budgetOverruns, s.skipped);
    }
    std::printf("  heap allocations in loop: %llu%s\n", g_stats.heapAllocsInLoop,
                g_stats.logRowsDropped ? " (log full, rows dropped)" : "");

    if (!writeCsv(opts.overrunLogPath, overruns, opts, "overrun")) ok = false;
    if (!writeCsv(opts.timingLogPath,  timing,   opts, "timing"))  ok = false;
    return ok;
}
