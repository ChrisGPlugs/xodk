# compiler-rt's builtins (libclang_rt.builtins.a): the helpers clang calls for what i686 has no instruction for, such as
# 64-bit division and some float conversions, and the stack probe. From the pinned LLVM release (make/llvm_runtimes.mk);
# the list is make/compiler_rt_sources.mk (tools/compiler_rt_sources.py).

include $(XODK)/make/compiler_rt_sources.mk

COMPILER_RT := build/llvm/source/compiler-rt/lib/builtins
COMPILER_RT_ARCHIVE := $(LIBRARIES)/libclang_rt.builtins.a

COMPILER_RT_OBJECTS := $(call xodk_objects,$(addprefix $(COMPILER_RT)/,$(COMPILER_RT_SOURCES)))
# Rebuilt when this file's flags change.
$(COMPILER_RT_OBJECTS): $(XODK)/make/compiler_rt.mk
$(COMPILER_RT_OBJECTS): EXTRA_FLAGS := -ffreestanding -fno-builtin -fomit-frame-pointer -I$(XODK)/$(COMPILER_RT)
$(COMPILER_RT_OBJECTS): | $(LLVM_UNPACKED)
$(XODK)/$(COMPILER_RT)/%: | $(LLVM_UNPACKED) ;
# The unpacked sources are kept: make would otherwise delete them as intermediate files after a fresh build.
.PRECIOUS: $(XODK)/$(COMPILER_RT)/%

$(COMPILER_RT_ARCHIVE): $(COMPILER_RT_OBJECTS)
XODK_ARCHIVES += $(COMPILER_RT_ARCHIVE)
