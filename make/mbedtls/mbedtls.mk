# Mbed TLS 3.6 LTS (third_party/mbedtls, unchanged; Apache-2.0 OR GPL-2.0-or-later, THIRD_PARTY.md), built with plain make
# into libmbedtls.a with XODK's configuration (make/mbedtls/xodk_mbedtls_config.h), for the crypto area's hashes (src/crypto)
# and the network area's TLS (src/network/tls); included by src/crypto/crypto.mk. Its headers stay private: titles use
# xodk::crypto and xodk::network::tls.

MBEDTLS := third_party/mbedtls
# Every library file: what the configuration leaves out compiles to nothing. The network, timing and entropy files are
# Mbed TLS's own platform layers, which XODK replaces (its sockets, src/network/tls/mbedtls_platform.cpp and random.cpp).
MBEDTLS_SOURCES := $(filter-out %/net_sockets.c %/timing.c %/entropy_poll.c,$(patsubst $(XODK)/%,%,$(wildcard $(XODK)/$(MBEDTLS)/library/*.c)))
# What code built against Mbed TLS's headers needs (src/crypto/hash, src/network/tls).
MBEDTLS_FLAGS := -isystem $(XODK)/$(MBEDTLS)/include -I$(XODK)/make/mbedtls -DMBEDTLS_CONFIG_FILE='"xodk_mbedtls_config.h"'

MBEDTLS_ARCHIVE := $(LIBRARIES)/libmbedtls.a
MBEDTLS_OBJECTS := $(call xodk_objects,$(MBEDTLS_SOURCES))
# Rebuilt when this file or the configuration changes.
$(MBEDTLS_OBJECTS): $(XODK)/make/mbedtls/mbedtls.mk $(XODK)/make/mbedtls/xodk_mbedtls_config.h $(XODK)/make/mbedtls/threading_alt.h
$(MBEDTLS_OBJECTS): EXTRA_FLAGS := $(MBEDTLS_FLAGS) -I$(XODK)/$(MBEDTLS)/library
$(MBEDTLS_ARCHIVE): $(MBEDTLS_OBJECTS)
XODK_ARCHIVES += $(MBEDTLS_ARCHIVE)
