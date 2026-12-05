# Makefile - builds the cse harness (main.cpp + mainModel GRT code).
#
# Detects the platform and includes the matching setup file:
#   Windows -> setupWindows.mk   (run "make" from cmd: make.bat calls mingw32-make)
#   Linux   -> setupLinux.mk
#
# Targets:  all (default), run, clean
# Override on the command line if needed, e.g.
#   make CODEGEN_DIR=../path/to/codegen MATLAB_ROOT=/usr/local/MATLAB/R2023b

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
MODEL       := mainModel
# Use the codegen copy next to this Makefile if there is one, otherwise the
# folder MATLAB generates into.
ifneq ($(wildcard codegen/$(MODEL)_grt_rtw),)
  CODEGEN_DIR ?= codegen
else
  CODEGEN_DIR ?= ../../../mathworks-dev/variable-access/codegen
endif
MODEL_DIR   := $(CODEGEN_DIR)/$(MODEL)_grt_rtw
BUILD_DIR   ?= build
TARGET      := $(BUILD_DIR)/cse$(EXE)

# Generated sources (found through vpath) and the MATLAB-side rt_logging.c.
MODEL_SRCS  := $(MODEL).c $(MODEL)_data.c rtGetInf.c rtGetNaN.c rt_nonfinite.c
RT_LOGGING  := $(MATLAB_ROOT)/rtw/c/src/rt_logging.c

OBJS := $(BUILD_DIR)/main.o \
        $(patsubst %.c,$(BUILD_DIR)/%.o,$(MODEL_SRCS)) \
        $(BUILD_DIR)/rt_logging.o

vpath %.c $(MODEL_DIR)

# Same defines as the generated $(MODEL).mk
DEFINES := -DMODEL=$(MODEL) -DNUMST=1 -DNCSTATES=0 -DHAVESTDIO -DRT -DUSE_RTMODEL \
           -DCLASSIC_INTERFACE=0 -DALLOCATIONFCN=0 -DMAT_FILE=1 -DONESTEPFCN=1 \
           -DTERMFCN=1 -DMULTI_INSTANCE_CODE=0 -DINTEGER_CODE=0 -DMT=0 -DTID01EQ=0

# MATLAB_ROOT may contain spaces ("Program Files"), hence the quotes.
INCLUDES := -I$(MODEL_DIR) -I$(CODEGEN_DIR) \
            -I"$(MATLAB_ROOT)/extern/include" \
            -I"$(MATLAB_ROOT)/simulink/include" \
            -I"$(MATLAB_ROOT)/rtw/c/src"

CFLAGS   ?= -O2 -Wall
CXXFLAGS ?= -O2 -Wall -Wextra -std=c++11
CFLAGS   += -fwrapv $(DEFINES) $(INCLUDES)
CXXFLAGS += -fwrapv $(DEFINES) $(INCLUDES)
LDFLAGS  += $(PLATFORM_LDFLAGS)
LDLIBS   += $(PLATFORM_LDLIBS) -lm

# ---------------------------------------------------------------------------
# Rules
# ---------------------------------------------------------------------------
.PHONY: all run clean

all: $(TARGET)

# Link with the C++ driver, since main.cpp is C++.
$(TARGET): $(OBJS)
	$(CXX) $(LDFLAGS) -o $@ $(OBJS) $(LDLIBS)

$(BUILD_DIR)/main.o: main.cpp | $(BUILD_DIR)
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
