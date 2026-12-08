# Compressed images (src/graphics/image: compression, their layout, DDS files) and tools/texture_compressor, built and
# run on the build machine:
#     make -C tests/image_host        builds build/tests/image_host/image_host and the compressor, and runs them
# It compiles the image module's sources that build on any machine with the host's clang++ (LLVM 21 from XODK_LLVM, as
# make/toolchain.mk finds it), with the public headers as the SDK ships them, and prints a PASS or FAIL line per check;
# the run fails when one fails.

XODK := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
XODK_LLVM ?= /opt/llvm-21.1.8
HOST_CXX ?= $(if $(wildcard $(XODK_LLVM)/bin/clang++),$(XODK_LLVM)/bin/clang++,clang++)
BUILD := $(XODK)/build/tests/image_host
IMAGE := $(XODK)/src/graphics/image

LIBRARY_SOURCES := $(addprefix $(IMAGE)/,block_compression.cpp compressed_images.cpp dds_files.cpp file_reading.cpp)
SOURCES := $(LIBRARY_SOURCES) $(XODK)/tests/image_host/main.cpp
COMPRESSOR_SOURCES := $(LIBRARY_SOURCES) $(XODK)/tools/texture_compressor/main.cpp
HEADERS := $(IMAGE)/image.hpp $(IMAGE)/image_private.h
# The public headers as the SDK ships them (staged by `make headers` in the source tree), the private ones from src.
STAGED_INCLUDE := $(XODK)/build/sdk/xodk/include
FLAGS := -std=c++23 -O1 -g -Wall -Wextra -Werror -I$(STAGED_INCLUDE) -I$(XODK)/src -isystem $(XODK)/third_party/stb

.PHONY: all run clean
all: run

$(BUILD)/image_host: $(SOURCES) $(HEADERS) $(lastword $(MAKEFILE_LIST))
	$(MAKE) --no-print-directory -C $(XODK) headers
	@mkdir -p $(@D)
	$(HOST_CXX) $(FLAGS) $(SOURCES) -o $@

# The compressor as tools/tools.mk builds it, with this test's warnings.
$(BUILD)/texture_compressor: $(COMPRESSOR_SOURCES) $(HEADERS) $(lastword $(MAKEFILE_LIST))
	$(MAKE) --no-print-directory -C $(XODK) headers
	@mkdir -p $(@D)
	$(HOST_CXX) $(FLAGS) $(COMPRESSOR_SOURCES) -o $@

run: $(BUILD)/image_host $(BUILD)/texture_compressor
	timeout 120 $(BUILD)/image_host $(BUILD)/texture_compressor

clean:
	rm -rf $(BUILD)
