# The files domain (src/runtime/files: safe saves, INI and JSON documents, zip archives, their C APIs), built and run on
# the build machine:
#     make -C tests/files_host        builds build/tests/files_host/files_host and runs it
# It compiles the sources with the host's clang and clang++ (LLVM 21 from XODK_LLVM, as make/toolchain.mk finds it), with
# the public headers under the paths the SDK ships them at, and prints a PASS or FAIL line per check; the run fails when
# one fails.

XODK := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
XODK_LLVM ?= /opt/llvm-21.1.8
HOST_CXX ?= $(if $(wildcard $(XODK_LLVM)/bin/clang++),$(XODK_LLVM)/bin/clang++,clang++)
HOST_CC ?= $(if $(wildcard $(XODK_LLVM)/bin/clang),$(XODK_LLVM)/bin/clang,clang)
BUILD := $(XODK)/build/tests/files_host
FILES := $(XODK)/src/runtime/files

SOURCES := \
    $(FILES)/safe_save/safe_save.cpp \
    $(FILES)/safe_save/c_api.cpp \
    $(FILES)/c_text.cpp \
    $(FILES)/ini/ini.cpp \
    $(FILES)/ini/c_api.cpp \
    $(FILES)/json/json.cpp \
    $(FILES)/json/c_api.cpp \
    $(FILES)/zip/zip.cpp \
    $(FILES)/zip/c_api.cpp \
    $(XODK)/tests/files_host/main.cpp
HEADERS := $(FILES)/c_text.hpp $(FILES)/safe_save/safe_save.hpp $(FILES)/safe_save/safe_save.h $(FILES)/ini/ini.hpp $(FILES)/ini/ini.h \
    $(FILES)/json/json.hpp $(FILES)/json/json.h $(FILES)/zip/zip.hpp $(FILES)/zip/zip.h
# The same switches as make/yyjson.mk and make/minizip.mk.
YYJSON_FLAGS := -isystem $(XODK)/third_party/yyjson/src -DYYJSON_DISABLE_INCR_READER=1 -DYYJSON_DISABLE_FILE=1
MINIZIP := $(XODK)/third_party/zlib/contrib/minizip
MINIZIP_FLAGS := -isystem $(MINIZIP) -isystem $(XODK)/third_party/zlib -DHAVE_UNISTD_H -DNOCRYPT -DNOUNCRYPT -DMINIZIP_FOPEN_NO_64
FLAGS := -O1 -g -Wall -Wextra -Werror -I$(XODK)/src -I$(BUILD)/include $(YYJSON_FLAGS) $(MINIZIP_FLAGS)
# zlib and minizip, as make/zlib/zlib.mk and make/minizip.mk build them, compiled as C into one object each.
ZLIB_SOURCES := $(addprefix $(XODK)/third_party/zlib/,adler32.c compress.c crc32.c deflate.c gzclose.c gzlib.c gzread.c gzwrite.c \
    infback.c inffast.c inflate.c inftrees.c trees.c uncompr.c zutil.c) $(addprefix $(MINIZIP)/,ioapi.c unzip.c zip.c)
ZLIB_OBJECTS := $(patsubst $(XODK)/third_party/%.c,$(BUILD)/c/%.o,$(ZLIB_SOURCES))

.PHONY: all run clean
all: run

# The public headers where the SDK puts them (<xodk/runtime/files/ini.hpp>, ...).
$(BUILD)/include.stamp: $(lastword $(MAKEFILE_LIST))
	@mkdir -p $(BUILD)/include/xodk/runtime/files
	ln -sf $(FILES)/safe_save/safe_save.hpp $(FILES)/safe_save/safe_save.h $(FILES)/ini/ini.hpp $(FILES)/ini/ini.h \
	    $(FILES)/json/json.hpp $(FILES)/json/json.h $(FILES)/zip/zip.hpp $(FILES)/zip/zip.h $(BUILD)/include/xodk/runtime/files/
	touch $@

$(BUILD)/yyjson.o: $(XODK)/third_party/yyjson/src/yyjson.c $(lastword $(MAKEFILE_LIST))
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O1 -g $(YYJSON_FLAGS) -c $< -o $@

$(BUILD)/c/%.o: $(XODK)/third_party/%.c $(lastword $(MAKEFILE_LIST))
	@mkdir -p $(@D)
	$(HOST_CC) -std=gnu11 -O1 -g -w $(MINIZIP_FLAGS) -c $< -o $@

$(BUILD)/files_host: $(SOURCES) $(HEADERS) $(BUILD)/yyjson.o $(ZLIB_OBJECTS) $(BUILD)/include.stamp $(lastword $(MAKEFILE_LIST))
	$(HOST_CXX) -std=c++23 $(FLAGS) $(SOURCES) $(BUILD)/yyjson.o $(ZLIB_OBJECTS) -o $@

run: $(BUILD)/files_host
	timeout 60 $(BUILD)/files_host

clean:
	rm -rf $(BUILD)
