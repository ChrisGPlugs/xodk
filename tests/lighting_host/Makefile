# The lighting coefficients' tests (src/graphics/gpu/lighting_curves.cpp), built and run on the build machine:
#     make -C tests/lighting_host        builds build/tests/lighting_host/lighting_host and runs it
# It compiles the coefficients' source with the host's clang++ (LLVM 21 from XODK_LLVM, as make/toolchain.mk finds it)
# and prints a PASS or FAIL line per check; the run fails when one fails.

XODK := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
XODK_LLVM ?= /opt/llvm-21.1.8
HOST_CXX ?= $(if $(wildcard $(XODK_LLVM)/bin/clang++),$(XODK_LLVM)/bin/clang++,clang++)
BUILD := $(XODK)/build/tests/lighting_host

SOURCES := \
    $(XODK)/src/graphics/gpu/lighting_curves.cpp \
    $(XODK)/tests/lighting_host/main.cpp
# The public headers as the SDK ships them (staged by `make headers` in the source tree), the private ones from src.
STAGED_INCLUDE := $(XODK)/build/sdk/xodk/include
HEADERS := $(XODK)/src/graphics/gpu/gpu.hpp
FLAGS := -std=c++23 -O1 -g -Wall -Wextra -Werror -I$(STAGED_INCLUDE) -I$(XODK)/src

.PHONY: all run clean
all: run

$(BUILD)/lighting_host: $(SOURCES) $(HEADERS) $(lastword $(MAKEFILE_LIST))
	$(MAKE) --no-print-directory -C $(XODK) headers
	@mkdir -p $(@D)
	$(HOST_CXX) $(FLAGS) $(SOURCES) -o $@

run: $(BUILD)/lighting_host
	timeout 60 $(BUILD)/lighting_host

clean:
	rm -rf $(BUILD)
