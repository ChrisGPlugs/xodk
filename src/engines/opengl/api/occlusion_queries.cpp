// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Occlusion queries (GL 1.5 §4.1.6, ARB_occlusion_query, NV_occlusion_query) and NV_fence: argument checks and the query
// and fence objects of sync/sync.h. NV_occlusion_query's objects are the GL 1.5 query objects (one namespace). Neither
// is compiled into display lists. GL_QUERY_RESULT_AVAILABLE and glTestFenceNV never wait; GL_QUERY_RESULT and
// glFinishFenceNV wait for the GPU (a few seconds at most).

#include "engines/opengl/api/api.h"

#include "engines/opengl/sync/sync.h"

namespace xodk::graphics::gl {

namespace {

using Kind = StateValue::Kind;

// The counts are the report's 32 bits.
constexpr GLint COUNTER_BITS = 32;
// How long glFinishFenceNV waits for its fence.
constexpr uint32_t FENCE_TIMEOUT_MILLISECONDS = 5000;

Context *ContextForCommand()
{
    Context *context = CurrentContext();
    if (context == nullptr || IsInsideBeginEnd(*context))
        return nullptr;
    return context;
}

// --- Queries

void GenerateQueries(GLsizei count, GLuint *names)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    if (count < 0) {
        RecordError(*context, GL_INVALID_VALUE);
        return;
    }
    SyncState &sync = *context->sync;
    for (GLsizei index = 0; index < count; index++) {
        while (sync.nextQueryName == 0 || sync.queries.contains(sync.nextQueryName))
            sync.nextQueryName++;
        names[index] = sync.nextQueryName++;
        sync.queries[names[index]] = nullptr;
    }
}

void DeleteQueries(GLsizei count, const GLuint *names)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    if (count < 0) {
        RecordError(*context, GL_INVALID_VALUE);
        return;
    }
    SyncState &sync = *context->sync;
    for (GLsizei index = 0; index < count; index++) {
        auto found = sync.queries.find(names[index]);
        if (names[index] == 0 || found == sync.queries.end())
            continue;
        if (QueryObject *query = found->second.get()) {
            // An active query ends with its deletion.
            if (sync.active == query)
                EndPixelQuery(*context, *query);
            ReleaseQuerySlot(*context, *query);
        }
        sync.queries.erase(found);
    }
}

GLboolean IsQueryName(GLuint name)
{
    Context *context = ContextForCommand();
    if (context == nullptr || name == 0)
        return GL_FALSE;
    auto found = context->sync->queries.find(name);
    return found != context->sync->queries.end() && found->second ? GL_TRUE : GL_FALSE;
}

void BeginQuery(GLenum target, GLuint name)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    if (target != GL_SAMPLES_PASSED) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    SyncState &sync = *context->sync;
    if (name == 0 || sync.active != nullptr) {
        RecordError(*context, GL_INVALID_OPERATION);
        return;
    }
    std::unique_ptr<QueryObject> &object = sync.queries[name];
    if (!object) {
        object = std::make_unique<QueryObject>();
        object->name = name;
    }
    BeginPixelQuery(*context, *object);
}

void EndQuery(GLenum target)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    if (target != GL_SAMPLES_PASSED) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    QueryObject *active = context->sync->active;
    if (active == nullptr) {
        RecordError(*context, GL_INVALID_OPERATION);
        return;
    }
    EndPixelQuery(*context, *active);
}

// The query object name names for glGetQueryObject, or null (GL_INVALID_OPERATION: none, or the active one).
QueryObject *QueryForResult(Context &context, GLuint name)
{
    SyncState &sync = *context.sync;
    auto found = sync.queries.find(name);
    QueryObject *query = found != sync.queries.end() ? found->second.get() : nullptr;
    if (query == nullptr || query == sync.active) {
        RecordError(context, GL_INVALID_OPERATION);
        return nullptr;
    }
    return query;
}

// GL_QUERY_RESULT (GL_PIXEL_COUNT_NV) or GL_QUERY_RESULT_AVAILABLE (GL_PIXEL_COUNT_AVAILABLE_NV) of a query; false for
// another name (GL_INVALID_ENUM recorded).
bool QueryResult(GLuint name, GLenum parameter, GLuint *value)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return false;
    bool result = parameter == GL_QUERY_RESULT || parameter == GL_PIXEL_COUNT_NV;
    bool available = parameter == GL_QUERY_RESULT_AVAILABLE || parameter == GL_PIXEL_COUNT_AVAILABLE_NV;
    if (!result && !available) {
        RecordError(*context, GL_INVALID_ENUM);
        return false;
    }
    QueryObject *query = QueryForResult(*context, name);
    if (query == nullptr)
        return false;
    bool arrived = PixelQueryAvailable(*context, *query, result);
    *value = result ? query->result : (arrived ? GL_TRUE : GL_FALSE);
    return true;
}

// --- Fences

FenceObject *FindFence(Context &context, GLuint name)
{
    auto found = context.sync->fences.find(name);
    return found != context.sync->fences.end() ? found->second.get() : nullptr;
}

}  // namespace

bool QueryOcclusionQueryState(Context &context, GLenum name, StateValue &value)
{
    switch (name) {
    case GL_CURRENT_OCCLUSION_QUERY_ID_NV:
        value.Set(Kind::INTEGER, {context.sync->active != nullptr ? static_cast<double>(context.sync->active->name) : 0.0});
        return true;
    case GL_PIXEL_COUNTER_BITS_NV:
        value.Set(Kind::INTEGER, {COUNTER_BITS});
        return true;
    default:
        return false;
    }
}

// --- GL 1.5 and ARB_occlusion_query

extern "C" void APIENTRY glGenQueries(GLsizei count, GLuint *names)
{
    GuardAllocations([&] {
        GenerateQueries(count, names);
    });
}

extern "C" void APIENTRY glDeleteQueries(GLsizei count, const GLuint *names)
{
    DeleteQueries(count, names);
}

extern "C" GLboolean APIENTRY glIsQuery(GLuint name)
{
    return IsQueryName(name);
}

extern "C" void APIENTRY glBeginQuery(GLenum target, GLuint name)
{
    GuardAllocations([&] {
        BeginQuery(target, name);
    });
}

extern "C" void APIENTRY glEndQuery(GLenum target)
{
    EndQuery(target);
}

extern "C" void APIENTRY glGetQueryiv(GLenum target, GLenum name, GLint *value)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    if (target != GL_SAMPLES_PASSED || (name != GL_QUERY_COUNTER_BITS && name != GL_CURRENT_QUERY)) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    const QueryObject *active = context->sync->active;
    *value = name == GL_QUERY_COUNTER_BITS ? COUNTER_BITS : (active != nullptr ? static_cast<GLint>(active->name) : 0);
}

extern "C" void APIENTRY glGetQueryObjectuiv(GLuint name, GLenum parameter, GLuint *value)
{
    static_cast<void>(QueryResult(name, parameter, value));
}

extern "C" void APIENTRY glGetQueryObjectiv(GLuint name, GLenum parameter, GLint *value)
{
    GLuint result = 0;
    if (QueryResult(name, parameter, &result))
        *value = static_cast<GLint>(result);
}

extern "C" void APIENTRY glGenQueriesARB(GLsizei count, GLuint *names)
{
    GuardAllocations([&] {
        GenerateQueries(count, names);
    });
}

extern "C" void APIENTRY glDeleteQueriesARB(GLsizei count, const GLuint *names)
{
    DeleteQueries(count, names);
}

extern "C" GLboolean APIENTRY glIsQueryARB(GLuint name)
{
    return IsQueryName(name);
}

extern "C" void APIENTRY glBeginQueryARB(GLenum target, GLuint name)
{
    GuardAllocations([&] {
        BeginQuery(target, name);
    });
}

extern "C" void APIENTRY glEndQueryARB(GLenum target)
{
    EndQuery(target);
}

extern "C" void APIENTRY glGetQueryivARB(GLenum target, GLenum name, GLint *value)
{
    glGetQueryiv(target, name, value);
}

extern "C" void APIENTRY glGetQueryObjectuivARB(GLuint name, GLenum parameter, GLuint *value)
{
    glGetQueryObjectuiv(name, parameter, value);
}

extern "C" void APIENTRY glGetQueryObjectivARB(GLuint name, GLenum parameter, GLint *value)
{
    glGetQueryObjectiv(name, parameter, value);
}

// --- NV_occlusion_query

extern "C" void APIENTRY glGenOcclusionQueriesNV(GLsizei count, GLuint *names)
{
    GuardAllocations([&] {
        GenerateQueries(count, names);
    });
}

extern "C" void APIENTRY glDeleteOcclusionQueriesNV(GLsizei count, const GLuint *names)
{
    DeleteQueries(count, names);
}

extern "C" GLboolean APIENTRY glIsOcclusionQueryNV(GLuint name)
{
    return IsQueryName(name);
}

extern "C" void APIENTRY glBeginOcclusionQueryNV(GLuint name)
{
    GuardAllocations([&] {
        BeginQuery(GL_SAMPLES_PASSED, name);
    });
}

extern "C" void APIENTRY glEndOcclusionQueryNV()
{
    EndQuery(GL_SAMPLES_PASSED);
}

extern "C" void APIENTRY glGetOcclusionQueryuivNV(GLuint name, GLenum parameter, GLuint *value)
{
    static_cast<void>(QueryResult(name, parameter, value));
}

extern "C" void APIENTRY glGetOcclusionQueryivNV(GLuint name, GLenum parameter, GLint *value)
{
    GLuint result = 0;
    if (QueryResult(name, parameter, &result))
        *value = static_cast<GLint>(result);
}

// --- NV_fence

extern "C" void APIENTRY glGenFencesNV(GLsizei count, GLuint *names)
{
    GuardAllocations([&] {
        Context *context = ContextForCommand();
        if (context == nullptr)
            return;
        if (count < 0) {
            RecordError(*context, GL_INVALID_VALUE);
            return;
        }
        SyncState &sync = *context->sync;
        GLuint next = 1;
        for (GLsizei index = 0; index < count; index++) {
            while (sync.fences.contains(next))
                next++;
            names[index] = next;
            sync.fences[next] = std::make_unique<FenceObject>();
            sync.fences[next]->name = next;
        }
    });
}

extern "C" void APIENTRY glDeleteFencesNV(GLsizei count, const GLuint *names)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    if (count < 0) {
        RecordError(*context, GL_INVALID_VALUE);
        return;
    }
    for (GLsizei index = 0; index < count; index++)
        context->sync->fences.erase(names[index]);
}

// A fence name is a fence once glSetFenceNV has set it.
extern "C" GLboolean APIENTRY glIsFenceNV(GLuint name)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return GL_FALSE;
    FenceObject *fence = FindFence(*context, name);
    return fence != nullptr && fence->set ? GL_TRUE : GL_FALSE;
}

extern "C" void APIENTRY glSetFenceNV(GLuint name, GLenum condition)
{
    GuardAllocations([&] {
        Context *context = ContextForCommand();
        if (context == nullptr)
            return;
        if (condition != GL_ALL_COMPLETED_NV) {
            RecordError(*context, GL_INVALID_ENUM);
            return;
        }
        std::unique_ptr<FenceObject> &fence = context->sync->fences[name];
        if (!fence) {
            fence = std::make_unique<FenceObject>();
            fence->name = name;
        }
        fence->set = true;
        fence->condition = condition;
        fence->fence = gpu::InsertFence();
    });
}

extern "C" GLboolean APIENTRY glTestFenceNV(GLuint name)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return GL_TRUE;
    FenceObject *fence = FindFence(*context, name);
    if (fence == nullptr || !fence->set) {
        RecordError(*context, GL_INVALID_OPERATION);
        return GL_TRUE;
    }
    return gpu::HasPassed(fence->fence) ? GL_TRUE : GL_FALSE;
}

extern "C" void APIENTRY glFinishFenceNV(GLuint name)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    FenceObject *fence = FindFence(*context, name);
    if (fence == nullptr || !fence->set) {
        RecordError(*context, GL_INVALID_OPERATION);
        return;
    }
    static_cast<void>(gpu::WaitForFence(fence->fence, FENCE_TIMEOUT_MILLISECONDS));
}

extern "C" void APIENTRY glGetFenceivNV(GLuint name, GLenum parameter, GLint *value)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    FenceObject *fence = FindFence(*context, name);
    if (fence == nullptr || !fence->set) {
        RecordError(*context, GL_INVALID_OPERATION);
        return;
    }
    switch (parameter) {
    case GL_FENCE_STATUS_NV:
        *value = gpu::HasPassed(fence->fence) ? GL_TRUE : GL_FALSE;
        break;
    case GL_FENCE_CONDITION_NV:
        *value = static_cast<GLint>(fence->condition);
        break;
    default:
        RecordError(*context, GL_INVALID_ENUM);
        break;
    }
}

}  // namespace xodk::graphics::gl
