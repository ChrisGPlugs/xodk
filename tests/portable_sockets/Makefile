XODK_TITLE := Portable sockets test
XODK_TITLE_ID := XO-951
XODK_SOURCES := http_get.cpp
include ../../xodk.mk

# The same file built for this PC with its own compiler, unchanged: the program is portable POSIX code.
.PHONY: host
host: $(BUILD)/http_get_host
$(BUILD)/http_get_host: $(CURDIR)/http_get.cpp
	@mkdir -p $(@D)
	$(HOST_CXX) -std=c++20 -Wall -Wextra -Werror -o $@ $<
