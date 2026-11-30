# The USB host library libusbohci (third_party/libusbohci, XboxDev/libusbohci 6a0c5fe, unchanged; Apache-2.0):
# the OHCI core and its class drivers, built with the Xbox's configuration
# (src/input/usb/usb_host_config.h) through the library's own USBH_USE_EXTERNAL_CONFIG hook. The Xbox has an OHCI
# (USB 1.1) controller only, so the EHCI files are not built. The port the library calls into is src/input/usb/port.cpp.

LIBUSBOHCI := third_party/libusbohci
LIBUSBOHCI_SOURCES := \
    $(filter-out %/ehci.c %/ehci_iso.c,$(wildcard $(LIBUSBOHCI)/src_core/*.c)) \
    $(wildcard $(LIBUSBOHCI)/src_hid/*.c) \
    $(wildcard $(LIBUSBOHCI)/src_msc/*.c) \
    $(wildcard $(LIBUSBOHCI)/src_cdc/*.c) \
    $(wildcard $(LIBUSBOHCI)/src_uac/*.c) \
    $(wildcard $(LIBUSBOHCI)/src_uvc/*.c)
LIBUSBOHCI_OBJECTS := $(call xodk_objects,$(LIBUSBOHCI_SOURCES))
# Rebuilt when this file's flags change.
$(LIBUSBOHCI_OBJECTS): $(XODK)/make/libusbohci.mk
$(LIBUSBOHCI_OBJECTS): EXTRA_FLAGS := -I$(XODK)/$(LIBUSBOHCI)/inc '-DUSBH_USE_EXTERNAL_CONFIG="input/usb/usb_host_config.h"' -w
