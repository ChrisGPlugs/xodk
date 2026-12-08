# The OpenGL helpers' CPU parts, built and run on the build machine: the text helper's font texture and glyph layout
# (src/engines/opengl/text/text_layout.cpp) and the frame statistics' reports (src/engines/opengl/statistics/frame_report.cpp).
#     make -C tests/gl_text_statistics_host        builds build/tests/gl_text_statistics_host/gl_text_statistics_host and runs it
# It compiles those sources with the host's clang++ (LLVM 21 from XODK_LLVM, as make/toolchain.mk finds it) and prints
# a PASS or FAIL line per check; the run fails when one fails.

XODK := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
XODK_LLVM ?= /opt/llvm-21.1.8
HOST_CXX ?= $(if $(wildcard $(XODK_LLVM)/bin/clang++),$(XODK_LLVM)/bin/clang++,clang++)
BUILD := $(XODK)/build/tests/gl_text_statistics_host

SOURCES := \
    $(XODK)/src/engines/opengl/text/text_layout.cpp \
    $(XODK)/src/engines/opengl/statistics/frame_report.cpp \
    $(XODK)/tests/gl_text_statistics_host/main.cpp
# The public headers as the SDK ships them (staged by `make headers` in the source tree), the private ones from src.
STAGED_INCLUDE := $(XODK)/build/sdk/xodk/include
HEADERS := \
    $(XODK)/src/engines/opengl/text/text.hpp \
    $(XODK)/src/engines/opengl/text/text_layout.h \
    $(XODK)/src/engines/opengl/statistics/frame_statistics.hpp \
    $(XODK)/src/engines/opengl/statistics/frame_period.h \
    $(XODK)/src/graphics/gpu/overlay_font.inc
FLAGS := -std=c++23 -O1 -g -Wall -Wextra -Werror -I$(STAGED_INCLUDE) -I$(XODK)/src

.PHONY: all run clean
all: run

$(BUILD)/gl_text_statistics_host: $(SOURCES) $(HEADERS) $(lastword $(MAKEFILE_LIST))
	$(MAKE) --no-print-directory -C $(XODK) headers
	@mkdir -p $(@D)
	$(HOST_CXX) $(FLAGS) $(SOURCES) -o $@

run: $(BUILD)/gl_text_statistics_host
	timeout 60 $(BUILD)/gl_text_statistics_host

clean:
	rm -rf $(BUILD)
