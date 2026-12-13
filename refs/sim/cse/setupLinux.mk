# setupLinux.mk - Linux settings, included by Makefile.
#
# Tested on WSL2 Ubuntu 24.04, gcc/g++ 13.3, GNU make 4.3, MATLAB R2023b.
# Run "make", "make run", "make monitor", "make clean" from this folder.
# The Makefile's POSIX defaults apply (mkdir -p, rm -rf, no .exe).
#
# Generate the model code on Linux (slbuild in MATLAB on Linux) so the
# generated cubesat_adcs.mk uses the "GNU gcc/g++ | gmake (64-bit Linux)"
# toolchain. Code generated on Windows (MinGW) also compiles here, but
# regenerate it if anything looks off.

# Toolchain: gcc / g++ from PATH (make's defaults are cc / g++).
CC  := gcc
CXX := g++

# MATLAB install: only its headers are used (extern/include, simulink/include,
# rtw/c/src) plus rtw/c/src/rt_logging.c when MatFileLogging is on.
# Override with: make MATLAB_ROOT=/path/to/MATLAB/R2023b
MATLAB_ROOT ?= /usr/local/MATLAB/R2023b

# Same target flags as the generated cubesat_adcs.mk: -fPIC is not needed for
# an executable. -msse2 is the x86-64 default, kept for parity with Windows
# (the generated code uses SSE2 intrinsics in the MEKF).
PLATFORM_CFLAGS  := -m64 -msse2

# The model needs no MATLAB or toolbox library (LIBS and SYSTEM_LIBS in the
# generated .mk are empty). The harness needs only libc / libstdc++ / libm.
# -pthread is there for std::thread / std::chrono in the scheduler; harmless
# if unused. No sockets library: BSD sockets are in libc.
PLATFORM_LDFLAGS := -m64 -pthread
PLATFORM_LDLIBS  :=
