# Makefile - builds the cse harness (C++ sources + cubesat_adcs GRT code).
#
# Detects the platform and includes the matching setup file:
#   Windows -> setupWindows.mk   (run "make" from cmd: make.bat calls mingw32-make)
#   Linux   -> setupLinux.mk
#
# Targets:  all (default), run, monitor, test, clean, info
#   monitor: build/udp_monitor, prints the --udp attitude packets
#   test:    telemetry unit test, scheduler test, determinism test (tests/)
# Override on the command line if needed, e.g.
#   make MODEL=cubesat_adcs CODEGEN_DIR=../path/to/folder/with/<model>_grt_rtw
#
# Needs GNU make 4.2 or newer ($(file <...) reads the generated .mk).
# mingw32-make from MinGW 8.1 is 4.2.1.

ifeq ($(OS),Windows_NT)
  PLATFORM := windows
  include setupWindows.mk
else
  PLATFORM := linux
  include setupLinux.mk
endif

# ---------------------------------------------------------------------------
# Defaults (POSIX); the setup files override what differs.
# ---------------------------------------------------------------------------
EXE             ?=
PLATFORM_CFLAGS ?=
PLATFORM_LDFLAGS ?=
PLATFORM_LDLIBS ?=
MKDIR           ?= mkdir -p $1
RMDIR           ?= rm -rf $1
FIXPATH         ?= $1

ifeq ($(strip $(MATLAB_ROOT)),)
  $(error MATLAB_ROOT is not set. Pass it on the command line, e.g. make MATLAB_ROOT=/usr/local/MATLAB/R2023b)
endif

# ---------------------------------------------------------------------------
# Project
# ---------------------------------------------------------------------------
MODEL       ?= cubesat_adcs
# Use a codegen copy next to this Makefile if there is one, otherwise the
# folder MATLAB generates into (the model's folder).
ifneq ($(wildcard codegen/$(MODEL)_grt_rtw),)
  CODEGEN_DIR ?= codegen
else
  CODEGEN_DIR ?= ../../../mathworks-dev/cubeSat
endif
MODEL_DIR   := $(CODEGEN_DIR)/$(MODEL)_grt_rtw
GEN_MK      := $(MODEL_DIR)/$(MODEL).mk
BUILD_DIR   ?= build
TARGET      := $(BUILD_DIR)/cse$(EXE)
MONITOR     := $(BUILD_DIR)/udp_monitor$(EXE)
TEST_TM     := $(BUILD_DIR)/test_telemetry$(EXE)

ifeq ($(wildcard $(GEN_MK)),)
  $(error $(GEN_MK) not found. Generate code first (slbuild('$(MODEL)')) or set CODEGEN_DIR)
endif

# --- Generated C sources -----------------------------------------------------
# The same list as SRCS in the generated $(MODEL).mk, found through vpath.
# _capi.c is there when the C API is on (RTWCAPISignals etc. in main_cfg).
# rt_logging.c is only needed when MatFileLogging is on (MAT_FILE=1).
MODEL_SRCS  := $(notdir $(wildcard $(MODEL_DIR)/$(MODEL).c $(MODEL_DIR)/$(MODEL)_data.c \
                $(MODEL_DIR)/$(MODEL)_capi.c $(MODEL_DIR)/rtGetInf.c \
                $(MODEL_DIR)/rtGetNaN.c $(MODEL_DIR)/rt_nonfinite.c))

# --- Hand-written C++ sources (picked up as they are added) ------------------
CXX_SRCS    := $(wildcard main.cpp scheduler.cpp matlab_api.cpp udp.cpp telemetry.cpp state_hash.cpp)

# --- Defines -----------------------------------------------------------------
# Taken from the generated $(MODEL).mk, so NUMST, NCSTATES, TID01EQ, MAT_FILE
# and friends always match the code (they change when rates or states change).
GEN_DEFINES := $(filter -D%,$(file <$(GEN_MK)))
ifeq ($(strip $(GEN_DEFINES)),)
  $(error No -D defines found in $(GEN_MK). Is this GNU make 4.2 or newer?)
endif
DEFINES     := $(GEN_DEFINES)

ifneq ($(filter -DMAT_FILE=1,$(DEFINES)),)
  RT_LOGGING := $(MATLAB_ROOT)/rtw/c/src/rt_logging.c
  RT_LOGGING_OBJ := $(BUILD_DIR)/rt_logging.o
endif

OBJS := $(patsubst %.cpp,$(BUILD_DIR)/%.o,$(CXX_SRCS)) \
        $(patsubst %.c,$(BUILD_DIR)/%.o,$(MODEL_SRCS)) \
        $(RT_LOGGING_OBJ)

vpath %.c $(MODEL_DIR)

# Same include folders as the generated $(MODEL)_comp.rsp.
# simulink/include has rtw_capi.h / rtw_modelmap.h (C API),
# extern/include has tmwtypes.h, rtw/c/src has rtw_continuous.h / rtw_solver.h.
# MATLAB_ROOT may contain spaces ("Program Files"), hence the quotes.
INCLUDES := -I. -I$(MODEL_DIR) -I$(CODEGEN_DIR) \
            -I"$(MATLAB_ROOT)/extern/include" \
            -I"$(MATLAB_ROOT)/simulink/include" \
            -I"$(MATLAB_ROOT)/rtw/c/src"

CFLAGS   ?= -O2 -Wall
CXXFLAGS ?= -O2 -Wall -Wextra -std=c++11
# "override" keeps these even when CFLAGS/CXXFLAGS are given on the command line.
override CFLAGS   += -fwrapv $(PLATFORM_CFLAGS) $(DEFINES) $(INCLUDES)
override CXXFLAGS += -fwrapv $(PLATFORM_CFLAGS) $(DEFINES) $(INCLUDES)
override LDFLAGS  += $(PLATFORM_LDFLAGS)
override LDLIBS   += $(PLATFORM_LDLIBS) -lm

# ---------------------------------------------------------------------------
# Rules
# ---------------------------------------------------------------------------
.PHONY: all run monitor test clean info

all: $(TARGET)

# Link with the C++ driver, since the harness is C++.
$(TARGET): $(OBJS)
	$(CXX) $(LDFLAGS) -o $@ $(OBJS) $(LDLIBS)

# UDP monitor: a separate small program (no model code).
monitor: $(MONITOR)

$(MONITOR): tools/udp_monitor.cpp $(wildcard *.hpp) $(BUILD_DIR)/udp.o
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ tools/udp_monitor.cpp $(BUILD_DIR)/udp.o $(LDLIBS)

# Tests: the unit test, then the two scripts against build/cse.
ifeq ($(PLATFORM),windows)
  RUN_TEST = tests\$1.bat
else
  RUN_TEST = sh tests/$1.sh
endif

test: $(TARGET) $(TEST_TM)
	$(call FIXPATH,$(TEST_TM))
	$(call RUN_TEST,test_scheduler)
	$(call RUN_TEST,test_determinism)

$(TEST_TM): tests/test_telemetry.cpp telemetry.hpp | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ tests/test_telemetry.cpp $(LDLIBS)

# Rebuild on any header change (simple and safe for a handful of files).
$(BUILD_DIR)/%.o: %.cpp $(wildcard *.hpp) | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD_DIR)/%.o: %.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

# rt_logging.c lives under MATLAB_ROOT, whose path can contain spaces, which
# make cannot handle in a prerequisite list. So it is compiled by an explicit
# rule with the path quoted in the recipe. (Run "make clean" after changing it.)
$(BUILD_DIR)/rt_logging.o: | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c "$(RT_LOGGING)" -o $@

$(BUILD_DIR):
	$(call MKDIR,$(call FIXPATH,$@))

run: $(TARGET)
	$(call FIXPATH,$(TARGET))

clean:
	$(call RMDIR,$(call FIXPATH,$(BUILD_DIR)))

# Prints what the build will use, without building.
info:
	@echo MODEL       = $(MODEL)
	@echo MODEL_DIR   = $(MODEL_DIR)
	@echo MODEL_SRCS  = $(MODEL_SRCS)
	@echo CXX_SRCS    = $(CXX_SRCS)
	@echo DEFINES     = $(DEFINES)
	@echo MATLAB_ROOT = $(MATLAB_ROOT)
