// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of <xodk/runtime/files/ini.hpp>: INI settings files read and changed without disturbing the rest of the file.
// Each function calls its C++ twin; strings are UTF-8 and NUL-terminated. Text comes back in the caller's buffer: the
// functions that fill one return the text's whole length, and copy as much as fits with a closing NUL (as snprintf).
// Lists are read by index: a count function, then one call per item.

#pragma once

#include <stddef.h>
#include <stdint.h>

#ifndef __cplusplus
#include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum xodk_ini_result {
    XODK_INI_SUCCESS,
    XODK_INI_FILE_NOT_FOUND,
    XODK_INI_READ_FAILED,
    XODK_INI_WRITE_FAILED,
    XODK_INI_INVALID_NAME,
    XODK_INI_INVALID_VALUE,
} xodk_ini_result;

// A settings file in memory; made by xodk_ini_parse_text or xodk_ini_load_file, freed by xodk_ini_free_document.
typedef struct xodk_ini_document xodk_ini_document;

// One key and its value, for xodk_ini_replace_section_keys.
typedef struct xodk_ini_setting {
    const char *key;
    const char *value;
} xodk_ini_setting;

const char *xodk_ini_describe_result(xodk_ini_result result);

// Loading and saving.
xodk_ini_document *xodk_ini_parse_text(const char *text, size_t length);
xodk_ini_result xodk_ini_load_file(const char *path, xodk_ini_document **document);
void xodk_ini_free_document(xodk_ini_document *document);
xodk_ini_result xodk_ini_save_file(const xodk_ini_document *document, const char *path);
size_t xodk_ini_write_text(const xodk_ini_document *document, char *buffer, size_t size);

// Sections.
size_t xodk_ini_count_section_names(const xodk_ini_document *document);
size_t xodk_ini_get_section_name(const xodk_ini_document *document, size_t index, char *buffer, size_t size);
bool xodk_ini_has_section(const xodk_ini_document *document, const char *section);
xodk_ini_result xodk_ini_add_section(xodk_ini_document *document, const char *section);
bool xodk_ini_remove_section(xodk_ini_document *document, const char *section);
xodk_ini_result xodk_ini_replace_section_keys(xodk_ini_document *document, const char *section, const xodk_ini_setting *settings, size_t count);

// Keys.
size_t xodk_ini_count_key_names(const xodk_ini_document *document, const char *section);
size_t xodk_ini_get_key_name(const xodk_ini_document *document, const char *section, size_t index, char *buffer, size_t size);
bool xodk_ini_has_key(const xodk_ini_document *document, const char *section, const char *key);
xodk_ini_result xodk_ini_add_key(xodk_ini_document *document, const char *section, const char *key, const char *value);
bool xodk_ini_remove_key(xodk_ini_document *document, const char *section, const char *key);

// Values. xodk_ini_get_value is false when the key is not there; xodk_ini_get_value_at reads the key's lines in order
// (xodk_ini_count_values of them).
bool xodk_ini_get_value(const xodk_ini_document *document, const char *section, const char *key, char *buffer, size_t size, size_t *length);
size_t xodk_ini_count_values(const xodk_ini_document *document, const char *section, const char *key);
size_t xodk_ini_get_value_at(const xodk_ini_document *document, const char *section, const char *key, size_t index, char *buffer, size_t size);
size_t xodk_ini_get_string_value(const xodk_ini_document *document, const char *section, const char *key, const char *fallback, char *buffer,
                                 size_t size);
bool xodk_ini_get_bool_value(const xodk_ini_document *document, const char *section, const char *key, bool fallback);
int64_t xodk_ini_get_integer_value(const xodk_ini_document *document, const char *section, const char *key, int64_t fallback);
xodk_ini_result xodk_ini_set_value(xodk_ini_document *document, const char *section, const char *key, const char *value);
xodk_ini_result xodk_ini_set_bool_value(xodk_ini_document *document, const char *section, const char *key, bool value);
xodk_ini_result xodk_ini_set_integer_value(xodk_ini_document *document, const char *section, const char *key, int64_t value);

#ifdef __cplusplus
}
#endif
