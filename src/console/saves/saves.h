// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of <xodk/console/saves.hpp>: saves in E:\UDATA as the dashboard keeps them. Each function calls its C++ twin.

#pragma once

#include <stddef.h>
#include <stdint.h>

#ifndef __cplusplus
#include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define XODK_CONSOLE_SAVE_FOLDER_CHARACTERS 42

typedef enum xodk_console_save_result {
    XODK_CONSOLE_SAVE_RESULT_SUCCESS = 0,
    XODK_CONSOLE_SAVE_RESULT_NO_USER_DRIVE = 1,
    XODK_CONSOLE_SAVE_RESULT_INVALID_NAME = 2,
    XODK_CONSOLE_SAVE_RESULT_WRITE_FAILED = 3,
    XODK_CONSOLE_SAVE_RESULT_READ_FAILED = 4,
    XODK_CONSOLE_SAVE_RESULT_NOT_FOUND = 5,
} xodk_console_save_result;

// One save (xodk::console::saves::Save); valid during the visitor's call only.
typedef struct xodk_console_save {
    const char *name;
    const char *path;
} xodk_console_save;

// Called once per save; returning false stops the listing.
typedef bool (*xodk_console_save_visitor)(const xodk_console_save *save, void *context);

const char *xodk_console_describe_save_result(xodk_console_save_result result);
// The folder's path goes to path (size bytes, with its terminator); WRITE_FAILED when it does not fit.
xodk_console_save_result xodk_console_prepare_title_folder(char *path, size_t size);
xodk_console_save_result xodk_console_open_save(const char *name, char *path, size_t size);
xodk_console_save_result xodk_console_list_saves(xodk_console_save_visitor visit, void *context);
xodk_console_save_result xodk_console_delete_save(const char *name);

#ifdef __cplusplus
}
#endif
