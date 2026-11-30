// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Occlusion queries on the 3D engine's pixel count reports (sync/sync.h): report slots, the begin and end blocks, and
// reading a count once the fence after its report has passed. The methods are those nxdk_pgraph_tests' zpass tests run
// on hardware: NV097_CLEAR_REPORT_VALUE and NV097_SET_ZPASS_PIXEL_COUNT_ENABLE before the draws, NV097_GET_REPORT after.

#include "engines/opengl/sync/sync.h"

#include <chrono>
#include <xodk/debug/output.hpp>
#include <thread>

namespace xodk::graphics::gl {

namespace {

// Words of the begin and end blocks.
constexpr size_t BEGIN_WORDS = 4;
constexpr size_t END_WORDS = 6;
// How long GL_QUERY_RESULT waits for a count.
constexpr auto RESULT_TIMEOUT = std::chrono::seconds(2);

// Whether a pending query's count is in its slot: the fence after the report has passed and the GPU wrote the slot.
bool HasArrived(const QueryObject &query)
{
    return gpu::HasPassed(query.fence) && gpu::IsReportWritten(static_cast<uint32_t>(query.slot));
}

// Reads a pending query's count once it has arrived (wait: waiting for it, with a timeout); true when it has the count.
bool CollectResult(QueryObject &query, bool wait)
{
    if (!query.pending)
        return true;
    if (wait) {
        auto started = std::chrono::steady_clock::now();
        while (!HasArrived(query) && std::chrono::steady_clock::now() - started < RESULT_TIMEOUT)
            std::this_thread::yield();
        if (!HasArrived(query))
            debug::output::Print("OpenGL: an occlusion query's count did not arrive within 2 s\n");
    }
    if (!HasArrived(query))
        return false;
    query.result = gpu::ReadReport(static_cast<uint32_t>(query.slot));
    query.pending = false;
    return true;
}

// A report slot for query: a free one, or the next one round the ring, whose query keeps the count it read (waiting for
// it if it is still on its way).
int TakeSlot(SyncState &sync, QueryObject &query)
{
    for (uint32_t tried = 0; tried < gpu::REPORT_SLOTS; tried++) {
        uint32_t slot = (sync.nextSlot + tried) % gpu::REPORT_SLOTS;
        if (sync.slotOwners[slot] == nullptr) {
            sync.slotOwners[slot] = &query;
            sync.nextSlot = slot + 1;
            return static_cast<int>(slot);
        }
    }
    uint32_t slot = sync.nextSlot % gpu::REPORT_SLOTS;
    QueryObject *owner = sync.slotOwners[slot];
    static_cast<void>(CollectResult(*owner, true));
    owner->slot = -1;
    sync.slotOwners[slot] = &query;
    sync.nextSlot = slot + 1;
    return static_cast<int>(slot);
}

}  // namespace

bool PixelQueryActive(const Context &context)
{
    return context.sync != nullptr && context.sync->active != nullptr;
}

void BeginPixelQuery(Context &context, QueryObject &query)
{
    SyncState &sync = *context.sync;
    // A count still on its way is read first: the slot is written again.
    static_cast<void>(CollectResult(query, true));
    if (query.slot < 0)
        query.slot = TakeSlot(sync, query);
    query.target = GL_SAMPLES_PASSED;
    sync.active = &query;
    gpu::PushBuffer push = gpu::Reserve(BEGIN_WORDS);
    push.Method(NV097_CLEAR_REPORT_VALUE, NV097_CLEAR_REPORT_VALUE_TYPE_ZPASS_PIXEL_CNT).Method(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, 1);
    gpu::EndPush(push);
}

void EndPixelQuery(Context &context, QueryObject &query)
{
    context.sync->active = nullptr;
    auto slot = static_cast<uint32_t>(query.slot);
    gpu::ClearReport(slot);
    uint32_t report = (NV097_GET_REPORT_TYPE_ZPASS_PIXEL_CNT << 24) | gpu::ReportOffset(slot);
    // The report object set again makes xemu write the report (gpu.hpp); the NV2A takes it as it is.
    gpu::PushBuffer push = gpu::Reserve(END_WORDS);
    push.Method(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, 0).Method(NV097_GET_REPORT, report).Method(NV097_SET_CONTEXT_DMA_REPORT, gpu::REPORT_HANDLE);
    gpu::EndPush(push);
    query.fence = gpu::InsertFence();
    query.pending = true;
}

bool PixelQueryAvailable(Context &context, QueryObject &query, bool wait)
{
    static_cast<void>(context);
    return CollectResult(query, wait);
}

void ReleaseQuerySlot(Context &context, QueryObject &query)
{
    if (query.slot < 0)
        return;
    SyncState &sync = *context.sync;
    // A count on its way still lands in the slot: the next query that takes it writes it again after.
    sync.slotOwners[query.slot] = nullptr;
    query.slot = -1;
}

}  // namespace xodk::graphics::gl
