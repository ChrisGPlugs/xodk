# SDL's testautomation on the console; the source tree's `make sdl_tests` builds the suites and SDL_test first.
XODK_TITLE := SDL testautomation
XODK_TITLE_ID := XO-909
XODK_SOURCES := main.cpp
XODK_LIBRARIES_EXTRA := $(abspath ../../build/libraries/tests/libsdl_testautomation.a ../../build/libraries/tests/libSDL3_test.a)
include ../console_test.mk

# Built in the source tree, not by the archive rule.
$(XODK_LIBRARIES_EXTRA): sdl_tests ;
.PHONY: sdl_tests
sdl_tests:
	$(QUIET)$(MAKE) --no-print-directory -C ../.. sdl_tests
