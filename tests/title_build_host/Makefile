# The SDK's xodk.mk and make/rules.mk rebuilding a title's objects when the headers they include change, sources outside
# the title's folder included (main.py): make -C tests/title_build_host
.PHONY: all run
all: run
run:
	timeout 120 python3 -I main.py
