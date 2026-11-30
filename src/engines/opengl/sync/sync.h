// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Queries and fences: GL 1.5's occlusion queries
// (ARB_occlusion_query, NV_occlusion_query) on the 3D engine's pixel count reports, and NV_fence on the GPU layer's
// fences.
//
// A query: glBeginQuery sets the pixel count to 0 and turns counting on; glEndQuery turns it off, has the GPU write the
// count into the query's report slot (gpu::REPORT_SLOTS of them, shared by the query objects) and inserts a fence. The
// result is available once that fence has passed: GL_QUERY_RESULT_AVAILABLE never waits, GL_QUERY_RESULT waits for the
// fence. The count is of pixels that pass the depth and stencil tests (samples, on multisampled buffers). A draw that
// writes nothing, which the NV2A refuses, is drawn while a query counts with every channel written and
// blended as (0, 1), which leaves the colour buffer as it was.

#pragma once

#include "engines/opengl/state/state.h"
#include <memory>
#include <unordered_map>

namespace xodk::graphics::gl {

struct QueryObject {
    GLuint name = 0;
    // GL_SAMPLES_PASSED once begun (0 before).
    GLenum target = 0;
    // The report slot the GPU writes the count into (-1: none yet), and the fence after it.
    int slot = -1;
    uint32_t fence = 0;
    // Whether a count is on its way (ended, not yet read) and the count read once the fence passed.
    bool pending = false;
    GLuint result = 0;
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
    // The query that counts now (null: none), and which query each report slot belongs to.
    QueryObject *active = nullptr;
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

// Whether query's count has arrived (wait: waits for it, at most a few seconds), and the count; queries never begun
// count 0.
[[nodiscard]] bool PixelQueryAvailable(Context &context, QueryObject &query, bool wait);

// Frees a query's report slot (glDeleteQueries).
void ReleaseQuerySlot(Context &context, QueryObject &query);

}  // namespace xodk::graphics::gl
