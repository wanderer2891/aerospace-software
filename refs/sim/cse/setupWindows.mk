# setupWindows.mk - Windows / MinGW 8.1 settings, included by Makefile.
#
# Use make.bat from this folder ("make", "make run", "make clean"): it puts
# C:\mingw81\bin on PATH for that call only and runs mingw32-make.exe.

# Toolchain location (make.bat exports MINGW_BIN; normalise to forward slashes).
MINGW_BIN ?= C:/mingw81/bin
MINGW_BIN := $(subst \,/,$(MINGW_BIN))

# Aliases to the MinGW tools.
#   gcc.exe / g++.exe are the same binaries as x86_64-w64-mingw32-gcc/g++.exe.
#   There is no make.exe in mingw81; mingw32-make.exe is GNU make (make.bat calls it).
CC       := $(MINGW_BIN)/gcc.exe
CXX      := $(MINGW_BIN)/g++.exe
MAKE_EXE := $(MINGW_BIN)/mingw32-make.exe

# MATLAB install (contains a space: the Makefile quotes it where it is used).
MATLAB_ROOT ?= C:/Program Files/MATLAB/R2023b

EXE := .exe

# Same target flags as the generated cubesat_adcs.mk (MinGW64 toolchain):
# -m64, and -msse2 because the generated code uses SSE2 intrinsics
# (emmintrin.h, _mm_loadu_pd) for some matrix products in the MEKF.
PLATFORM_CFLAGS  := -m64 -msse2

# -static: cse.exe runs without the MinGW DLLs (libstdc++, libgcc, winpthread) on PATH.
# winmm: timeBeginPeriod/timeEndPeriod used for 1 ms sleep granularity.
# ws2_32: Winsock, for the UDP telemetry (udp.cpp).
# The model itself needs no MATLAB or toolbox library: LIBS and SYSTEM_LIBS
# in the generated .mk are empty.
PLATFORM_LDFLAGS := -static -m64
PLATFORM_LDLIBS  := -lwinmm -lws2_32

# Run recipes with cmd.exe even if an sh.exe (e.g. Git for Windows) is on PATH,
# so the commands below behave the same on every machine.
SHELL := cmd.exe

# cmd.exe helpers ($1 = path, already converted with FIXPATH).
MKDIR   = if not exist "$1" mkdir "$1"
RMDIR   = if exist "$1" rmdir /s /q "$1"
FIXPATH = $(subst /,\,$1)
