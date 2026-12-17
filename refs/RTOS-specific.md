# RTOS-specific concepts in REFS / cse

This note lists every place in `refs/` (and the generated model code it runs)
where the code uses a technique from real-time embedded software: periodic
scheduling, priorities, deadlines, static memory, shared memory, lock-free
synchronization, threads and mutexes, signal handling, fixed packet layouts,
and determinism checks. For each one it says **where** the code is, **what**
it does and **which concept** it shows, plus how the same thing is done on a
real RTOS (FreeRTOS, VxWorks, ARINC 653).

Paths are relative to the repository root. Line numbers are for branch
`demo-additions` at commit `6d20229`.

## Read this first: what this code is and is not

- cse runs on a desktop OS (Linux or Windows), not on an RTOS. It *emulates*
  an RTOS frame: a fixed-rate loop with deadlines, priorities, budgets and no
  heap in the loop. The timing it measures is the desktop OS's, so it is
  "quasi-real-time".
- The scheduler is a **cyclic executive**: one thread, non-preemptive. Tasks
  run one after the other inside a 50 ms frame, in priority order. A real RTOS
  would give each rate its own preemptive task.
- The code uses **no condition variables and no semaphores**. Shared data
  between processes uses a **lock-free sequence lock** (seqlock) instead, and
  the only multithreaded part (the 3D viewer's UDP receiver) uses a
  **thread + mutex + atomic flag**. The last section explains where a
  semaphore or a condition variable would go if you wanted one.

## Concept index

| Concept | Where | Section |
|---|---|---|
| Periodic task, absolute-time release (no drift) | `refs/sim/cse/scheduler.cpp:174`, `:446`, `:456` | 1 |
| Monotonic clock | `refs/sim/cse/scheduler.cpp:108` (Windows), `:167` (Linux) | 1 |
| Cyclic executive / frame | `refs/sim/cse/scheduler.cpp:336` | 1 |
| Fixed-priority task table, rate-monotonic check | `refs/sim/cse/scheduler.hpp:52`, `scheduler.cpp:268` | 2 |
| WCET budgets, budget overrun | `refs/sim/cse/scheduler.cpp:389` | 2 |
| Deadline miss (frame overrun), jitter, missed periods | `refs/sim/cse/scheduler.cpp` loop, header `scheduler.hpp:9` | 2 |
| Load shedding | `refs/sim/cse/scheduler.cpp:379` | 2 |
| Overrun policy: resync vs catch-up | `refs/sim/cse/scheduler.hpp:42`, `scheduler.cpp:446` | 2 |
| Real-time thread priority (SCHED_FIFO), memory locking (mlockall) | `refs/sim/cse/scheduler.cpp:144` | 3 |
| No heap in the loop, counted | `refs/sim/cse/scheduler.cpp:56`, `:288`, `:460` | 4 |
| Preallocation at init | `refs/sim/cse/state_hash.cpp:26`, `scheduler.cpp:288` | 4 |
| Deferred logging (no I/O to disk in the loop) | `refs/sim/cse/scheduler.cpp` header comment, `writeCsv` | 4 |
| Multirate single-tasking (generated code) | `mathworks-dev/cubeSat/cubesat_adcs_grt_rtw/cubesat_adcs.c:53` | 5 |
| Shared memory between processes | `refs/shm/refs_shm.h`, `refs/shm/refs_shm.c:127` | 6 |
| Lock-free single-writer sync (seqlock), memory ordering | `refs/shm/refs_seqlock.h` | 7 |
| Publish pattern / start-up handshake / layout check | `refs/mmap/mmap.cpp:369`, `:578` | 8 |
| Sense-compute-actuate per frame, I/O rate dividers | `refs/mmap/mmap.cpp:478`, `:508`, `:540`, `:593` | 8 |
| Separate process per data manager (partitioning) | `refs/dcm/orbit2viewer.cpp` | 9 |
| Polling consumer, missed-frame detection | `refs/dcm/orbit2viewer.cpp:128` | 9 |
| Non-blocking socket I/O | `refs/sim/cse/udp.cpp:116`, `:192` | 10 |
| Fixed binary packet, CRC-16, sequence counter | `refs/sim/cse/telemetry.hpp:40`, `:74`, `:104` | 11 |
| Thread + mutex + atomic stop flag (producer/consumer) | `refs/tools/orbit3dviewer/src/udpreceiver.cpp` | 12 |
| Async-signal-safe shutdown | `refs/sim/cse/scheduler.cpp:74`, `refs/dcm/orbit2viewer.cpp:45` | 13 |
| Determinism: state hash, seeded noise | `refs/sim/cse/state_hash.hpp`, `refs/sim/cse/main.cpp:165` | 14 |
| Tests that check the real-time promises | `refs/sim/cse/tests/` | 15 |
| Process-level parallelism, container capabilities | `refs/docker/run_seeds.sh`, `refs/docker/Dockerfile` | 16 |

---

## 1. The periodic loop (cyclic executive)

**Where:** `refs/sim/cse/scheduler.cpp`, function `scheduler()` (loop at line
336). Interface in `refs/sim/cse/scheduler.hpp`.

**What it does:** Each frame (one base period, 0.05 s = 20 Hz for
`cubesat_adcs`) it:

1. checks the stop conditions,
2. runs the model step `MODEL_FN(step)()` (line 351), timing it,
3. runs the I/O hook `opts.onStep` (line 367; in the `refs` build this is the
   shared memory exchange, section 8),
4. runs the periodic tasks due this tick, highest priority first,
5. records timing and overruns,
6. computes the next release time and sleeps until it (line 456).

**Concepts:**

- **Absolute release times.** The next release is `release += period`
  (line 446), not "now + period". Sleeping to an absolute time
  (`clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, ...)`, line 174) means
  wake-up errors do not accumulate. Relative sleeps (`sleep(period)`) drift by
  the execution time every frame. RTOS equivalents: FreeRTOS
  `vTaskDelayUntil()` / `xTaskDelayUntil()`, VxWorks `taskDelay` with a
  computed tick, POSIX `timer_create` with `TIMER_ABSTIME`.
- **Monotonic clock.** `CLOCK_MONOTONIC` on Linux (line 167),
  `QueryPerformanceCounter` on Windows (line 108). Never the wall clock, which
  can jump (NTP, daylight saving).
- **Windows timer resolution.** `timeBeginPeriod(1)` (in `clockInit`, line
  90) gives 1 ms `Sleep()` granularity instead of ~15.6 ms, and the last
  millisecond is a busy-wait (`sleepUntilNs`, line 118). This is the
  "sleep coarse, spin fine" technique used when the OS tick is too coarse.
- **Cyclic executive.** All work runs in one thread in a fixed order. It is
  simple and fully deterministic, but non-preemptive: a long low-priority task
  delays the next frame instead of being interrupted. See the header comment
  at `scheduler.hpp:30`.

## 2. Task table, priorities, budgets, deadlines

**Where:** `refs/sim/cse/scheduler.hpp:52` (`SchedulerTask`), `:74`
(`SchedulerOptions`, fixed array `tasks[kMaxSchedulerTasks]`),
`refs/sim/cse/scheduler.cpp:268` (sort by priority), loop body around lines
372-392. Tasks are registered in `refs/sim/cse/main.cpp`: telemetry (line 293),
burn (line 335), state hash (line 349).

**What it does:** Up to 8 periodic tasks. Each has a rate divider and offset
(runs when `(tick + offset) % divider == 0`), a priority (0 = model step, then
1, 2, 3...), a time budget in microseconds, and a `sheddable` flag. The table
is sorted once, before the loop, with a stable insertion sort into a fixed
`order[]` array (no allocation).

| Task (main.cpp) | Rate | Priority | Budget | Shed? |
|---|---|---|---|---|
| model step | 20 Hz | 0 | - | never |
| telemetry | 20 Hz / `--udp-every` | 1 | 500 us | yes |
| burn (demo load, `--burn`) | 5 Hz | 2 | 1000 us | yes |
| state hash | 1 Hz (every 20 steps) | 3 | 100 us | no |

**Concepts:**

- **Rate-monotonic priority assignment.** Faster tasks get higher priority.
  The start-up table printout checks this and warns otherwise
  (`scheduler.cpp`, the `rateMonotonic` check before the loop).
- **Harmonic rates.** Every task rate is the base rate divided by an integer,
  the same idea as the generated `rate_scheduler()` (section 5).
- **WCET budget / budget overrun** (line 389): a task whose run time exceeds
  its budget is counted. ARINC 653 partition windows and VxWorks time
  partitions enforce this; here it is detected, not enforced.
- **Deadline / frame overrun:** the deadline of frame k is the next release.
  `lateness = frameEnd - deadline`; positive lateness is an overrun and the
  number of release instants that passed is counted as **missed periods**.
  **Start latency** (`start - release`) is the OS wake-up **jitter**. The
  definitions are at the top of `scheduler.hpp`.
- **Load shedding** (line 379): if the frame is already past its deadline
  when a sheddable task is due, the task is skipped and counted. Telemetry is
  sheddable (a late packet is worth less than an on-time step; the receiver
  sees the gap in the sequence counter). The state hash is not.
- **Overrun recovery policy** (`OverrunPolicy`, `scheduler.hpp:42`):
  *Resync* restarts the period grid at "now" after an overrun; *CatchUp* runs
  the late frames back to back to keep model time locked to the wall clock,
  bounded by `maxCatchUpSteps`. This is the same choice a flight scheduler
  makes after a frame slip.
- **Function pointer + context instead of `std::function`**
  (`SchedulerTask::fn`, `ctx`): no hidden allocation, the table is plain data
  that can be checked before start. Same shape as a FreeRTOS task function
  `void task(void* pvParameters)`.

## 3. Real-time priority and memory locking (Linux)

**Where:** `refs/sim/cse/scheduler.cpp:144` (`clockInit`, POSIX branch),
undone in `clockShutdown`.

**What it does:**

- `pthread_setschedparam(pthread_self(), SCHED_FIFO, priority 80)` (line
  150): the loop thread becomes a fixed-priority real-time thread. Under
  `SCHED_FIFO` a thread is never time-sliced; it runs until it blocks or a
  higher-priority RT thread is ready. That is how an RTOS task behaves.
  Priority 80 stays below the kernel's own RT threads (99).
- `mlockall(MCL_CURRENT | MCL_FUTURE)` (line 151): locks all pages in RAM, so
  the loop never takes a page fault (a page fault can cost milliseconds).
- Both need root or `CAP_SYS_NICE` / `CAP_IPC_LOCK`. Without them the program
  says so and continues at normal priority. `--no-priority` skips this.
- Windows equivalent: `SetThreadPriority(THREAD_PRIORITY_HIGHEST)` (line 90).

**To go further on Linux:** a `PREEMPT_RT` kernel, CPU isolation
(`isolcpus`, `taskset`/`pthread_setaffinity_np`), and prefaulting the stack.
WSL2's kernel is not `PREEMPT_RT`, so expect jitter there.

## 4. Static memory: no heap in the loop

**Where:**

- `refs/sim/cse/scheduler.cpp:56`: a replacement global `operator new` that
  counts every allocation with a `std::atomic<unsigned long long>` (relaxed
  increment, line 53).
- `scheduler.cpp:288`: the overrun and timing logs are `reserve()`d before the
  loop; `push_back` only happens below that capacity, so the vector never
  reallocates. Rows past the cap are counted, not stored.
- `scheduler.cpp:460`: after the loop, "heap allocations in loop" =
  allocations during the loop. The test (section 15) requires 0.
- `refs/sim/cse/state_hash.cpp:26`: `Recorder::init()` allocates its fixed
  array once with `new (std::nothrow)`; `record()` (line 58) only writes into
  it.
- No `std::string` in the loop: `stopReason` is a `const char*` while looping
  and becomes a string afterwards.
- Logs are written to disk **after** the loop (`writeCsv`), so file I/O never
  causes the overruns it is measuring.

**Concept:** dynamic allocation has unbounded worst-case time and can fail,
so flight software allocates everything at start-up. References: MISRA
C:2012 rule 21.3, JPL "Power of Ten" rule 3, FreeRTOS
`configSUPPORT_DYNAMIC_ALLOCATION 0` with `xTaskCreateStatic`. The counter
turns the rule into something a test checks.

## 5. Multirate single-tasking in the generated model

**Where:** `mathworks-dev/cubeSat/cubesat_adcs_grt_rtw/cubesat_adcs.c`:
`rate_scheduler()` at line 53, called from `cubesat_adcs_step()` (line 379)
at line 1638. Solver `ode4`, fixed step 0.05 s (line 1749). (Generated by
Simulink Coder, not tracked in git.)

**What it does:** the model has rates 20 Hz, 10 Hz and 5 Hz. With
multitasking off, one `step()` call per base period runs everything;
`Timing.TaskCounters.TID[i]` counters decide whether the 10 Hz and 5 Hz parts
run on this tick (`if (TaskCounters.TID[2] == 0) { ... }`).

**Concept:** single-tasking multirate execution. With `EnableMultiTasking`
on, Simulink Coder instead generates one entry point per rate
(`model_step0()`, `model_step1()`...), meant to be called from separate
preemptive RTOS tasks with rate-monotonic priorities. That is the natural
next step if this ever moves to an RTOS (it also brings rate-transition
blocks, which are the generated code's own double buffers / semaphores
between rates).

## 6. Shared memory between processes

**Where:** API `refs/shm/refs_shm.h`; implementation `refs/shm/refs_shm.c`
(POSIX branch from line 118, Win32 branch from line 31).

**What it does:**

- `refs_shm_create()` (line 127): the sim (owner) removes any stale block
  with the same name (`shm_unlink`), creates a new one with
  `shm_open(O_CREAT | O_EXCL)`, sizes it with `ftruncate` (which also
  zero-fills), and maps it with `mmap(MAP_SHARED)`.
- `refs_shm_attach()` (line 154): a DCM opens the existing block, checks its
  size with `fstat` (refuses a block from another build), and maps it. It
  fails cleanly if the sim is not up yet so the caller can retry.
- `refs_shm_close()` (line 184): `munmap`, `close`, and `shm_unlink` if this
  process is the owner.
- Windows: `CreateFileMappingA` / `OpenFileMappingA` / `MapViewOfFile` with
  the name `Local\refs_mid1`.

**Concept:** zero-copy inter-process communication. All the cost (system
calls) is at start-up; afterwards every access is an ordinary memory access
through `h.base`, with no system call and no lock. RTOS equivalents: a
shared memory region between ARINC 653 partitions (or sampling ports),
VxWorks `sdOpen` shared data regions, or a plain global in a single-address
space RTOS like FreeRTOS.

## 7. Lock-free synchronization: the sequence lock

**Where:** `refs/shm/refs_seqlock.h` (whole file, 77 lines).

**What it does:** each block in shared memory has exactly one writer and any
number of readers.

- Writer: `refs_seq_write_begin()` (line 33) makes the counter odd, then a
  release fence; the writer fills the data; `refs_seq_write_end()` (line 40)
  makes the counter even again with a release store.
- Reader: `refs_seq_read()` (line 56) loads the counter (acquire); if odd, a
  write is in progress, so it pauses (`__builtin_ia32_pause()`, the x86
  spin-wait hint) and retries. Otherwise it copies the data, issues an
  acquire fence, re-reads the counter, and accepts the copy only if the
  counter did not change. Retries are bounded (`max_tries`), so a reader
  never spins forever.
- `seq / 2` counts updates, so a reader can tell whether anything new
  arrived (`refs_seq_load()`, line 47).

**Concepts:**

- **Wait-free writer.** The writer (the real-time sim loop) never blocks and
  never waits for a reader. With a mutex instead, a slow or crashed reader
  holding the lock would stall the sim, and a low-priority reader holding it
  would cause **priority inversion**. That is the main reason a seqlock is
  used here and not a mutex or a semaphore.
- **Memory ordering.** GCC `__atomic` builtins with explicit
  acquire/release semantics and fences, so it works in both C and C++ DCMs.
  Lock-free on x86-64.
- **Torn reads avoided.** A reader never sees half of one frame and half of
  another.
- **Caveat worth knowing:** the reader's `memcpy` of data that may be under
  modification is formally a data race under the C/C++ memory model. It is
  safe in practice with GCC on x86 because the copy is thrown away when the
  counter changed. A strictly conforming version copies word by word with
  relaxed atomic loads.
- **RTOS equivalents:** ARINC 653 sampling ports (latest value, one writer),
  double/triple buffering, or Simulink rate-transition buffers.

## 8. Generated shared-memory layout and the sim-side I/O

**Where:** the generator `refs/mmap/mmap.cpp` reads
`refs/sim/config_mid1/config_esim` and writes
`refs/sim/build/gen/refs_shm_layout.h` and
`refs/sim/build/gen/scheduler2.cpp` (generated files, not in git). Emitters:
`LayoutEmitter` (line 299), `Scheduler2Emitter` (line 407).

**What it does:**

- **Layout** (`refs_shm_layout.h`): one "mega struct" `refs_shm_t`: a header
  (magic, layout hash, size, state, sim pid, frame counter, sim time, base
  step, config id) then, for each DCM, a `toDcm` block (sim writes) and a
  `fromDcm` block (DCM writes), each a `refs_seq` plus payload. It also
  generates typed `refs_<dcm>_read()` / `refs_<dcm>_write()` helpers built on
  the seqlock.
- **Start-up handshake** (generated `scheduler()`, line 556): the sim creates
  the block, fills the header, sets `state = RUNNING`, and stores `magic`
  **last** with a release store (line 578: "last: DCMs may go"). A DCM checks
  `refs_shm_check()` (line 369): magic (acquire load), layout hash and size.
  This is the **publish pattern**: nothing is visible as "ready" until all of
  it is written. On exit the sim sets `state = STOPPED` (line 600).
- **Layout hash:** an FNV-1a hash of the config and DCM headers is baked into
  both the sim and each DCM. A DCM built from a different config refuses to
  attach. Same idea as an interface control document (ICD) version check.
- **Per-frame I/O order** (lambda at line 593): `writePhysicalOutputs(t)`
  (line 508, sim to DCM) then `readPhysicalInputs()` (line 478, DCM to sim),
  around each model step. That is the classic **sense, compute, actuate**
  frame of a flight loop.
- **I/O rate dividers** (`divider()`, line 540): each DCM exchanges at its
  `io_cycle` (Hz), which must be the base rate divided by an integer, with a
  warning otherwise. Harmonic rates again.
- **Frame counter:** `hdr.frame` is incremented with a release store every
  step, a heartbeat readers can watch.
- `refs/sim/refs_io.hpp`: the copy routines. Names are resolved once, at
  start-up, through the Simulink C API (`bind()`, line 65); in the loop,
  `copy()` is a function-pointer call to a memcpy or a typed loop. The
  `extern` binding (`assign()`, line 96) checks types and sizes at compile
  time with `static_assert`.

## 9. A DCM: separate process, polling consumer

**Where:** `refs/dcm/orbit2viewer.cpp`.

**What it does:**

- Attach loop (line 79): retry `refs_shm_attach` every 100 ms up to
  `--wait` seconds, wait for `RUNNING`, reject a layout mismatch, and detach
  from a finished run (`STOPPED`) to wait for a new one.
- Main loop (line 128): read the latest consistent frame with the seqlock,
  skip it if the sequence number did not change, detect **missed frames**
  from gaps in the payload's update count (line 134), build a telemetry
  packet, seal it with the CRC, send it over UDP. It stops when the sim's
  state becomes `STOPPED`.
- It **polls** at about 1 kHz (`sleepMs(1)`, line 156) for frames that come
  at 20 Hz.

**Concepts:** process isolation (a DCM crash cannot corrupt the sim's
stack or heap; ARINC 653 spatial partitioning is the flight version),
start-up ordering without a fixed launch order, and **polling vs.
event-driven** consumption. The polling here is the simplest correct choice;
see the last section for the semaphore or futex that would replace it.

## 10. Non-blocking network I/O

**Where:** `refs/sim/cse/udp.hpp`, `refs/sim/cse/udp.cpp`.

**What it does:** the socket is set non-blocking (`O_NONBLOCK`, line 116;
`FIONBIO` on Windows). `udpSend` never stalls the real-time loop: if the send
buffer is full the datagram is dropped and counted. `udpReceive` waits at
most its timeout with `poll()` (line 192; `select()` on Windows).

**Concept:** a real-time task must never make a call that can block for an
unbounded time. Every wait has a timeout.

## 11. Telemetry packet: fixed layout, CRC, sequence counter

**Where:** `refs/sim/cse/telemetry.hpp`. Sender in
`refs/sim/cse/telemetry.cpp` (`Sender::onStep`, line 117). Unit test
`refs/sim/cse/tests/test_telemetry.cpp`.

**What it does:**

- `AttitudePacket` (line 40) is a fixed 280-byte struct, little-endian, with
  explicit spare fields so there is **no hidden padding**;
  `static_assert(sizeof(AttitudePacket) == 280)` (line 66) breaks the build
  if the layout changes.
- `crc16()` (line 74): CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF), the
  same CRC as the CCSDS TM/TC frame error control field. Bitwise, no table,
  nothing to allocate; about 2 us per packet.
- `seal()` (line 91) sets the header and computes the CRC last; `check()`
  (line 104) validates length, magic, version and CRC, in that order, so the
  reason for a rejection is known.
- `seq` counts packets **built**, not sent, so a failed send shows up as a
  gap on the receiver.

**Concepts:** wire-format discipline (fixed size, explicit padding,
endianness stated), data integrity (CRC catches all 1- and 2-bit errors and
bursts up to 16 bits), loss detection (sequence counter), CCSDS space packet
analogues (packet sequence count, time code, error control field).

## 12. Threads, mutex, atomics: the 3D viewer's UDP receiver

**Where:** `refs/tools/orbit3dviewer/src/udpreceiver.hpp`,
`refs/tools/orbit3dviewer/src/udpreceiver.cpp`; consumer in
`refs/tools/orbit3dviewer/src/earthview.cpp` (`EarthView::tick()`, line 392,
`rx_->take()` at line 417, driven by a 16 ms `QTimer`, line 41).

This is the **only multithreaded code** in `refs/`. It is ground-side (GUI),
not real-time, but it shows the standard primitives.

**What it does:**

- **Thread spawning:** `start()` creates `std::thread(&UdpReceiver::run, this)`
  (line 16). The receive loop (line 40) runs on that thread so no datagram is
  lost while the GUI thread renders.
- **Atomic stop flag:** `std::atomic<bool> running_`. `stop()` (line 20) sets
  it to false and **joins** the thread. The receive call uses a 100 ms
  timeout (line 45) so the thread notices the flag quickly; a blocking
  receive without timeout would hang `join()`.
- **Mutex:** `std::mutex mutex_` with `std::lock_guard` (RAII lock) protects
  the packet queue and the error string (lines 10, 29, 36, 47, 60).
- **Producer/consumer queue:** the receiver thread pushes validated packets
  (line 61); the GUI thread moves them all out in `take()` (line 27) under the
  lock. The critical section is short (a vector insert and clear).
- **Bounded queue:** at most 100000 packets; if the GUI stalls the excess is
  dropped instead of growing memory without limit.
- **Atomic counters:** `valid_` / `invalid_` are `std::atomic` so the GUI can
  read them without the lock.

**Why no condition variable here:** the consumer is a GUI timer that wakes
every 16 ms anyway, so it never needs to be woken by the producer. If the
consumer had to react as soon as a packet arrived, you would add a
`std::condition_variable`: the producer calls `notify_one()` after the push,
and the consumer `wait()`s on it with a predicate (`!queue_.empty()`) under
the same mutex.

## 13. Signals and graceful shutdown

**Where:** `refs/sim/cse/scheduler.cpp:74` (`volatile std::sig_atomic_t
g_stopRequested`), handler `onSigint`, installed at line 325 and restored at
line 462; same pattern in `refs/dcm/orbit2viewer.cpp:45` and
`refs/sim/cse/tools/udp_monitor.cpp:20`.

**What it does:** Ctrl+C only sets a flag (the only thing a signal handler may
safely do). The loop checks it once per frame and stops cleanly, so the logs,
the hashes and the shared memory state (`STOPPED`) are written. On Linux,
`clock_nanosleep` returns `EINTR` on the signal and `sleepUntilNs` returns
early (line 174), so stopping does not wait for the next frame.

**Concept:** async-signal safety; controlled shutdown so a stop never leaves
shared state half-written. RTOS equivalent: a stop event or a task
notification checked at a known point in the frame.

## 14. Determinism: state hash and seeded noise

**Where:** `refs/sim/cse/state_hash.hpp`, `refs/sim/cse/state_hash.cpp`;
seed handling `applySeed()` in `refs/sim/cse/main.cpp:165`; per-variable
tracing `DetailRecorder` (same files) and `refs/sim/cse/tools/hash_trace.sh`.

**What it does:**

- `modelHash()` hashes the model's whole state (time, block outputs
  `MODEL_B`, discrete states and RNG seeds `MODEL_DW`, continuous states
  `MODEL_X`) with 64-bit FNV-1a over raw bytes. The `state hash` task records
  one hash every N steps into a preallocated array.
- `--seed n` adds `n * 1000` to every RandomNumber block's seed **before** the
  scheduler starts, so a Monte Carlo run is reproducible from (binary, seed).
- Checkpoints are indexed by step number and model time, never wall time, so
  pacing, load and parallel runs cannot change them.
- `--hash-detail` (`DetailRecorder`) also keeps one hash per C API variable
  (signals, states, parameters, each with its owning block path) at every
  checkpoint, plus one before the first step, in a table allocated at init.
  `tools/hash_trace.sh` compares two such files and lists the variables in
  the order they diverged, with the Simulink block and the line in the
  generated `cubesat_adcs.c` (found through the `'<Sn>'` system map in
  `cubesat_adcs.h`). This is a fault-isolation tool: the first variable to
  differ is where the difference entered.

**Concepts:** bit-exact determinism, golden-run regression, and the
cross-channel compare that redundant flight computers do on a state checksum
each frame (lockstep). Configuration is loaded before the loop starts, never
changed inside it.

## 15. Tests that check the real-time properties

**Where:** `refs/sim/cse/tests/`, run with `make test` in `refs/sim/cse`
(all three pass on this WSL checkout).

- `test_telemetry.cpp`: CRC check value 0x29B1, every single-bit error in a
  packet detected, truncation detected.
- `test_scheduler.sh`: 0 heap allocations in the loop; a task over its
  budget is reported; a frame longer than the period is reported as an
  overrun; a task within budget is not flagged (no false alarm).
- `test_determinism.sh`: two runs with the same seed give identical hashes at
  every checkpoint; a different seed gives different hashes.

## 16. Containers and parallel campaigns

**Where:** `refs/docker/Dockerfile`, `refs/docker/run_seeds.sh`,
`refs/docker/build_image.sh`.

- `run_seeds.sh` runs one `cse` **process** per seed, several at a time with
  `xargs -P`. Processes share nothing, so parallel runs cannot change each
  other's results; the script reruns the first seed alone and compares every
  hash to prove it.
- By default the runs use `--no-priority` and `--speed 0` (free-running, no
  pacing): throughput, not real-time timing.
- `--realtime` (or `--speed x`) paces every run against the wall clock and
  asks for `SCHED_FIFO` + `mlockall`. That needs `docker run --cap-add
  SYS_NICE --cap-add IPC_LOCK`, as root (a `--user` run drops the
  capabilities). The summary reports overruns, max start latency, max
  lateness and whether real-time priority was granted (`rt_prio`). Measured
  on this WSL machine, 4 parallel runs: max start latency 54 to 82 us with
  `SCHED_FIFO`, about 115 us without.
- The verify step reruns the first seed free-running and compares every
  hash, so a paced campaign also proves that pacing does not change results.

---

## What a port to a real RTOS would add

| This code (desktop) | RTOS equivalent | Notes |
|---|---|---|
| One thread, cyclic executive | One task per rate, preemptive (FreeRTOS `xTaskCreateStatic`, VxWorks `taskSpawn`) | Generate the model with `EnableMultiTasking` on (section 5) |
| `clock_nanosleep(TIMER_ABSTIME)` | `xTaskDelayUntil()`, or a timer interrupt giving a semaphore | |
| `SCHED_FIFO` priority 80 | Task priority set by rate-monotonic order | |
| Budget overrun *detected* | Budget *enforced* (ARINC 653 time partitions) | |
| Seqlock in POSIX shared memory | ARINC 653 sampling ports, or a seqlock / double buffer in a global | Keep it lock-free for the high-rate writer |
| DCM polls at 1 kHz | Block on a semaphore, event flag or task notification given by the writer | See below |
| `std::mutex` in the viewer | Mutex with **priority inheritance** (FreeRTOS mutexes have it; POSIX `PTHREAD_PRIO_INHERIT`) | Avoids priority inversion |
| Signal flag for stop | Task notification / event group | |
| No watchdog | Hardware or software watchdog kicked once per frame | A missed kick resets the computer |

### Where semaphores and condition variables would fit

The code has none today. These are the places they would go:

1. **Waking the DCM instead of polling** (`refs/dcm/orbit2viewer.cpp:156`).
   The sim would post a counting semaphore after each `writePhysicalOutputs`,
   and the DCM would block on it with a timeout. Across processes on Linux
   that is a POSIX named semaphore (`sem_open` / `sem_post` /
   `sem_timedwait`), a process-shared semaphore placed in the shared memory
   itself (`sem_init(&sem, 1, 0)`), or a futex on `hdr.frame`. The writer
   still never blocks (`sem_post` does not wait), so the sim keeps its
   timing. On FreeRTOS: `xSemaphoreGive` from the writer,
   `xSemaphoreTake(sem, timeout)` in the reader, or a direct-to-task
   notification.
2. **Event-driven consumer in the viewer**
   (`refs/tools/orbit3dviewer/src/udpreceiver.cpp`): a
   `std::condition_variable` next to `mutex_`, as described in section 12.
3. **Releasing the periodic loop from a timer** instead of sleeping: a timer
   interrupt (or `timerfd` on Linux) gives a binary semaphore each period and
   the frame task takes it. That is the usual RTOS structure.

## Suggested reading order

1. `refs/sim/cse/scheduler.hpp` (definitions and the RTOS comparison in the
   header comment), then `refs/sim/cse/scheduler.cpp`.
2. `refs/sim/cse/main.cpp` from line 197 (task setup).
3. `refs/shm/refs_seqlock.h`, then `refs/shm/refs_shm.c`.
4. `refs/sim/build/gen/refs_shm_layout.h` and `scheduler2.cpp` after a
   `make` in `refs/sim` (easier to read than the generator), then
   `refs/dcm/orbit2viewer.cpp`.
5. `refs/sim/cse/telemetry.hpp`, then
   `refs/tools/orbit3dviewer/src/udpreceiver.cpp`.
