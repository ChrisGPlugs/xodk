# SDL's conformance tests (tests/sdl_testautomation), test-only and never in the SDK: SDL's test library (SDL_test,
# third_party/SDL/src/test) and its testautomation suites (third_party/SDL/test/testautomation*.c), built as a title's
# code is, into build/libraries/tests. `make sdl_tests` builds them; tests/sdl_testautomation links them.

SDL_TEST_LIBRARIES := $(LIBRARIES)/tests
SDL_TEST_ARCHIVE := $(SDL_TEST_LIBRARIES)/libSDL3_test.a
SDL_TEST_SOURCES := $(wildcard $(SDL)/src/test/*.c)
SDL_TEST_OBJECTS := $(call xodk_objects,$(SDL_TEST_SOURCES))

# The suites with testautomation.c's main renamed, so the test's own main runs it with its arguments baked in.
SDL_TESTAUTOMATION_ARCHIVE := $(SDL_TEST_LIBRARIES)/libsdl_testautomation.a
SDL_TESTAUTOMATION_SOURCES := $(wildcard $(SDL)/test/testautomation*.c)
SDL_TESTAUTOMATION_OBJECTS := $(call xodk_objects,$(SDL_TESTAUTOMATION_SOURCES))

# Upstream test code, compiled against the SDK's headers as a title is; its warnings are SDL's to fix.
$(SDL_TEST_OBJECTS) $(SDL_TESTAUTOMATION_OBJECTS): $(XODK)/$(SDL3_BACKENDS)/sdl3_test.mk
$(SDL_TEST_OBJECTS): EXTRA_FLAGS := -w
$(SDL_TESTAUTOMATION_OBJECTS): EXTRA_FLAGS := -I$(XODK)/$(SDL)/test -w
$(call xodk_objects,$(SDL)/test/testautomation.c): EXTRA_FLAGS += -Dmain=SDL_testautomation_main

$(SDL_TEST_ARCHIVE): $(SDL_TEST_OBJECTS) | $(SDL_TEST_LIBRARIES)
$(SDL_TESTAUTOMATION_ARCHIVE): $(SDL_TESTAUTOMATION_OBJECTS) | $(SDL_TEST_LIBRARIES)
$(SDL_TEST_LIBRARIES):
	@mkdir -p $@

.PHONY: sdl_tests
sdl_tests: sdk $(SDL_TEST_ARCHIVE) $(SDL_TESTAUTOMATION_ARCHIVE)
