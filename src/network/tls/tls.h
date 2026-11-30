// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of <xodk/network/tls.hpp>: TLS client connections and HTTPS GET. Each function calls its C++ twin; read the
// C++ header for what they do (certificates, the console's clock, randomness).

#pragma once

#include <stddef.h>
#include <stdint.h>
#ifndef __cplusplus
#include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum xodk_tls_result {
    XODK_TLS_SUCCESS,
    XODK_TLS_TIMED_OUT,
    XODK_TLS_CLOSED,
    XODK_TLS_NETWORK_DOWN,
    XODK_TLS_UNKNOWN_HOST,
    XODK_TLS_CONNECTION_FAILED,
    XODK_TLS_CERTIFICATE_UNTRUSTED,
    XODK_TLS_CERTIFICATE_NAME_MISMATCH,
    XODK_TLS_CERTIFICATE_EXPIRED,
    XODK_TLS_NO_AUTHORITIES,
    XODK_TLS_FILE_UNREADABLE,
    XODK_TLS_BAD_CERTIFICATE_DATA,
    XODK_TLS_HANDSHAKE_FAILED,
    XODK_TLS_NO_RANDOMNESS,
    XODK_TLS_OUT_OF_MEMORY,
    XODK_TLS_INVALID_ARGUMENT,
    XODK_TLS_PROTOCOL_ERROR,
    XODK_TLS_FAILED,
} xodk_tls_result;

const char *xodk_tls_describe_result(xodk_tls_result result);

// Where XODK_CA_BUNDLE = yes puts Mozilla's bundle on the title's disc.
#define XODK_TLS_DISC_CA_BUNDLE_PATH "D:\\ca_bundle.pem"

// --- Certificate authorities

typedef struct xodk_tls_authorities xodk_tls_authorities;

xodk_tls_authorities *xodk_tls_authorities_create(void);
void xodk_tls_authorities_destroy(xodk_tls_authorities *authorities);
xodk_tls_result xodk_tls_authorities_load(xodk_tls_authorities *authorities, const char *path, size_t *count);

// --- Settings

typedef enum xodk_tls_validity_dates {
    XODK_TLS_CHECK_DATES_WHEN_CLOCK_SET,
    XODK_TLS_ALWAYS_CHECK_DATES,
    XODK_TLS_NEVER_CHECK_DATES,
} xodk_tls_validity_dates;

typedef struct xodk_tls_settings {
    const xodk_tls_authorities *authorities;
    bool verify;                              // false: for tests only
    xodk_tls_validity_dates validity_dates;
    uint32_t timeout_milliseconds;
} xodk_tls_settings;

// The C++ defaults: verify, dates when the clock is set, 30 seconds.
void xodk_tls_settings_default(xodk_tls_settings *settings);

// --- Connections

typedef struct xodk_tls_connection xodk_tls_connection;

// connection gets a new connection on success, null otherwise.
xodk_tls_result xodk_tls_connect(const char *host_name, uint16_t port, const xodk_tls_settings *settings, xodk_tls_connection **connection);
xodk_tls_result xodk_tls_send(xodk_tls_connection *connection, const void *data, size_t length, size_t *sent);
xodk_tls_result xodk_tls_receive(xodk_tls_connection *connection, void *buffer, size_t length, size_t *received);
// Closes and frees the connection.
void xodk_tls_close(xodk_tls_connection *connection);

// --- HTTPS

// GETs url; body gets the body (zero-terminated, free it with xodk_tls_free), body_length its length.
xodk_tls_result xodk_tls_https_get(const char *url, const xodk_tls_settings *settings, int *status, char **body, size_t *body_length);
void xodk_tls_free(void *memory);

#ifdef __cplusplus
}
#endif
