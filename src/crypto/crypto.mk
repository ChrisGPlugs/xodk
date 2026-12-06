# The crypto area: hashes (src/crypto/hash, xodk::crypto::hash) on Mbed TLS (make/mbedtls/mbedtls.mk, included here
# for this area and the network area's TLS), whose names and headers stay private. libxodk_crypto.a, merged into
# libxodk.a.

include $(XODK)/make/mbedtls/mbedtls.mk

CRYPTO_SOURCES := \
    src/crypto/hash/hash.cpp \
    src/crypto/hash/c_api.cpp

CRYPTO_ARCHIVE := $(LIBRARIES)/libxodk_crypto.a
CRYPTO_OBJECTS := $(call xodk_objects,$(CRYPTO_SOURCES))
# Rebuilt when this file's flags change.
$(CRYPTO_OBJECTS): $(XODK)/src/crypto/crypto.mk
$(call xodk_objects,src/crypto/hash/hash.cpp): EXTRA_FLAGS := $(MBEDTLS_FLAGS)
$(CRYPTO_ARCHIVE): $(CRYPTO_OBJECTS)
XODK_ARCHIVES += $(CRYPTO_ARCHIVE)

# The area's public headers (beside their code) and where they go in the SDK's include folder.
XODK_PUBLIC_HEADERS += \
    src/crypto/hash/hash.h:xodk/crypto/hash.h \
    src/crypto/hash/hash.hpp:xodk/crypto/hash.hpp
