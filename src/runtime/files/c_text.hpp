// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Text handed to and from the files modules' C APIs (ini/c_api.cpp, json/c_api.cpp). Private to libxodk.

#pragma once

#include <cstddef>
#include <string_view>

namespace xodk::runtime::files {

// Copies text into buffer (size bytes, NUL-terminated, cut to fit) and gives its whole length, as snprintf does.
size_t CopyText(std::string_view text, char *buffer, size_t size);

// A C string as a view; a null pointer is the empty string.
std::string_view TextOf(const char *text);

}  // namespace xodk::runtime::files
