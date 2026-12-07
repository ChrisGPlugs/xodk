// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Queries and fences: GL 1.5's occlusion queries
// (ARB_occlusion_query, NV_occlusion_query) on the 3D engine's pixel count reports, timer queries (EXT_timer_query,
// ARB_timer_query) on the reports' time stamps, and NV_fence on the GPU layer's fences.
//
// An occlusion query: glBeginQuery sets the pixel count to 0 and turns counting on; glEndQuery turns it off, has the GPU write the
// count into the query's report slot (gpu::REPORT_SLOTS of them, shared by the query objects) and inserts a fence. The
// result is available once that fence has passed: GL_QUERY_RESULT_AVAILABLE never waits, GL_QUERY_RESULT waits for the
// fence. The count is of pixels that pass the depth and stencil tests (samples, on multisampled buffers). A draw that
// writes nothing, which the NV2A refuses, is drawn while a query counts with every channel written and
// blended as (0, 1), which leaves the colour buffer as it was.
//
// A timer query: GL_TIME_ELAPSED has the GPU write a report at glBeginQuery and another at glEndQuery, each once the
// draws before it are done; the result is the difference of their time stamps. glQueryCounter (GL_TIMESTAMP) writes one
// report, whose time stamp is the result. Time stamps are read as nanoseconds (gpu::GetGpuTime's unit). A report is only
// a write of the current pixel count, so a timer query and an occlusion query can be active together. xemu writes a
// fixed time stamp (gpu::XEMU_REPORT_TIME): its timer queries give 0.

#pragma once

#include "engines/opengl/state/state.h"
#include <memory>
#include <unordered_map>

namespace xodk::graphics::gl {

struct QueryObject {
    GLuint name = 0;
    // GL_SAMPLES_PASSED, GL_TIME_ELAPSED or GL_TIMESTAMP once begun or counted (0 before); a query keeps its target.
    GLenum target = 0;
    // The report slot the GPU writes the count or the end's time stamp into (-1: none yet), the slot of the begin's time
    // stamp (GL_TIME_ELAPSED only), and the fence after the last report.
    int slot = -1;
    int beginSlot = -1;
    uint32_t fence = 0;
    // Whether a result is on its way (ended, not yet read) and the result read once the fence passed: the count, or
    // nanoseconds.
    bool pending = false;
    uint64_t result = 0;
};

struct FenceObject {
    GLuint name = 0;
    // Set by glSetFenceNV (GL_ALL_COMPLETED_NV), with its GPU fence.
    bool set = false;
    GLenum condition = GL_ALL_COMPLETED_NV;
    uint32_t fence = 0;
};

struct SyncState {
    std::unordered_map<GLuint, std::unique_ptr<QueryObject>> queries;
    GLuint nextQueryName = 1;
    // The occlusion query that counts now and the GL_TIME_ELAPSED query that times now (null: none), and which query
    // each report slot belongs to.
    QueryObject *active = nullptr;
    QueryObject *activeTimer = nullptr;
    QueryObject *slotOwners[gpu::REPORT_SLOTS] = {};
    // The slot the next query takes when none is free (round robin).
    uint32_t nextSlot = 0;
    std::unordered_map<GLuint, std::unique_ptr<FenceObject>> fences;
    // Whether the last draw's colour mask and blend were the counting-only ones (emit/emitter.cpp).
    bool countingOnlyEmitted = false;
};

// Whether an occlusion query counts now.
[[nodiscard]] bool PixelQueryActive(const Context &context);

// glBeginQuery's and glEndQuery's methods for query (sync.cpp): each writes a block of its own.
void BeginPixelQuery(Context &context, QueryObject &query);
void EndPixelQuery(Context &context, QueryObject &query);

// glBeginQuery's and glEndQuery's methods for a GL_TIME_ELAPSED query, and glQueryCounter's (GL_TIMESTAMP): each writes
// a block of its own.
void BeginTimerQuery(Context &context, QueryObject &query);
void EndTimerQuery(Context &context, QueryObject &query);
void CountTimestamp(Context &context, QueryObject &query);

// Whether query's result has arrived (wait: waits for it, at most a few seconds), and the result in query.result;
// queries never begun give 0.
[[nodiscard]] bool QueryResultAvailable(Context &context, QueryObject &query, bool wait);

// Frees a query's report slots (glDeleteQueries).
void ReleaseQuerySlot(Context &context, QueryObject &query);

}  // namespace xodk::graphics::gl
