// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Display lists (GL 1.5 §5.4). A list keeps the commands compiled into it as calls
// of the entry points with their arguments (data a pointer names is copied when the command is recorded), and the
// vertices of its glBegin/glEnd pairs (and of the vertex array draws in it) in GPU memory, so glCallList draws them
// without copying: what a pair did not set per vertex takes the current values when the list runs.
//
// An entry point that GL compiles into lists starts with
//
//     if (RecordInList([=] { glTranslatef(x, y, z); }))
//         return;
//
// which records the call while a list is compiled and says whether to run it now too (GL_COMPILE_AND_EXECUTE) or not
// (GL_COMPILE). Commands GL runs at once (glGen*, glIsEnabled, glGet*, client state, pixel storage, buffer data,
// glFinish, glFlush) do not record.

#pragma once

#include "engines/opengl/state/state.h"
#include <functional>

namespace xodk::graphics::gl {

inline constexpr int MAX_LIST_NESTING = 64;

// The vertices of a glBegin/glEnd pair in a list: count of them, each the attributes carried (a float each component,
// in Attribute order, vertexBytes apart) in GPU memory.
struct StoredGeometry {
    GLenum mode = GL_POINTS;
    uint32_t count = 0;
    AttributeMask carried = 0;
    uint32_t vertexBytes = 0;
    uint8_t *memory = nullptr;
    GpuUse use;
};

struct DisplayList {
    std::vector<std::function<void()>> commands;
    std::vector<std::unique_ptr<StoredGeometry>> geometry;
};

struct DisplayListState {
    // The names in use; glGenLists reserves names with empty lists.
    std::unordered_map<GLuint, std::unique_ptr<DisplayList>> lists;
    // The list being compiled (0: none), its mode and its commands so far.
    GLuint compilingName = 0;
    GLenum compileMode = GL_COMPILE;
    std::unique_ptr<DisplayList> compiling;
    // glCallList's nesting: commands of a list that runs are not recorded again.
    int executionDepth = 0;
    GLuint base = 0;
    // The current values the vertices of a GL_COMPILE list take (the context's do not change while it is compiled).
    CurrentValues compileCurrent;
};

// Whether commands are recorded now: a list is compiled, and no list runs.
[[nodiscard]] bool IsRecording(const Context &context);

// Whether recorded commands also run now (GL_COMPILE_AND_EXECUTE, or no list is compiled).
[[nodiscard]] bool ExecutesCommands(const Context &context);

// Appends command to the list being compiled; throws std::bad_alloc when there is no memory for it.
void AppendCommand(Context &context, std::function<void()> &&command);

// Records command in the list being compiled. When there is no memory for it, GL_OUT_OF_MEMORY is recorded and the list
// goes on without it.
template <typename Command>
void RecordCommand(Context &context, Command &&command)
{
    GuardAllocations([&] {
        AppendCommand(context, std::function<void()>(std::forward<Command>(command)));
    });
}

// Records command while a list is compiled; true when the caller must not run it (GL_COMPILE).
template <typename Command>
[[nodiscard]] bool RecordInList(Command command)
{
    Context *context = CurrentContext();
    if (context == nullptr || !IsRecording(*context))
        return false;
    RecordCommand(*context, std::move(command));
    return !ExecutesCommands(*context);
}

// The current values the vertex attribute commands (glColor, glNormal, glTexCoord, ...) write and glVertex reads.
[[nodiscard]] CurrentValues &VertexValues(Context &context);

// Keeps count vertices of a pair (in the immediate batch's layout) in the list being compiled, carrying the attributes in
// carried, and records their draw.
void StoreGeometry(Context &context, GLenum mode, const float (*vertices)[IMMEDIATE_VERTEX_FLOATS], uint32_t count, AttributeMask carried);

// Records the current values of the attributes in changed as a pair being compiled ends with them, so that running the
// list leaves them as the pair did.
void RecordCurrentValues(Context &context, AttributeMask changed);

// glNewList, glEndList, glCallList and glDeleteLists' work.
void BeginList(Context &context, GLuint name, GLenum mode);
void EndList(Context &context);
void CallList(Context &context, GLuint name);
void DeleteLists(Context &context, GLuint first, GLsizei range);

// Frees every list (the context goes away).
void FreeLists(Context &context);

}  // namespace xodk::graphics::gl
