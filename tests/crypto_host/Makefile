# The crypto area (src/crypto: SHA-256 and its C API), built and run on the build machine:
#     make -C tests/crypto_host        builds build/tests/crypto_host/crypto_host and runs it
# It compiles the sources with the host's clang and clang++ (LLVM 21 from XODK_LLVM, as make/toolchain.mk finds it), with
# Mbed TLS's SHA-256 under XODK's configuration and the public headers under the paths the SDK ships them at, and prints
# a PASS or FAIL line per check; the run fails when one fails. Python 3 gives the file digest to compare with.

XODK := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
XODK_LLVM ?= /opt/llvm-21.1.8
HOST_CXX ?= $(if $(wildcard $(XODK_LLVM)/bin/clang++),$(XODK_LLVM)/bin/clang++,clang++)
HOST_CC ?= $(if $(wildcard $(XODK_LLVM)/bin/clang),$(XODK_LLVM)/bin/clang,clang)
BUILD := $(XODK)/build/tests/crypto_host
HASH := $(XODK)/src/crypto/hash

SOURCES := $(HASH)/hash.cpp $(HASH)/c_api.cpp $(XODK)/tests/crypto_host/main.cpp
HEADERS := $(HASH)/hash.hpp $(HASH)/hash.h
# The same switches as make/mbedtls/mbedtls.mk.
MBEDTLS := $(XODK)/third_party/mbedtls
MBEDTLS_FLAGS := -isystem $(MBEDTLS)/include -I$(XODK)/make/mbedtls -DMBEDTLS_CONFIG_FILE='"xodk_mbedtls_config.h"'
MBEDTLS_OBJECTS := $(BUILD)/c/sha256.o $(BUILD)/c/platform_util.o
FLAGS := -O1 -g -Wall -Wextra -Werror -I$(BUILD)/include $(MBEDTLS_FLAGS)

.PHONY: all run clean
all: run

# The public headers where the SDK puts them (<xodk/crypto/hash.hpp>, ...).
$(BUILD)/include.stamp: $(lastword $(MAKEFILE_LIST))
	@mkdir -p $(BUILD)/include/xodk/crypto
	ln -sf $(HASH)/hash.hpp $(HASH)/hash.h $(BUILD)/include/xodk/crypto/
	touch $@

$(BUILD)/c/%.o: $(MBEDTLS)/library/%.c $(lastword $(MAKEFILE_LIST))
	@mkdir -p $(@D)
	$(HOST_CC) -std=gnu11 -O1 -g -w $(MBEDTLS_FLAGS) -I$(MBEDTLS)/library -c $< -o $@

$(BUILD)/crypto_host: $(SOURCES) $(HEADERS) $(MBEDTLS_OBJECTS) $(BUILD)/include.stamp $(lastword $(MAKEFILE_LIST))
	$(HOST_CXX) -std=c++23 $(FLAGS) $(SOURCES) $(MBEDTLS_OBJECTS) -o $@

run: $(BUILD)/crypto_host
	timeout 60 $(BUILD)/crypto_host

clean:
	rm -rf $(BUILD)
