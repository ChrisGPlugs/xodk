# yyjson 0.13.0 (third_party/yyjson, unchanged; MIT), the parser and writer under xodk::runtime::files::json
# (src/runtime/files/json/json.cpp), built into libxodk_runtime.a. Its names (yyjson_) are made private (make/rules.mk)
# (yyjson_, unsafe_yyjson_) in its object and in json.cpp's, so a title may link its own yyjson. The incremental reader and yyjson's own file
# functions are left out: json.cpp reads and writes the files itself (src/runtime/files/safe_save/safe_save.cpp).

YYJSON := third_party/yyjson
YYJSON_SOURCES := $(YYJSON)/src/yyjson.c
YYJSON_OBJECTS := $(call xodk_objects,$(YYJSON_SOURCES))
# The switches json.cpp must see as well, since they change what yyjson.h declares.
YYJSON_FLAGS := -isystem $(XODK)/$(YYJSON)/src -DYYJSON_DISABLE_INCR_READER=1 -DYYJSON_DISABLE_FILE=1
# Rebuilt when this file's flags change.
$(YYJSON_OBJECTS): $(XODK)/make/yyjson.mk
$(YYJSON_OBJECTS): EXTRA_FLAGS := $(YYJSON_FLAGS)
# Its global names, made private in every object that defines or calls them.
YYJSON_PRIVATE_PREFIXES := yyjson_ unsafe_yyjson_
$(YYJSON_OBJECTS): PRIVATE_SYMBOL_PREFIXES := $(YYJSON_PRIVATE_PREFIXES)
