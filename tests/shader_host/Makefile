# The shader assemblers' tests (src/graphics/shader/shader.hpp), built and run on the build machine:
#     make -C tests/shader_host        builds build/tests/shader_host/shader_host and runs it
# It compiles the assemblers' own sources (src/graphics/shader) with the host's clang++ (LLVM 21 from XODK_LLVM, as
# make/toolchain.mk finds it) and prints a PASS or FAIL line per check; the run fails when one fails.

XODK := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
XODK_LLVM ?= /opt/llvm-21.1.8
HOST_CXX ?= $(if $(wildcard $(XODK_LLVM)/bin/clang++),$(XODK_LLVM)/bin/clang++,clang++)
BUILD := $(XODK)/build/tests/shader_host

SOURCES := \
    $(XODK)/src/graphics/shader/text_reader.cpp \
    $(XODK)/src/graphics/shader/vertex_program_text.cpp \
    $(XODK)/src/graphics/shader/vertex_program_arb.cpp \
    $(XODK)/src/graphics/shader/vertex_program_encoder.cpp \
    $(XODK)/src/graphics/shader/vertex_program.cpp \
    $(XODK)/src/graphics/shader/pixel_setup.cpp \
    $(XODK)/src/graphics/shader/pixel_setup_text.cpp \
    $(XODK)/tests/shader_host/arb_vertex_programs.cpp \
    $(XODK)/tests/shader_host/main.cpp
# The public headers as the SDK ships them (staged by `make headers` in the source tree), the private ones from src.
STAGED_INCLUDE := $(XODK)/build/sdk/xodk/include
HEADERS := $(XODK)/src/graphics/shader/shader.hpp $(XODK)/src/graphics/shader/shader_private.h $(XODK)/tests/shader_host/arb_vertex_programs.h
FLAGS := -std=c++23 -O1 -g -Wall -Wextra -Werror -I$(STAGED_INCLUDE) -I$(XODK)/src

.PHONY: all run clean
all: run

$(BUILD)/shader_host: $(SOURCES) $(HEADERS) $(lastword $(MAKEFILE_LIST))
	$(MAKE) --no-print-directory -C $(XODK) headers
	@mkdir -p $(@D)
	$(HOST_CXX) $(FLAGS) $(SOURCES) -o $@

run: $(BUILD)/shader_host
	timeout 60 $(BUILD)/shader_host

clean:
	rm -rf $(BUILD)
