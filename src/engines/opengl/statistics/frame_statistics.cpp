// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Frame statistics (frame_statistics.hpp): the CPU's clock around each frame, a ring of GL_TIMESTAMP queries for the
// GPU time of each frame and of its passes (each read once GL_QUERY_RESULT_AVAILABLE says the GPU wrote it, never
// waited for), the GL's draw count, the push buffer's waits and the memory figures, summed over a period
// (frame_period.h) and reported as one line.
//
// Time stamps rather than GL_TIME_ELAPSED queries: the GL runs one GL_TIME_ELAPSED query at a time, so the frame's
// query could not hold its passes' queries, nor a title's own. A time stamp is written once the draws before it are
// done, like a GL_TIME_ELAPSED query's ends, and needs no query to be active.

#include <xodk/graphics/gl/frame_statistics.hpp>

#include "engines/opengl/statistics/frame_period.h"

#include <GL/gl.h>
#include <GL/glext.h>
#include <algorithm>
#include <chrono>
#include <new>
#include <xodk/debug/output.hpp>
#include <xodk/graphics/gl.hpp>
#include <xodk/graphics/gpu.hpp>
#include <xodk/runtime/memory.hpp>

namespace xodk::graphics::gl {

namespace {

using Clock = std::chrono::steady_clock;

// The frames in the ring: a frame's time stamps are read two or three frames later; a frame whose slot still waits
// for the GPU four frames on is not measured (its slot is not written again before it is read).
constexpr int FRAME_SLOTS = 4;
// A frame's time stamps: its start and end, then each pass's start and end.
constexpr int FRAME_START = 0;
constexpr int FRAME_END = 1;
constexpr int FIRST_PASS_STAMP = 2;
constexpr int STAMPS_PER_FRAME = FIRST_PASS_STAMP + 2 * MAX_PASS_CALLS;

struct FrameSlot {
    GLuint stamps[STAMPS_PER_FRAME] = {};
    int passIndex[MAX_PASS_CALLS] = {};  // each ended pass's entry in the period's passes
    int passes = 0;                        // the passes ended in the frame
    bool pending = false;                  // ended, its time stamps not read yet
};

double MillisecondsBetween(Clock::time_point start, Clock::time_point end)
{
    return std::chrono::duration<double, std::milli>(end - start).count();
}

}  // namespace

struct FrameStatistics {
    FrameStatisticsSettings settings;
    FramePeriod period;
    FrameReport lastReport{};
    bool started = false;           // a BeginFrame came
    bool inFrame = false;           // between BeginFrame and EndFrame
    Clock::time_point periodStart;
    Clock::time_point frameStart;
    Clock::time_point lastFrameStart;
    uint64_t drawsAtFrameStart = 0;
    gpu::PushBufferStatistics pushBufferAtPeriodStart{};
    // The context the queries were made in (null: none made), the ring, the slot the frame being measured takes, whether
    // the frame is measured and whether one of its passes is open.
    Context *queryContext = nullptr;
    FrameSlot slots[FRAME_SLOTS];
    int nextSlot = 0;
    bool frameQueried = false;
    bool droppedPassSaid = false;   // the first pass dropped has been said in the debug output
    bool passOpen = false;
};

namespace {

// Reads a pending slot's time stamps once the GPU has written them all and adds the frame to the period; 0 (xemu's
// fixed time stamps) counts as not measured.
void CollectSlot(FrameStatistics &statistics, FrameSlot &slot)
{
    int used = FIRST_PASS_STAMP + 2 * slot.passes;
    for (int stamp = 0; stamp < used; stamp++) {
        GLuint available = GL_FALSE;
        glGetQueryObjectuiv(slot.stamps[stamp], GL_QUERY_RESULT_AVAILABLE, &available);
        if (available != GL_TRUE)
            return;
    }
    slot.pending = false;
    GLuint64 times[STAMPS_PER_FRAME] = {};
    for (int stamp = 0; stamp < used; stamp++) {
        glGetQueryObjectui64v(slot.stamps[stamp], GL_QUERY_RESULT, &times[stamp]);
        if (times[stamp] == 0)
            return;
    }
    if (times[FRAME_END] < times[FRAME_START])
        return;
    uint64_t passNanoseconds[MAX_PASS_CALLS] = {};
    for (int pass = 0; pass < slot.passes; pass++) {
        GLuint64 start = times[FIRST_PASS_STAMP + 2 * pass];
        GLuint64 end = times[FIRST_PASS_STAMP + 2 * pass + 1];
        passNanoseconds[pass] = end > start ? end - start : 0;
    }
    AddGpuFrame(statistics.period, times[FRAME_END] - times[FRAME_START], slot.passIndex, passNanoseconds, slot.passes);
}

// Whether the statistics' queries can run now: measuring, and a context current (the one they were made in, making
// them in the first).
bool QueriesReady(FrameStatistics &statistics)
{
    if (!statistics.settings.measureGpu)
        return false;
    Context *context = GetCurrentContext();
    if (context == nullptr)
        return false;
    if (statistics.queryContext == nullptr) {
        for (FrameSlot &slot : statistics.slots)
            glGenQueries(STAMPS_PER_FRAME, slot.stamps);
        statistics.queryContext = context;
    }
    return statistics.queryContext == context;
}

// Ends the period: makes its report, prints it as the settings say and starts the next period.
void Report(FrameStatistics &statistics, Clock::time_point now)
{
    gpu::MemoryStatistics heap = gpu::GetMemoryStatistics();
    gpu::PushBufferStatistics pushBuffer = gpu::GetPushBufferStatistics();
    statistics.period.pushBufferWaits = pushBuffer.waits - statistics.pushBufferAtPeriodStart.waits;
    statistics.period.pushBufferWaitCycles = pushBuffer.waitCycles - statistics.pushBufferAtPeriodStart.waitCycles;
    double seconds = MillisecondsBetween(statistics.periodStart, now) / 1000.0;
    statistics.lastReport = MakeFrameReport(statistics.period, seconds, static_cast<uint32_t>(runtime::memory::GetAvailableMemoryBytes()),
                                            static_cast<uint32_t>(heap.usedBytes), static_cast<uint32_t>(heap.reservedBytes));
    char line[debug::output::LINE_BYTES];
    FormatFrameReport(statistics.lastReport, statistics.settings.name, line, sizeof(line));
    // The debug output's formatter has no floating point: the line is formatted here and printed as text.
    if (statistics.settings.printToDebugOutput)
        debug::output::Print("%s\n", line);
    if (statistics.settings.file != nullptr) {
        std::fputs(line, statistics.settings.file);
        std::fputc('\n', statistics.settings.file);
        std::fflush(statistics.settings.file);
    }
    // The pass names keep their entries: the slots still on their way name them by entry.
    statistics.period = KeepPassNames(statistics.period);
    statistics.periodStart = now;
    statistics.pushBufferAtPeriodStart = pushBuffer;
}

// Whether the frame being measured can write its time stamps now (its context current).
bool CanStamp(const FrameStatistics &statistics)
{
    return statistics.inFrame && statistics.frameQueried && statistics.queryContext == GetCurrentContext();
}

}  // namespace

FrameStatistics *CreateFrameStatistics(const FrameStatisticsSettings &settings)
{
    auto *statistics = new (std::nothrow) FrameStatistics;
    if (statistics == nullptr)
        return nullptr;
    statistics->settings = settings;
    return statistics;
}

void DestroyFrameStatistics(FrameStatistics *statistics)
{
    if (statistics == nullptr)
        return;
    if (statistics->queryContext != nullptr && statistics->queryContext == GetCurrentContext()) {
        for (FrameSlot &slot : statistics->slots)
            glDeleteQueries(STAMPS_PER_FRAME, slot.stamps);
    }
    delete statistics;
}

void BeginFrame(FrameStatistics *statistics)
{
    if (statistics == nullptr || statistics->inFrame)
        return;
    Clock::time_point now = Clock::now();
    if (!statistics->started) {
        statistics->started = true;
        statistics->periodStart = now;
        statistics->pushBufferAtPeriodStart = gpu::GetPushBufferStatistics();
    } else {
        FramePeriod &period = statistics->period;
        double frame = MillisecondsBetween(statistics->lastFrameStart, now);
        period.timedFrames++;
        period.frameMilliseconds += frame;
        period.longestFrameMilliseconds = std::max(period.longestFrameMilliseconds, frame);
    }
    statistics->lastFrameStart = now;
    statistics->frameStart = now;
    statistics->inFrame = true;
    statistics->passOpen = false;
    statistics->drawsAtFrameStart = GetDrawCount();
    statistics->frameQueried = QueriesReady(*statistics);
    if (!statistics->frameQueried)
        return;
    FrameSlot &slot = statistics->slots[statistics->nextSlot];
    if (slot.pending)
        CollectSlot(*statistics, slot);
    // Still on its way four frames on: this frame goes unmeasured rather than wait for the GPU.
    if (slot.pending) {
        statistics->frameQueried = false;
        return;
    }
    slot.passes = 0;
    glQueryCounter(slot.stamps[FRAME_START], GL_TIMESTAMP);
}

void BeginPass(FrameStatistics *statistics, const char *name)
{
    if (statistics == nullptr || !CanStamp(*statistics))
        return;
    EndPass(statistics);
    FrameSlot &slot = statistics->slots[statistics->nextSlot];
    int index = slot.passes == MAX_PASS_CALLS ? -1 : FindPass(statistics->period, name);
    if (index < 0) {
        if (!statistics->droppedPassSaid) {
            statistics->droppedPassSaid = true;
            debug::output::Print("%s: pass \"%s\" is untimed: more than %d calls of BeginPass in a frame, or more than %d pass names\n",
                                 statistics->settings.name, name, MAX_PASS_CALLS, MAX_FRAME_PASSES);
        }
        return;
    }
    slot.passIndex[slot.passes] = index;
    glQueryCounter(slot.stamps[FIRST_PASS_STAMP + 2 * slot.passes], GL_TIMESTAMP);
    statistics->passOpen = true;
}

void EndPass(FrameStatistics *statistics)
{
    if (statistics == nullptr || !statistics->passOpen || !CanStamp(*statistics))
        return;
    FrameSlot &slot = statistics->slots[statistics->nextSlot];
    glQueryCounter(slot.stamps[FIRST_PASS_STAMP + 2 * slot.passes + 1], GL_TIMESTAMP);
    slot.passes++;
    statistics->passOpen = false;
}

bool EndFrame(FrameStatistics *statistics)
{
    if (statistics == nullptr || !statistics->inFrame)
        return false;
    if (CanStamp(*statistics)) {
        EndPass(statistics);
        int ended = statistics->nextSlot;
        glQueryCounter(statistics->slots[ended].stamps[FRAME_END], GL_TIMESTAMP);
        statistics->slots[ended].pending = true;
        statistics->nextSlot = (ended + 1) % FRAME_SLOTS;
        for (int index = 0; index < FRAME_SLOTS; index++) {
            if (index != ended && statistics->slots[index].pending)
                CollectSlot(*statistics, statistics->slots[index]);
        }
    }
    statistics->inFrame = false;
    statistics->passOpen = false;
    Clock::time_point now = Clock::now();
    FramePeriod &period = statistics->period;
    double cpu = MillisecondsBetween(statistics->frameStart, now);
    period.frames++;
    period.cpuMilliseconds += cpu;
    period.longestCpuMilliseconds = std::max(period.longestCpuMilliseconds, cpu);
    period.draws += GetDrawCount() - statistics->drawsAtFrameStart;
    if (MillisecondsBetween(statistics->periodStart, now) < static_cast<double>(statistics->settings.reportSeconds) * 1000.0)
        return false;
    Report(*statistics, now);
    return true;
}

FrameReport GetLastFrameReport(const FrameStatistics *statistics)
{
    return statistics != nullptr ? statistics->lastReport : FrameReport{};
}

}  // namespace xodk::graphics::gl
