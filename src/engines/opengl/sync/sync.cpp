// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Occlusion and timer queries on the 3D engine's reports (sync/sync.h): report slots, the begin and end blocks, and
// reading a result once the fence after its last report has passed. The methods are those nxdk_pgraph_tests' zpass tests
// run on hardware: NV097_CLEAR_REPORT_VALUE and NV097_SET_ZPASS_PIXEL_COUNT_ENABLE before the draws, NV097_GET_REPORT
// after; a timer query sends NV097_GET_REPORT alone and reads the slot's time stamp.

#include "engines/opengl/sync/sync.h"

#include <chrono>
#include <initializer_list>
#include <xodk/debug/output.hpp>
#include <thread>

namespace xodk::graphics::gl {

namespace {

// Words of the occlusion begin and end blocks, and of a report alone.
constexpr size_t BEGIN_WORDS = 4;
constexpr size_t END_WORDS = 6;
constexpr size_t REPORT_WORDS = 4;
// How long GL_QUERY_RESULT waits for a result.
constexpr auto RESULT_TIMEOUT = std::chrono::seconds(2);

// Whether the debug output has said that the reports' time stamps are xemu's fixed one.
bool fixedStampSaid = false;

// Whether a slot holds a written report.
bool IsSlotWritten(int slot)
{
    return slot >= 0 && gpu::IsReportWritten(static_cast<uint32_t>(slot));
}

// Whether a pending query's result is in its slots: the fence after the last report has passed and the GPU wrote them.
bool HasArrived(const QueryObject &query)
{
    if (!gpu::HasPassed(query.fence) || !IsSlotWritten(query.slot))
        return false;
    return query.target != GL_TIME_ELAPSED || IsSlotWritten(query.beginSlot);
}

// A report's time stamp in nanoseconds; 0 for xemu's fixed one (once said on the debug output).
uint64_t ReportNanoseconds(int slot)
{
    uint64_t stamp = gpu::ReadReportTime(static_cast<uint32_t>(slot));
    if (stamp != gpu::XEMU_REPORT_TIME)
        return stamp;
    if (!fixedStampSaid) {
        fixedStampSaid = true;
        debug::output::Print("OpenGL: the GPU writes a fixed time stamp into its reports (xemu): timer queries give 0\n");
    }
    return 0;
}

// The result of a query whose reports have arrived: the count, the time between its two reports, or the time stamp.
uint64_t ReadResult(const QueryObject &query)
{
    switch (query.target) {
    case GL_TIME_ELAPSED: {
        uint64_t begin = ReportNanoseconds(query.beginSlot);
        uint64_t end = ReportNanoseconds(query.slot);
        return end > begin ? end - begin : 0;
    }
    case GL_TIMESTAMP:
        return ReportNanoseconds(query.slot);
    default:
        return gpu::ReadReport(static_cast<uint32_t>(query.slot));
    }
}

// Reads a pending query's result once it has arrived (wait: waiting for it, with a timeout); true when it has it.
bool CollectResult(QueryObject &query, bool wait)
{
    if (!query.pending)
        return true;
    if (wait) {
        auto started = std::chrono::steady_clock::now();
        while (!HasArrived(query) && std::chrono::steady_clock::now() - started < RESULT_TIMEOUT)
            std::this_thread::yield();
        if (!HasArrived(query))
            debug::output::Print("OpenGL: a query's result did not arrive within 2 s\n");
    }
    if (!HasArrived(query))
        return false;
    query.result = ReadResult(query);
    query.pending = false;
    return true;
}

// Gives back both of a query's slots.
void FreeSlots(SyncState &sync, QueryObject &query)
{
    for (int *slot : {&query.slot, &query.beginSlot}) {
        if (*slot >= 0 && sync.slotOwners[*slot] == &query)
            sync.slotOwners[*slot] = nullptr;
        *slot = -1;
    }
}

// A report slot for query: a free one, or the next one round the ring whose query is not active now; that query keeps the
// result it read (waiting for it if it is still on its way) and gives back its slots.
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
    for (uint32_t tried = 0; tried < gpu::REPORT_SLOTS; tried++) {
        uint32_t slot = (sync.nextSlot + tried) % gpu::REPORT_SLOTS;
        QueryObject *owner = sync.slotOwners[slot];
        if (owner == &query || owner == sync.active || owner == sync.activeTimer)
            continue;
        static_cast<void>(CollectResult(*owner, true));
        FreeSlots(sync, *owner);
        sync.slotOwners[slot] = &query;
        sync.nextSlot = slot + 1;
        return static_cast<int>(slot);
    }
    // Every slot belongs to query or an active query: never with REPORT_SLOTS above 3.
    return -1;
}

// Has the GPU write a report into slot once the draws before it are done. The report object set again makes xemu write
// the report (gpu.hpp); the NV2A takes it as it is.
void WriteReport(int slot)
{
    if (slot < 0)
        return;
    auto reportSlot = static_cast<uint32_t>(slot);
    gpu::ClearReport(reportSlot);
    uint32_t report = (NV097_GET_REPORT_TYPE_ZPASS_PIXEL_CNT << 24) | gpu::ReportOffset(reportSlot);
    gpu::PushBuffer push = gpu::Reserve(REPORT_WORDS);
    push.Method(NV097_GET_REPORT, report).Method(NV097_SET_CONTEXT_DMA_REPORT, gpu::REPORT_HANDLE);
    gpu::EndPush(push);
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

void BeginTimerQuery(Context &context, QueryObject &query)
{
    SyncState &sync = *context.sync;
    // A result still on its way is read first: the slots are written again.
    static_cast<void>(CollectResult(query, true));
    query.target = GL_TIME_ELAPSED;
    if (query.slot < 0)
        query.slot = TakeSlot(sync, query);
    if (query.beginSlot < 0)
        query.beginSlot = TakeSlot(sync, query);
    sync.activeTimer = &query;
    WriteReport(query.beginSlot);
}

void EndTimerQuery(Context &context, QueryObject &query)
{
    context.sync->activeTimer = nullptr;
    WriteReport(query.slot);
    query.fence = gpu::InsertFence();
    query.pending = true;
}

void CountTimestamp(Context &context, QueryObject &query)
{
    SyncState &sync = *context.sync;
    static_cast<void>(CollectResult(query, true));
    query.target = GL_TIMESTAMP;
    if (query.slot < 0)
        query.slot = TakeSlot(sync, query);
    WriteReport(query.slot);
    query.fence = gpu::InsertFence();
    query.pending = true;
}

bool QueryResultAvailable(Context &context, QueryObject &query, bool wait)
{
    static_cast<void>(context);
    return CollectResult(query, wait);
}

void ReleaseQuerySlot(Context &context, QueryObject &query)
{
    // A result on its way still lands in the slots: the next query that takes one writes it again after.
    FreeSlots(*context.sync, query);
}

}  // namespace xodk::graphics::gl
