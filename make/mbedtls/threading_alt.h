// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Mbed TLS's mutex (MBEDTLS_THREADING_ALT): a C11 mutex of the C runtime (src/runtime/c/threads.cpp). Its functions are
// in src/network/tls/mbedtls_platform.cpp. Valid C: Mbed TLS includes it.
#ifndef XODK_MBEDTLS_THREADING_ALT_H
#define XODK_MBEDTLS_THREADING_ALT_H

#include <threads.h>

typedef struct mbedtls_threading_mutex_t {
    mtx_t mutex;
    // Set by a successful mtx_init: a lock of a mutex that failed to start fails.
    char valid;
} mbedtls_threading_mutex_t;

#endif
