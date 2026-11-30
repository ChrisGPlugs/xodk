# Host tools, built with the host's C and C++ compilers into the SDK's bin folder (make/sdk.mk).

# The XBE builder: turns the linked PE image into a default.xbe.
CXBE := $(XODK_HOST_TOOLS)/cxbe
CXBE_SOURCES := $(wildcard $(XODK)/tools/cxbe/*.cpp)
$(CXBE): $(CXBE_SOURCES) $(wildcard $(XODK)/tools/cxbe/*.h)
	@mkdir -p $(@D)
	@echo "[ HOST ] cxbe"
	$(QUIET)$(HOST_CXX) -O2 $(XODK_PATH_MAP) -o $@ $(CXBE_SOURCES)
XODK_TOOLS += $(CXBE)

# extract-xiso (third_party/extract-xiso, unchanged): makes a title's disc image (make iso).
EXTRACT_XISO := $(XODK_HOST_TOOLS)/extract-xiso
# It wants its host system named as __LINUX__, __DARWIN__ (macOS) or __FREEBSD__, as its CMake build does.
EXTRACT_XISO_SYSTEM := __$(shell uname -s | tr a-z A-Z)__
$(EXTRACT_XISO): $(XODK)/third_party/extract-xiso/extract-xiso.c
	@mkdir -p $(@D)
	@echo "[ HOST ] extract-xiso"
	$(QUIET)$(HOST_CC) -O2 $(XODK_PATH_MAP) -w -D$(EXTRACT_XISO_SYSTEM) -o $@ $<
XODK_TOOLS += $(EXTRACT_XISO)

# The vertex program assembler on the build machine (tools/vertex_program_assembler): a program file to its NV2A
# microcode as a C array, with the assembler titles run (src/graphics/shader) and the SDK's staged headers.
VERTEX_PROGRAM_ASSEMBLER := $(XODK_HOST_TOOLS)/vertex_program_assembler
VERTEX_PROGRAM_ASSEMBLER_SOURCES := $(XODK)/tools/vertex_program_assembler/main.cpp \
    $(addprefix $(XODK)/src/graphics/shader/,text_reader.cpp vertex_program_text.cpp vertex_program_arb.cpp vertex_program_encoder.cpp \
    vertex_program.cpp)
$(VERTEX_PROGRAM_ASSEMBLER): $(VERTEX_PROGRAM_ASSEMBLER_SOURCES) $(XODK)/src/graphics/shader/shader_private.h | $(XODK_STAGED_HEADERS)
	@mkdir -p $(@D)
	@echo "[ HOST ] vertex_program_assembler"
	$(QUIET)$(HOST_CXX) -std=c++23 -O2 $(XODK_PATH_MAP) -I$(XODK_SDK)/include -I$(XODK)/src -o $@ $(VERTEX_PROGRAM_ASSEMBLER_SOURCES)
XODK_TOOLS += $(VERTEX_PROGRAM_ASSEMBLER)

