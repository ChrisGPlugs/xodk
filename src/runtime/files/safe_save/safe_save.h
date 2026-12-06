// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of <xodk/runtime/files/safe_save.hpp>: whole files replaced so that a power cut never leaves half of one.
// Each function calls its C++ twin.

#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define XODK_SAFE_SAVE_FATX_NAME_CHARACTERS 42

typedef enum xodk_safe_save_result {
    XODK_SAFE_SAVE_SUCCESS,
    XODK_SAFE_SAVE_FILE_NOT_FOUND,
    XODK_SAFE_SAVE_READ_FAILED,
    XODK_SAFE_SAVE_WRITE_FAILED,
    XODK_SAFE_SAVE_NAME_TOO_LONG,
} xodk_safe_save_result;

const char *xodk_safe_save_describe_result(xodk_safe_save_result result);

// Reads the whole file at path into memory from malloc (*data, free it with free; NULL and 0 when it fails).
xodk_safe_save_result xodk_safe_save_read_file_contents(const char *path, void **data, size_t *size);

// Makes size bytes at data the whole file at path: a temporary file, flushed, renamed over it.
xodk_safe_save_result xodk_safe_save_replace_file_contents(const char *path, const void *data, size_t size);

#ifdef __cplusplus
}
#endif
