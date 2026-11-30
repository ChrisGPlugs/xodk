// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// GetProcAddress: a binary search of the generated procedure table, so
// SDL_GL_GetProcAddress finds every GL and GL ES entry point, core 1.1 included (SDL has no fallback of its own).

#include "engines/opengl/api/api.h"

#include <algorithm>
#include <cstring>

namespace xodk::graphics::gl {

Procedure GetProcAddress(const char *name)
{
    if (name == nullptr)
        return nullptr;
    const ProcedureEntry *end = PROCEDURE_TABLE + PROCEDURE_COUNT;
    const ProcedureEntry *found = std::lower_bound(PROCEDURE_TABLE, end, name, [](const ProcedureEntry &entry, const char *wanted) {
        return std::strcmp(entry.name, wanted) < 0;
    });
    if (found == end || std::strcmp(found->name, name) != 0)
        return nullptr;
    return found->address;
}

}  // namespace xodk::graphics::gl
