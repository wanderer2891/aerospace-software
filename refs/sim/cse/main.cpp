// main.cpp - minimal harness for the GRT code generated from cubesat_adcs (R2023b)
//
// Calls cubesat_adcs_initialize(), then cubesat_adcs_step() once per model step
// (paced to wall-clock time) until Ctrl+C (SIGINT), then cubesat_adcs_terminate().
//
// Builds with MinGW 8.1 (Windows) and gcc/g++ (Linux).

#include <csignal>
#include <cstdio>

// The generated model headers have no __cplusplus guards, so give them C linkage.
extern "C" {
#include "cubesat_adcs.h"
}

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
#  include <time.h>       // clock_gettime / clock_nanosleep
#endif

typedef long long ns_t;   // nanoseconds on a monotonic clock

// Set by the SIGINT handler, polled by the main loop.
static volatile std::sig_atomic_t g_stopRequested = 0;

// C linkage so the handler matches what std::signal expects.
extern "C" void onSigint(int /*sig*/)
{
    g_stopRequested = 1;
}

// ---------------------------------------------------------------------------
// Monotonic clock and absolute sleep, per platform
// ---------------------------------------------------------------------------
#if defined(_WIN32)

static LARGE_INTEGER g_qpcFreq;

static void clockInit()
{
    QueryPerformanceFrequency(&g_qpcFreq);
    timeBeginPeriod(1);   // 1 ms scheduler granularity instead of ~15.6 ms
}

static void clockShutdown()
{
    timeEndPeriod(1);
}

static ns_t nowNs()
{
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    const ns_t f = g_qpcFreq.QuadPart;
    // Split to avoid overflowing c * 1e9.
    return (c.QuadPart / f) * 1000000000LL + ((c.QuadPart % f) * 1000000000LL) / f;
}

// Sleep coarsely with Sleep(), then spin for the last ~1 ms for accuracy.
static void sleepUntilNs(ns_t deadline)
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

static void clockInit() {}
static void clockShutdown() {}

static ns_t nowNs()
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<ns_t>(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
}

static void sleepUntilNs(ns_t deadline)
{
    struct timespec ts;
    ts.tv_sec  = static_cast<time_t>(deadline / 1000000000LL);
    ts.tv_nsec = static_cast<long>(deadline % 1000000000LL);
    // Absolute sleep: no drift. Returns early on SIGINT (EINTR); the main loop
    // then sees the stop flag.
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR) {
        if (g_stopRequested) {
            return;
        }
    }
}

#endif

// ---------------------------------------------------------------------------

int main()
{
    std::signal(SIGINT, onSigint);

    cubesat_adcs_initialize();

    const double stepSec  = cubesat_adcs_M->Timing.stepSize0;   // base rate (0.05 s for cubesat_adcs)
    const ns_t   periodNs = static_cast<ns_t>(stepSec * 1e9 + 0.5);

    std::printf("cubesat_adcs initialized (step = %g s). Press Ctrl+C to stop.\n",
                stepSec);

    clockInit();

    unsigned long long steps    = 0ULL;
    unsigned long long overruns = 0ULL;
    ns_t nextDeadline = nowNs();

    while (!g_stopRequested) {
        cubesat_adcs_step();
        ++steps;

        // The model reports problems (e.g. MAT-file logging out of memory)
        // through its error status, as the GRT rt_main does.
        const char_T *err = rtmGetErrorStatus(cubesat_adcs_M);
        if (err != NULL) {
            std::fprintf(stderr, "Model error: %s\n", err);
            break;
        }

        // Fixed-rate pacing on absolute deadlines, so timing error does not
        // accumulate. If a step ran past its next deadline, count an overrun and
        // re-sync to now instead of running a burst of catch-up steps.
        nextDeadline += periodNs;
        const ns_t now = nowNs();
        if (now > nextDeadline) {
            ++overruns;
            nextDeadline = now;
        } else {
            sleepUntilNs(nextDeadline);
        }
    }

    clockShutdown();

    std::printf("\nStopping after %llu steps (model t = %g s), %llu overruns.\n",
                steps, rtmGetT(cubesat_adcs_M), overruns);

#if defined(MAT_FILE) && (MAT_FILE == 1)
    // MatFileLogging is on: flush the logged data to cubesat_adcs.mat,
    // as the generated GRT main does on exit.
    rt_StopDataLogging("cubesat_adcs.mat", rtmGetRTWLogInfo(cubesat_adcs_M));
#endif

    cubesat_adcs_terminate();
    return 0;
}
