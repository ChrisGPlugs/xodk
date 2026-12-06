// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of <xodk/runtime/files/json.hpp>: JSON documents parsed, read, changed and written. Each function calls its
// C++ twin; strings are UTF-8 and NUL-terminated (a string with a NUL inside reads up to it). Text comes back in the
// caller's buffer: the functions that fill one return the text's whole length, and copy as much as fits with a closing
// NUL (as snprintf). An xodk_json_value is a handle into its document, as the C++ Value: a missing one has type
// XODK_JSON_VALUE_MISSING.

#pragma once

#include <stddef.h>
#include <stdint.h>

#ifndef __cplusplus
#include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum xodk_json_result {
    XODK_JSON_SUCCESS,
    XODK_JSON_FILE_NOT_FOUND,
    XODK_JSON_READ_FAILED,
    XODK_JSON_WRITE_FAILED,
    XODK_JSON_INVALID_NAME,
    XODK_JSON_INVALID_JSON,
    XODK_JSON_INVALID_VALUE,
    XODK_JSON_OUT_OF_MEMORY,
    XODK_JSON_WRONG_TYPE,
} xodk_json_result;

typedef enum xodk_json_value_type {
    XODK_JSON_VALUE_MISSING,
    XODK_JSON_VALUE_NULL,
    XODK_JSON_VALUE_BOOL,
    XODK_JSON_VALUE_INTEGER,
    XODK_JSON_VALUE_REAL,
    XODK_JSON_VALUE_STRING,
    XODK_JSON_VALUE_ARRAY,
    XODK_JSON_VALUE_OBJECT,
} xodk_json_value_type;

typedef enum xodk_json_formatting {
    XODK_JSON_COMPACT,
    XODK_JSON_INDENTED,
} xodk_json_formatting;

typedef struct xodk_json_parse_options {
    bool allow_comments;
    bool allow_trailing_commas;
} xodk_json_parse_options;

// Where and why parsing stopped; reason is cut to fit.
typedef struct xodk_json_parse_error {
    size_t line;
    size_t column;
    char reason[64];
} xodk_json_parse_error;

// A document in memory; made by the parse, load and create functions, freed by xodk_json_free_document.
typedef struct xodk_json_document xodk_json_document;

// A value inside a document; its fields are private.
typedef struct xodk_json_value {
    void *document;
    void *node;
} xodk_json_value;

const char *xodk_json_describe_result(xodk_json_result result);

// Documents. options and error may be NULL.
xodk_json_result xodk_json_parse_text(const char *text, size_t length, const xodk_json_parse_options *options, xodk_json_document **document,
                                      xodk_json_parse_error *error);
xodk_json_result xodk_json_load_file(const char *path, const xodk_json_parse_options *options, xodk_json_document **document,
                                     xodk_json_parse_error *error);
xodk_json_document *xodk_json_create_object_document(void);
xodk_json_document *xodk_json_create_array_document(void);
void xodk_json_free_document(xodk_json_document *document);
xodk_json_result xodk_json_save_file(const xodk_json_document *document, const char *path, xodk_json_formatting formatting);
xodk_json_result xodk_json_write_text(const xodk_json_document *document, xodk_json_formatting formatting, char *buffer, size_t size, size_t *length);
xodk_json_value xodk_json_get_root(const xodk_json_document *document);

// Reading values.
xodk_json_value_type xodk_json_get_type(xodk_json_value value);
xodk_json_value xodk_json_get_member(xodk_json_value value, const char *name);
xodk_json_value xodk_json_get_element(xodk_json_value value, size_t index);
xodk_json_value xodk_json_find_by_pointer(xodk_json_value value, const char *pointer);
size_t xodk_json_count_items(xodk_json_value value);
size_t xodk_json_get_member_name_at(xodk_json_value value, size_t index, char *buffer, size_t size);
xodk_json_value xodk_json_get_member_value_at(xodk_json_value value, size_t index);
size_t xodk_json_get_string_value(xodk_json_value value, const char *fallback, char *buffer, size_t size);
bool xodk_json_get_bool_value(xodk_json_value value, bool fallback);
int64_t xodk_json_get_integer_value(xodk_json_value value, int64_t fallback);
uint64_t xodk_json_get_unsigned_value(xodk_json_value value, uint64_t fallback);
double xodk_json_get_real_value(xodk_json_value value, double fallback);

// Changing objects.
xodk_json_result xodk_json_set_string_member(xodk_json_value object, const char *name, const char *value);
xodk_json_result xodk_json_set_bool_member(xodk_json_value object, const char *name, bool value);
xodk_json_result xodk_json_set_integer_member(xodk_json_value object, const char *name, int64_t value);
xodk_json_result xodk_json_set_unsigned_member(xodk_json_value object, const char *name, uint64_t value);
xodk_json_result xodk_json_set_real_member(xodk_json_value object, const char *name, double value);
xodk_json_result xodk_json_set_null_member(xodk_json_value object, const char *name);
xodk_json_value xodk_json_set_object_member(xodk_json_value object, const char *name);
xodk_json_value xodk_json_set_array_member(xodk_json_value object, const char *name);
bool xodk_json_remove_member(xodk_json_value object, const char *name);

// Changing arrays.
xodk_json_result xodk_json_append_string(xodk_json_value array, const char *value);
xodk_json_result xodk_json_append_bool(xodk_json_value array, bool value);
xodk_json_result xodk_json_append_integer(xodk_json_value array, int64_t value);
xodk_json_result xodk_json_append_unsigned(xodk_json_value array, uint64_t value);
xodk_json_result xodk_json_append_real(xodk_json_value array, double value);
xodk_json_result xodk_json_append_null(xodk_json_value array);
xodk_json_value xodk_json_append_object(xodk_json_value array);
xodk_json_value xodk_json_append_array(xodk_json_value array);
bool xodk_json_remove_element(xodk_json_value array, size_t index);

#ifdef __cplusplus
}
#endif
