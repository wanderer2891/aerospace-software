# REFS - Reconfigurable Engineering Flight Simulator

REFS runs the same simulation as cse (`sim/cse`), but shares data with
**Data Communication Managers (DCMs)** through one block of shared memory.
cse is not modified: REFS reuses cse's `main.cpp` and replaces only its
`scheduler()` with a generated one.

```
refs/
  mmap/mmap.cpp              code generator (config_esim -> scheduler2.cpp + mega struct)
  shm/refs_shm.h/.c          thin shared-memory API (POSIX shm_open/mmap; Win32 CreateFileMapping)
  shm/refs_seqlock.h         single-writer sequence lock for each DCM block
  dcm/<name>.h               a DCM's struct, written by the DCM developer
  dcm/<name>.cpp             a DCM program (separate process)
  sim/config_mid1/config_esim  which sim variables go to which DCM field, and how often
  sim/refs_io.hpp            copy helpers used by the generated scheduler2.cpp
  sim/Makefile               builds mmap, runs it, builds build/refs and every DCM
  sim/cse/                   the cse harness (unchanged; still builds build/cse on its own)
```

## How it fits together

1. `build/mmap config_mid1/config_esim build/gen` reads the config and writes
   - `build/gen/refs_shm_layout.h`: the mega struct `refs_shm_t`. For each DCM
     section it holds two blocks of the DCM's own struct, each behind a
     sequence lock: `toDcm` (sim writes, DCM reads) and `fromDcm` (DCM writes,
     sim reads). Plus inline `refs_<name>_read()` / `refs_<name>_write()` for DCMs.
   - `build/gen/scheduler2.cpp`: `scheduler()` creates the shared memory,
     binds every mapped variable, then runs cse's timing loop with
     `readPhysicalInputs()` -> `<model>_step()` -> `writePhysicalOutputs()`,
     each section at its `io_cycle`.
2. `build/refs` = cse's `main.cpp`, `matlab_api`, `udp`, `telemetry`, the model
   code, `scheduler2.cpp`, and cse's `scheduler.cpp` compiled as
   `cse_scheduler` (`-Dscheduler=cse_scheduler`), which scheduler2 wraps. So
   pacing, overrun detection and every cse option (`--stop`, `--speed`,
   `--udp`, `--watch` ...) work unchanged.
3. Each DCM is its own program: it attaches to the shared memory
   (`refs_shm_attach`), checks the layout hash (`refs_shm_check`), and
   reads/writes its section.

The first DCM, `orbit2viewer`, reads the orbit (`orbitState.*`) at 20 Hz and
sends it to the 3D orbit viewer as a cse telemetry packet, so the viewer gets
the orbit from the DCM instead of from cse.

## Build and run (Linux)

```
cd refs/sim
make                        # build/mmap, build/gen/*, build/refs, build/orbit2viewer
```

Three terminals:

```
cd refs/tools/orbit3dviewer && ./build/orbit3dviewer     # or: refs/sim/cse/build/udp_monitor
cd refs/sim && ./build/orbit2viewer                      # waits for the sim
cd refs/sim && ./build/refs --stop 600
```

`orbit2viewer` options: `--udp host:port` (default 127.0.0.1:5005),
`--shm name`, `--wait s`. It exits when the sim stops. The shared memory
name is `shm_name` in the config (`/refs_mid1`); the `REFS_SHM_NAME`
environment variable overrides it for both sides.

## config_esim

See the comments at the top of `sim/config_mid1/config_esim`. Per section:
the DCM header path (relative to the config), `io_cycle` in Hz, optional
`struct` and `binding`, then `<sim variable> <alias> [out|in]` lines.

Bindings:
- `capi` (default): sim variables by their C API name (`orbitState.r_eci`,
  `sc.T_dist`), resolved once at start-up; element counts are checked against
  the DCM fields. Works with the model as it is today.
- `extern`: sim variables as C expressions on the generated code's globals,
  compiled into scheduler2.cpp, checked at compile time. This is the mode for
  Data Stores exported as globals (`ExportedGlobal` storage class), e.g.
  `gncBus.gncBusState.guidanceEnabled  guidanceEnabled`. It also works today
  on the GRT block-output struct, e.g. `cubesat_adcs_B.orbitState.r_eci`.

`in` mappings (DCM -> sim) are applied before the model step. On a plain
signal the step overwrites them; use them for parameters, states or Data Stores.

## Adding a DCM

1. Write `refs/dcm/<name>.h` with a plain C struct (`<name>_t`, arithmetic
   fields or fixed-size arrays).
2. Add a section to `config_esim`.
3. Write `refs/dcm/<name>.cpp` (or `.c`): attach, `refs_shm_check`, then
   `refs_<name>_read` / `refs_<name>_write`. `make` builds it as `build/<name>`.

Any change to the config or a DCM header changes the layout hash: rebuild refs
and the DCMs together (`make` does both).

## Build and run (Windows)

MinGW 8.1 (`C:\mingw81\bin`) and MATLAB R2023b headers, as for cse. The
Makefile includes `cse/setupWindows.mk`; `make.bat` puts MinGW on PATH for
that call and runs `mingw32-make` (set `MINGW_BIN` if MinGW is elsewhere).

```
cd refs\sim
make                        :: build\mmap.exe, build\gen\*, build\refs.exe, build\orbit2viewer.exe
```

Three cmd windows, from the repo root:

```
refs\tools\orbit3dviewer\build\Release\orbit3dviewer.exe   :: or: refs\sim\cse\build\udp_monitor.exe
cd refs\sim && build\orbit2viewer.exe                       :: waits for the sim
cd refs\sim && build\refs.exe --stop 600
```

The shared memory is a Win32 file mapping (`CreateFileMapping`); the name
`/refs_mid1` becomes `Local\refs_mid1`. Options are the same as on Linux.

## Determinism, scheduling, telemetry integrity, Monte Carlo

Added for the 2026-12-18 demo (cse, so refs gets them too):

- **State hash** (`sim/cse/state_hash.*`): FNV-1a 64 of the model's B, DW and X
  structs plus time, every `--hash-every` steps (default 20 = 1 s), kept in
  memory and written with `--hash-log file`. The final hash is printed after
  every run. `--seed n` adds n*1000 to every RandomNumber block's Seed.
  Windows and Linux builds give different hashes (from t = 4 s on: different
  compilers and libm); the same build always gives the same hashes.
  Hashes are taken at model time, not wall time, so pacing (`--speed`) and
  machine load never change them.
- **Tracing a divergence** (`--hash-detail file`, `sim/cse/tools/hash_trace.sh`):
  one hash per C API variable (signals, states, block and model parameters,
  with their block paths) at each checkpoint, plus a checkpoint before the
  first step. `hash_trace.sh a.csv b.csv` lists the variables that differ,
  first one first, with the Simulink block and the line of the generated C:

  ```
  cd sim/cse
  build/cse --speed 0 --stop 2 --hash-every 1 --seed 1 --hash-detail a.csv --overrun-log ""
  build/cse --speed 0 --stop 2 --hash-every 1 --seed 2 --hash-detail b.csv --overrun-log ""
  sh tools/hash_trace.sh a.csv b.csv
  ```
- **RTOS-style scheduler** (`sim/cse/scheduler.*`): a fixed table of periodic
  tasks after the model step, run by priority, with per-task budgets,
  frame overrun detection, load shedding and a count of heap allocations
  made inside the loop (must be 0). `--burn <us>` adds a synthetic 5 Hz task.
- **Telemetry v3** (`sim/cse/telemetry.hpp`): seq, sim time and a CRC-16
  (CCSDS CRC) on every packet; `seal()` on send, `check()` on receive.
- **Tests**: `cd sim/cse && make test` (telemetry unit test, scheduler test,
  run-twice determinism test).
- **Docker** (`docker/`): `build_image.ps1` (or `.sh`) stages the cse sources,
  the generated code and 7 MATLAB headers, builds `cubesat-sim` on Ubuntu
  24.04 and runs the tests during the build. Then

  ```
  docker run --rm -v "%CD%\mc_out:/out" cubesat-sim --seeds 1-16 --stop 86400
  ```

  runs 16 seeds in parallel (one process each, `xargs -P`), writes
  `summary.csv` (final hash, pointing and estimation error per seed) and
  reruns the first seed to check it reproduces. The image contains MathWorks
  headers: keep it local. On Linux/WSL: `sh docker/build_image.sh`, and
  `docker run --rm --user $(id -u):$(id -g) -v "$PWD/mc_out:/out" cubesat-sim ...`.

  Real time: `--realtime` (or `--speed x`) paces every run against the wall
  clock and adds overruns, max start latency, max lateness and `rt_prio`
  (SCHED_FIFO granted?) to `summary.csv`. Give the container the rights, as
  root, and keep `--stop` short (a run lasts `--stop` seconds):

  ```
  docker run --rm --cap-add SYS_NICE --cap-add IPC_LOCK -v "$PWD/mc_out:/out" \
      cubesat-sim --seeds 1-4 --stop 60 --realtime
  ```

  The verify step reruns the first seed free-running: matching hashes show
  that pacing does not change the results. `--detail` also writes
  `seed_<n>.detail.csv` for `hash_trace.sh`.
