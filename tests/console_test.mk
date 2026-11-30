# The make fragment of the tests that run on the console, included by each one's Makefile after its XODK_ settings in
# place of ../../xodk.mk: it adds the status screen every test shows (tests/common/test_status.cpp, test_status.hpp) to
# the title's sources, then builds the title against the source tree as a sample builds.

TESTS := $(patsubst %/,%,$(dir $(abspath $(lastword $(MAKEFILE_LIST)))))
XODK_SOURCES += ../common/test_status.cpp
XODK_CXXFLAGS_EXTRA += -I$(TESTS)/common
include $(TESTS)/../xodk.mk
