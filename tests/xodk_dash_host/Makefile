# XODK Dash's settings-file editing, debugger line and title folders (sdk/tools/xodk_dash/settings_file.cpp,
# debugger_line.cpp, dash_settings_text.cpp), built and run on the build machine:
#     make -C tests/xodk_dash_host        builds build/tests/xodk_dash_host/xodk_dash_host and runs it
# It compiles the source with the host's clang++ (LLVM 21 from XODK_LLVM, as make/toolchain.mk finds it) and prints a
# PASS or FAIL line per check; the run fails when one fails.

XODK := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
XODK_LLVM ?= /opt/llvm-21.1.8
HOST_CXX ?= $(if $(wildcard $(XODK_LLVM)/bin/clang++),$(XODK_LLVM)/bin/clang++,clang++)
BUILD := $(XODK)/build/tests/xodk_dash_host

SOURCES := \
    $(XODK)/sdk/tools/xodk_dash/settings_file.cpp \
    $(XODK)/sdk/tools/xodk_dash/debugger_line.cpp \
    $(XODK)/sdk/tools/xodk_dash/dash_settings_text.cpp \
    $(XODK)/tests/xodk_dash_host/main.cpp
HEADERS := $(XODK)/sdk/tools/xodk_dash/settings_file.hpp $(XODK)/sdk/tools/xodk_dash/debugger_line.hpp \
    $(XODK)/sdk/tools/xodk_dash/dash_settings.hpp
FLAGS := -std=c++23 -O1 -g -Wall -Wextra -Werror -I$(XODK)/sdk/tools/xodk_dash

.PHONY: all run clean
all: run

$(BUILD)/xodk_dash_host: $(SOURCES) $(HEADERS) $(lastword $(MAKEFILE_LIST))
	@mkdir -p $(@D)
	$(HOST_CXX) $(FLAGS) $(SOURCES) -o $@

run: $(BUILD)/xodk_dash_host
	timeout 60 $(BUILD)/xodk_dash_host

clean:
	rm -rf $(BUILD)
