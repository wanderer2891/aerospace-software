# Makefile - builds REFS: the cse simulation with a generated scheduler that
# shares data with Data Communication Managers (DCMs) through shared memory.
#
#   refs/mmap/mmap.cpp      -> build/mmap               (code generator, host tool)
#   $(CONFIG)/config_esim   -> build/gen/scheduler2.cpp  (mmap)
#                              build/gen/refs_shm_layout.h
#   cse/main.cpp + cse sources + scheduler2.cpp + model -> build/refs
#       cse/scheduler.cpp is compiled as cse_scheduler (-Dscheduler=cse_scheduler):
#       scheduler2.cpp's scheduler() wraps it, so cse's sources are untouched and
#       cse itself (cse/Makefile -> cse/build/cse) still builds as before.
#   ../dcm/<name>.cpp + refs_shm  -> build/<name>        (one program per DCM)
#
# Targets:  all (default: refs + DCMs), refs, dcm, gen, run, clean, info
# Options:  make CONFIG=config_mid1  MODEL=cubesat_adcs  CODEGEN_DIR=...
#
# Platform settings come from cse/setupLinux.mk or cse/setupWindows.mk
# (Windows: run from cmd with mingw32-make, as for cse).

CSE_DIR  := cse
SHM_DIR  := ../shm
DCM_DIR  := ../dcm
MMAP_DIR := ../mmap

ifeq ($(OS),Windows_NT)
  PLATFORM := windows
  include $(CSE_DIR)/setupWindows.mk
else
  PLATFORM := linux
  include $(CSE_DIR)/setupLinux.mk
  # shm_open / shm_unlink: in libc since glibc 2.34, in librt before (harmless now).
  PLATFORM_LDLIBS += -lrt
endif

EXE             ?=
PLATFORM_CFLAGS ?=
MKDIR           ?= mkdir -p $1
RMDIR           ?= rm -rf $1
FIXPATH         ?= $1

ifeq ($(strip $(MATLAB_ROOT)),)
  $(error MATLAB_ROOT is not set. Pass it on the command line, e.g. make MATLAB_ROOT=/usr/local/MATLAB/R2023b)
endif

# ---------------------------------------------------------------------------
# Configuration and model
# ---------------------------------------------------------------------------
CONFIG      ?= config_mid1
CONFIG_FILE := $(CONFIG)/config_esim

MODEL       ?= cubesat_adcs
ifneq ($(wildcard $(CSE_DIR)/codegen/$(MODEL)_grt_rtw),)
  CODEGEN_DIR ?= $(CSE_DIR)/codegen
else
  CODEGEN_DIR ?= ../../mathworks-dev/cubeSat
endif
MODEL_DIR   := $(CODEGEN_DIR)/$(MODEL)_grt_rtw
GEN_MK      := $(MODEL_DIR)/$(MODEL).mk
ifeq ($(wildcard $(GEN_MK)),)
  $(error $(GEN_MK) not found. Generate code first (slbuild('$(MODEL)')) or set CODEGEN_DIR)
endif

BUILD_DIR   ?= build
GEN_DIR     := $(BUILD_DIR)/gen
OBJ_DIR     := $(BUILD_DIR)/obj
MMAP        := $(BUILD_DIR)/mmap$(EXE)
TARGET      := $(BUILD_DIR)/refs$(EXE)

# DCM programs: every ../dcm/<name>.cpp (or .c) is a separate executable.
DCM_SRCS    := $(wildcard $(DCM_DIR)/*.cpp $(DCM_DIR)/*.c)
DCM_NAMES   := $(basename $(notdir $(DCM_SRCS)))
DCM_EXES    := $(addprefix $(BUILD_DIR)/,$(addsuffix $(EXE),$(DCM_NAMES)))

MODEL_SRCS  := $(notdir $(wildcard $(MODEL_DIR)/$(MODEL).c $(MODEL_DIR)/$(MODEL)_data.c \
                $(MODEL_DIR)/$(MODEL)_capi.c $(MODEL_DIR)/rtGetInf.c \
                $(MODEL_DIR)/rtGetNaN.c $(MODEL_DIR)/rt_nonfinite.c))
CSE_SRCS    := main.cpp matlab_api.cpp udp.cpp telemetry.cpp state_hash.cpp

GEN_DEFINES := $(filter -D%,$(file <$(GEN_MK)))
ifeq ($(strip $(GEN_DEFINES)),)
  $(error No -D defines found in $(GEN_MK). Is this GNU make 4.2 or newer?)
endif

ifneq ($(filter -DMAT_FILE=1,$(GEN_DEFINES)),)
  RT_LOGGING     := $(MATLAB_ROOT)/rtw/c/src/rt_logging.c
  RT_LOGGING_OBJ := $(OBJ_DIR)/rt_logging.o
endif

REFS_OBJS := $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(CSE_SRCS)) \
             $(OBJ_DIR)/cse_scheduler.o \
             $(OBJ_DIR)/scheduler2.o \
             $(OBJ_DIR)/refs_shm.o \
             $(patsubst %.c,$(OBJ_DIR)/%.o,$(MODEL_SRCS)) \
             $(RT_LOGGING_OBJ)

vpath %.c $(MODEL_DIR)

# -I. : refs_io.hpp, and the DCM headers, which the generated layout includes
#       by their path from this folder (e.g. config_mid1/./../../dcm/x.h).
MODEL_INCLUDES := -I$(MODEL_DIR) -I$(CODEGEN_DIR) \
                  -I"$(MATLAB_ROOT)/extern/include" \
                  -I"$(MATLAB_ROOT)/simulink/include" \
                  -I"$(MATLAB_ROOT)/rtw/c/src"
REFS_INCLUDES  := -I. -I$(GEN_DIR) -I$(SHM_DIR) -I$(CSE_DIR)
DCM_INCLUDES   := -I. -I$(GEN_DIR) -I$(SHM_DIR) -I$(CSE_DIR)

CFLAGS   ?= -O2 -Wall
CXXFLAGS ?= -O2 -Wall -Wextra -std=c++11
MODEL_CFLAGS   := $(CFLAGS)   -fwrapv $(PLATFORM_CFLAGS) $(GEN_DEFINES) $(MODEL_INCLUDES) -I$(CSE_DIR)
REFS_CXXFLAGS  := $(CXXFLAGS) -fwrapv $(PLATFORM_CFLAGS) $(GEN_DEFINES) $(REFS_INCLUDES) $(MODEL_INCLUDES)
DCM_CXXFLAGS   := $(CXXFLAGS) $(PLATFORM_CFLAGS) $(DCM_INCLUDES)
DCM_CFLAGS     := $(CFLAGS) -std=c99 $(PLATFORM_CFLAGS) $(DCM_INCLUDES)
SHM_CFLAGS     := $(CFLAGS) -std=c99 $(PLATFORM_CFLAGS) -I$(SHM_DIR)
LDFLAGS_ALL    := $(LDFLAGS) $(PLATFORM_LDFLAGS)
LDLIBS_ALL     := $(LDLIBS) $(PLATFORM_LDLIBS) -lm

LAYOUT_H    := $(GEN_DIR)/refs_shm_layout.h
SCHEDULER2  := $(GEN_DIR)/scheduler2.cpp

# ---------------------------------------------------------------------------
# Rules
# ---------------------------------------------------------------------------
.PHONY: all refs dcm gen run clean info FORCE

all: refs dcm

refs: $(TARGET)
dcm:  $(DCM_EXES)
gen:  $(SCHEDULER2)

# Code generator: a host tool, built with the same compiler.
$(MMAP): $(MMAP_DIR)/mmap.cpp | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) $(LDFLAGS_ALL) -o $@ $< $(LDLIBS_ALL)

# mmap runs every time (it is quick) but only rewrites a file whose content
# changed, so editing config_esim or a DCM header rebuilds what depends on it
# and nothing else.
# (No grouped target "&:": MinGW 8.1's make is 4.2.1. scheduler2.cpp carries
# the layout hash, so it changes whenever the layout header does.)
$(SCHEDULER2): $(MMAP) $(CONFIG_FILE) FORCE | $(GEN_DIR)
	$(call FIXPATH,$(MMAP)) $(CONFIG_FILE) $(GEN_DIR)

$(LAYOUT_H): $(SCHEDULER2) ;

FORCE:

$(TARGET): $(REFS_OBJS)
	$(CXX) $(LDFLAGS_ALL) -o $@ $(REFS_OBJS) $(LDLIBS_ALL)

# Every cse header: an object that includes one must be rebuilt when it
# changes (a stale SchedulerOptions layout in scheduler2.o is a silent ODR bug).
CSE_HEADERS := $(wildcard $(CSE_DIR)/*.hpp)

# cse sources, unchanged
$(OBJ_DIR)/%.o: $(CSE_DIR)/%.cpp $(CSE_HEADERS) | $(OBJ_DIR)
	$(CXX) $(REFS_CXXFLAGS) -c $< -o $@

# cse's timing loop, renamed so that scheduler2.cpp can wrap it
$(OBJ_DIR)/cse_scheduler.o: $(CSE_DIR)/scheduler.cpp $(CSE_HEADERS) | $(OBJ_DIR)
	$(CXX) $(REFS_CXXFLAGS) -Dscheduler=cse_scheduler -c $< -o $@

$(OBJ_DIR)/scheduler2.o: $(SCHEDULER2) $(LAYOUT_H) refs_io.hpp $(CSE_HEADERS) | $(OBJ_DIR)
	$(CXX) $(REFS_CXXFLAGS) -c $(SCHEDULER2) -o $@

$(OBJ_DIR)/refs_shm.o: $(SHM_DIR)/refs_shm.c $(SHM_DIR)/refs_shm.h | $(OBJ_DIR)
	$(CC) $(SHM_CFLAGS) -c $< -o $@

$(OBJ_DIR)/%.o: %.c | $(OBJ_DIR)
	$(CC) $(MODEL_CFLAGS) -c $< -o $@

$(OBJ_DIR)/rt_logging.o: | $(OBJ_DIR)
	$(CC) $(MODEL_CFLAGS) -c "$(RT_LOGGING)" -o $@

# DCMs: C++ or C, linked with the shm layer and cse's UDP helpers.
$(BUILD_DIR)/%$(EXE): $(DCM_DIR)/%.cpp $(LAYOUT_H) $(CSE_HEADERS) $(OBJ_DIR)/refs_shm.o $(OBJ_DIR)/udp.o
	$(CXX) $(DCM_CXXFLAGS) $(LDFLAGS_ALL) -o $@ $< $(OBJ_DIR)/refs_shm.o $(OBJ_DIR)/udp.o $(LDLIBS_ALL)

$(BUILD_DIR)/%$(EXE): $(DCM_DIR)/%.c $(LAYOUT_H) $(OBJ_DIR)/refs_shm.o
	$(CC) $(DCM_CFLAGS) $(LDFLAGS_ALL) -o $@ $< $(OBJ_DIR)/refs_shm.o $(LDLIBS_ALL)

$(BUILD_DIR) $(GEN_DIR) $(OBJ_DIR):
	$(call MKDIR,$(call FIXPATH,$@))

run: all
	$(call FIXPATH,$(TARGET))

clean:
	$(call RMDIR,$(call FIXPATH,$(BUILD_DIR)))

info:
	@echo CONFIG      = $(CONFIG_FILE)
	@echo MODEL_DIR   = $(MODEL_DIR)
	@echo DCMs        = $(DCM_NAMES)
	@echo MATLAB_ROOT = $(MATLAB_ROOT)
