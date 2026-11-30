// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Text for the debugger: formatted on the stack by the kernel's own formatter and handed to its DbgPrint as one string.
// The C library's vsnprintf is not used: it reaches thread-local state (errno, the locale), which a DPC, running on
// whatever thread it interrupted, does not have.

#include <xodk/debug/output.hpp>
#include "runtime/kernel/kernel.h"

namespace xodk::debug::output {

void PrintArguments(const char *format, va_list arguments)
{
    char line[LINE_BYTES];
    RtlVsnprintf(line, sizeof(line), format, arguments);
    DbgPrint("%s", line);
}

void Print(const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    PrintArguments(format, arguments);
    va_end(arguments);
}

}  // namespace xodk::debug::output
