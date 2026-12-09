# HANDOFF — Aerospace Software project (Julien)

## Goal
Test run-time access to variables of Simulink-generated code by name string (e.g. `"telemetryBus.var1"`), without recompiling. This means building a small Simulink model, generating GRT code, and driving it from a hand-written C++ harness. A separate track is a CubeSat attitude (ADCS) simulation in Simulink.

Working style: Julien wants **one key item at a time**. Environment: Windows PC `DJULZZ1982_PC`, MATLAB R2023b at `C:\Program Files\MATLAB\R2023b`, MinGW 8.1 at `C:\mingw81\bin`. That MinGW has `mingw32-make.exe` but no `make.exe`. Linux builds use gcc. The git repo is `C:\DEV\aerospace-software`.

## Current progress

### 1. Simulink project for telemetry codegen (done)
- Files: `/mnt/project-files/telemetry_codegen/setupProject.m`, `initEnvironment.m`. Julien keeps them in `proj1-scripts\`, and the model is in `proj1\`.
- `setupProject` creates or opens the project and adds `proj1` and `proj1-scripts` to the project path. It calls Julien's bus and config scripts, and it creates `proj1\mainModel_data.sldd` with `telemetryBus_t` and `main_cfg` (a Simulink.ConfigSet). It attaches the reference `main_cfg_ref` to `mainModel.slx` and makes it active. The base workspace stays clean, and files are saved only when something changed.
- Code generation output goes to `C:\DEV\aerospace-software\mathworks-dev\variable-access\codegen` and the cache to `...\variable-access\cache`.
- `initEnvironment.m` has no `addpath`. It removes stale paths, `cd`s into `proj1-scripts`, calls `setupProject`, and goes back to the original folder.
- Known: Julien's bus script may still be missing the `time` member, which would mean adding a third Bus Creator input.

### 2. C++ harness (done, not yet confirmed on Julien's PC)
- Folder: `C:\DEV\aerospace-software\refs\sim\cse`. Copies are in `/mnt/project-files/cse/`: `main.cpp`, `Makefile`, `make.bat`, `setupWindows.mk`, `setupLinux.mk`.
- `main.cpp` calls `mainModel_initialize()` and then `mainModel_step()` every 2 ms (the model step), using absolute deadlines and counting overruns. It loops until Ctrl+C, then calls `mainModel_terminate()` and `rt_StopDataLogging("mainModel.mat")` when `MAT_FILE==1`. `mainModel.h` is wrapped in `extern "C"`.
- Pacing: Windows uses `timeBeginPeriod(1)`, `Sleep` and then a spin. Linux uses `clock_nanosleep` with TIMER_ABSTIME.
- Build: run `make.bat` in cmd, which adds mingw81 to PATH for that call and runs `mingw32-make`. The Makefile includes `setupWindows.mk` when `OS=Windows_NT` and `setupLinux.mk` otherwise. It links with g++ and has the `all`, `run` and `clean` targets. It uses `cse\codegen` if that exists, else `mathworks-dev\variable-access\codegen`. Windows builds use `-static -lwinmm`.
- Sources: `main.cpp mainModel.c mainModel_data.c rtGetInf.c rtGetNaN.c rt_nonfinite.c <MATLAB>\rtw\c\src\rt_logging.c`. Defines come from `mainModel.mk`.
- Tested only with stubbed MATLAB headers: on Linux with g++ 13, and as a MinGW-w64 cross-compile. **It has not been run with real MATLAB headers or MinGW 8.1.**

### 3. CubeSat ADCS sim (done, Julien has a cleaned-up Goto/From version)
- Files: `/mnt/project-files/cubesat_adcs/` (see its README.md). On Julien's PC they are in `mathworks-dev\cubeSat`.
- The model is a 3U CubeSat with reaction wheels, a gyro at 10 Hz, a star tracker at 5 Hz, guidance (a 45° slew at t=100 s), a quaternion PD controller and a MEKF (`mekf_propagate.m` / `mekf_update.m`). Parameters and `main_cfg` are in `cubesat_adcs_data.sldd`.
- `cubesat_adcs_block_notes.txt` documents every block and input of Julien's Goto/From layout.
- **Do NOT run `setupCubeSat('Rebuild', true)`**, because it overwrites Julien's hand-cleaned model. Use plain `setupCubeSat`.

## What worked
- Building models by script with `add_block`/`add_line`, keeping parameters in a data dictionary and using a referenced `main_cfg`.
- Code-only generation through a config reference: either set `GenCodeOnly='on'` in the config script, or run `rtwbuild('mainModel','generateCodeOnly',true)`.
- Unconnected logged outputs: add a Terminator before naming the line.
- MATLAB Function blocks: set explicit output sizes and types. Stateful blocks need `ChartUpdate='DISCRETE'` plus `SampleTime`.
- Algebraic loop: split `q_true` normalization (`QNorm`) out of `PlantDyn` so it is fed only by the integrator.
- Checking control and MEKF math with a Python port before running it in Simulink.

## What didn't work
- `addpath` in `initEnvironment` before the project is open caused an error. Let the project manage the path.
- A stale Bus Creator kept the old names `signal1`/`signal2`. Fix it with Refresh in the block dialog.
- Remote file writes: Julien's PC blocks remote writing of `Makefile` and `make.bat` (he copies those by hand). Folder access to `mathworks-dev` was blocked once. A folder request prompt sometimes didn't appear, and re-requesting the exact path worked.
- Setting `SampleTime` alone on MATLAB Function blocks is ignored.

## Next steps
1. Confirm the `cse` harness builds and runs on Windows with MinGW 8.1 and the real R2023b headers (`make.bat`, `make.bat run`), and fix any errors.
2. Build the string-to-variable access layer (the actual goal). Generate it from the codegen C API (`rtwCAPI_*`, which needs C API generation for signals and parameters enabled in `main_cfg`) or from `codeDescriptor`/A2L. Expose lookups like `get("telemetryBus.var1")` that return address, type and size, and support read and optional write.
3. Add a way to query names at run time (CLI, stdin or a socket), and check that values change without rebuilding.
4. Optional: add `time` to `telemetryBus_t`, and decide whether to keep MatFileLogging on (MaxRows=0 grows memory).

## Open questions
- Did the `cse` build succeed on Julien's PC? (No report yet.)
- Which lookup backend does Julien prefer: the C API (`rtw_capi`) or an A2L/codeDescriptor-based table?
- Has `time` been added to the bus yet?
