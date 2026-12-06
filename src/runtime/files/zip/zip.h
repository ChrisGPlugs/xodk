// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of <xodk/runtime/files/zip.hpp>: zip archives read, checked, extracted and written. Each function calls its
// C++ twin; strings are UTF-8 and NUL-terminated. Text comes back in the caller's buffer: the functions that fill one
// return the text's whole length, and copy as much as fits with a closing NUL (as snprintf).

#pragma once

#include <stddef.h>
#include <stdint.h>

#ifndef __cplusplus
#include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum xodk_zip_result {
    XODK_ZIP_SUCCESS,
    XODK_ZIP_FILE_NOT_FOUND,
    XODK_ZIP_READ_FAILED,
    XODK_ZIP_WRITE_FAILED,
    XODK_ZIP_INVALID_ARCHIVE,
    XODK_ZIP_CHECKSUM_MISMATCH,
    XODK_ZIP_NAME_TOO_LONG,
    XODK_ZIP_INVALID_PATH,
    XODK_ZIP_UNSUPPORTED_METHOD,
    XODK_ZIP_ENTRY_NOT_FOUND,
    XODK_ZIP_STOPPED,
} xodk_zip_result;

// An entry's facts; its path comes from xodk_zip_get_entry_path.
typedef struct xodk_zip_entry {
    uint64_t size;
    uint64_t compressed_size;
    uint32_t checksum;
    bool is_folder;
} xodk_zip_entry;

// What a check or an extraction did: the files written, how many paths stopped it and the first of them.
typedef struct xodk_zip_extract_report {
    size_t files_written;
    size_t problem_count;
    char first_problem_path[256];
} xodk_zip_extract_report;

// Archives opened for reading and archives being written; freed by their free functions (a writer not finished is
// abandoned: its temporary file is deleted).
typedef struct xodk_zip_reader xodk_zip_reader;
typedef struct xodk_zip_writer xodk_zip_writer;

// Receives an entry's data piece by piece; returns false to stop.
typedef bool (*xodk_zip_receiver)(const void *data, size_t size, void *context);

// How far a check, an extraction or an added folder is (current_path is valid during the call only).
typedef struct xodk_zip_progress {
    size_t files_done;
    size_t files_total;
    uint64_t bytes_done;
    uint64_t bytes_total;
    const char *current_path;
} xodk_zip_progress;

// Called as the work goes (for every 64 KB and at the end of each file); returns false to stop (XODK_ZIP_STOPPED).
typedef bool (*xodk_zip_progress_function)(const xodk_zip_progress *progress, void *context);

// How a writer compresses the files it adds (zlib's levels 0, 1, 6, 9; STORE keeps the data as it is).
typedef enum xodk_zip_compression {
    XODK_ZIP_STORE,
    XODK_ZIP_FAST,
    XODK_ZIP_DEFAULT,
    XODK_ZIP_BEST,
} xodk_zip_compression;

const char *xodk_zip_describe_result(xodk_zip_result result);

// Reading. report and progress may be NULL.
xodk_zip_result xodk_zip_open_file(const char *path, xodk_zip_reader **reader);
void xodk_zip_free_reader(xodk_zip_reader *reader);
size_t xodk_zip_count_entries(const xodk_zip_reader *reader);
bool xodk_zip_get_entry(const xodk_zip_reader *reader, size_t index, xodk_zip_entry *entry);
size_t xodk_zip_get_entry_path(const xodk_zip_reader *reader, size_t index, char *buffer, size_t size);
// destination_folder: the folder ExtractAll would extract into, whose drive limits names; NULL checks as on FATX.
xodk_zip_result xodk_zip_check_entries(xodk_zip_reader *reader, xodk_zip_extract_report *report, const char *destination_folder,
                                       xodk_zip_progress_function progress, void *context);
xodk_zip_result xodk_zip_extract_entry(xodk_zip_reader *reader, const char *archive_path, const char *destination);
xodk_zip_result xodk_zip_extract_all(xodk_zip_reader *reader, const char *folder, xodk_zip_extract_report *report,
                                     xodk_zip_progress_function progress, void *context);
xodk_zip_result xodk_zip_read_entry_in_chunks(xodk_zip_reader *reader, const char *archive_path, xodk_zip_receiver receiver, void *context);

// Writing.
xodk_zip_result xodk_zip_create_file(const char *path, xodk_zip_writer **writer);
void xodk_zip_free_writer(xodk_zip_writer *writer);
xodk_zip_result xodk_zip_add_file(xodk_zip_writer *writer, const char *source_path, const char *archive_path);
void xodk_zip_set_compression(xodk_zip_writer *writer, xodk_zip_compression compression);
// Stopped by progress, the writer is abandoned (as without finish): free it.
xodk_zip_result xodk_zip_add_folder(xodk_zip_writer *writer, const char *source_folder, const char *archive_folder,
                                    xodk_zip_progress_function progress, void *context);
xodk_zip_result xodk_zip_add_bytes(xodk_zip_writer *writer, const char *archive_path, const void *data, size_t size);
xodk_zip_result xodk_zip_add_empty_folder(xodk_zip_writer *writer, const char *archive_path);
xodk_zip_result xodk_zip_finish(xodk_zip_writer *writer);

#ifdef __cplusplus
}
#endif
