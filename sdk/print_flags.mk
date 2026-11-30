# Prints one of the toolchain's settings for the compiler wrappers in bin/ (xodk-cc and friends), so they always use the
# flags titles get: make -s -f make/print_flags.mk cc|cxx|linker|archiver|cflags|cxxflags|linkflags.

XODK := $(patsubst %/,%,$(dir $(patsubst %/,%,$(dir $(abspath $(lastword $(MAKEFILE_LIST)))))))
include $(XODK)/make/toolchain.mk

.PHONY: cc cxx linker archiver cflags cxxflags linkflags
cc:
	@echo '$(CC)'
cxx:
	@echo '$(CXX)'
linker:
	@echo '$(LINKER)'
archiver:
	@echo '$(ARCHIVER)'
cflags:
	@echo '$(XODK_CFLAGS)'
cxxflags:
	@echo '$(XODK_CXXFLAGS)'
linkflags:
	@echo '$(XODK_LINKFLAGS) -libpath:$(XODK)/lib'
