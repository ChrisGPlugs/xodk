// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Text handed to and from the files modules' C APIs (c_text.hpp).

#include "runtime/files/c_text.hpp"

#include <cstring>

namespace xodk::runtime::files {

size_t CopyText(std::string_view text, char *buffer, size_t size)
{
    if (buffer != nullptr && size > 0) {
        size_t copied = text.size() < size - 1 ? text.size() : size - 1;
        std::memcpy(buffer, text.data(), copied);
        buffer[copied] = '\0';
    }
    return text.size();
}

std::string_view TextOf(const char *text)
{
    return text != nullptr ? std::string_view(text) : std::string_view();
}

}  // namespace xodk::runtime::files
