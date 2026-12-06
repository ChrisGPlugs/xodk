# XODK Dash's settings-file editing, debugger line and title folders (sdk/tools/xodk_dash/extension_settings.cpp,
# debugger_line.cpp, dash_settings_text.cpp, on XODK's INI documents from src/runtime/files), built and run on the build
# machine:
#     make -C tests/xodk_dash_host        builds build/tests/xodk_dash_host/xodk_dash_host and runs it
# It compiles the sources with the host's clang++ (LLVM 21 from XODK_LLVM, as make/toolchain.mk finds it) and prints a
# PASS or FAIL line per check; the run fails when one fails.

XODK := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
XODK_LLVM ?= /opt/llvm-21.1.8
HOST_CXX ?= $(if $(wildcard $(XODK_LLVM)/bin/clang++),$(XODK_LLVM)/bin/clang++,clang++)
BUILD := $(XODK)/build/tests/xodk_dash_host

FILES := $(XODK)/src/runtime/files
SOURCES := \
    $(FILES)/safe_save/safe_save.cpp \
    $(FILES)/ini/ini.cpp \
    $(XODK)/sdk/tools/xodk_dash/extension_settings.cpp \
    $(XODK)/sdk/tools/xodk_dash/debugger_line.cpp \
    $(XODK)/sdk/tools/xodk_dash/dash_settings_text.cpp \
    $(XODK)/tests/xodk_dash_host/main.cpp
HEADERS := $(XODK)/sdk/tools/xodk_dash/extension_settings.hpp $(FILES)/ini/ini.hpp $(FILES)/safe_save/safe_save.hpp $(XODK)/sdk/tools/xodk_dash/debugger_line.hpp \
    $(XODK)/sdk/tools/xodk_dash/dash_settings.hpp
FLAGS := -std=c++23 -O1 -g -Wall -Wextra -Werror -I$(XODK)/sdk/tools/xodk_dash -I$(XODK)/src -I$(BUILD)/include

.PHONY: all run clean
all: run

# The INI and safe save headers where the SDK puts them (<xodk/runtime/files/ini.hpp>, ...).
$(BUILD)/include.stamp: $(lastword $(MAKEFILE_LIST))
	@mkdir -p $(BUILD)/include/xodk/runtime/files
	ln -sf $(FILES)/ini/ini.hpp $(FILES)/safe_save/safe_save.hpp $(BUILD)/include/xodk/runtime/files/
	touch $@

$(BUILD)/xodk_dash_host: $(SOURCES) $(HEADERS) $(BUILD)/include.stamp $(lastword $(MAKEFILE_LIST))
	@mkdir -p $(@D)
	$(HOST_CXX) $(FLAGS) $(SOURCES) -o $@

run: $(BUILD)/xodk_dash_host
	timeout 60 $(BUILD)/xodk_dash_host

clean:
	rm -rf $(BUILD)
