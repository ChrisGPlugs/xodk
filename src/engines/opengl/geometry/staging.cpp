// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The staging ring: GPU memory client arrays are copied into before a draw reads
// them. The ring's eight segments are used in turn; when the head leaves a segment, the next allocation (by then every
// draw that read the segment is in the push buffer) inserts a fence for it, and the head waits for that fence before it
// comes back to the segment a lap later, by when the GPU is normally long done with it.

#include "engines/opengl/geometry/geometry.h"

#include <xodk/debug/output.hpp>
#include <xodk/profile/profile.hpp>

namespace xodk::graphics::gl {

namespace {

// Staged arrays start on 16-byte boundaries.
constexpr size_t STAGING_ALIGNMENT = 16;
// How long the head waits for the GPU to finish with a segment.
constexpr uint32_t STAGING_TIMEOUT_MILLISECONDS = 1000;

// Leaves the head's segments from first to last (inclusive) behind.
void LeaveSegments(Staging &staging, size_t first, size_t last)
{
    for (size_t segment = first; segment <= last; segment++)
        staging.leftSegments |= 1u << segment;
}

// Gives the segments left behind a fence: every draw that read them is in the push buffer.
void FenceLeftSegments(Staging &staging)
{
    if (staging.leftSegments == 0)
        return;
    uint32_t fence = gpu::InsertFence();
    for (size_t segment = 0; segment < STAGING_SEGMENTS; segment++) {
        if ((staging.leftSegments & (1u << segment)) != 0)
            staging.segmentFences[segment] = fence;
    }
    staging.leftSegments = 0;
}

// Waits until the GPU is done with a segment the head enters.
void EnterSegment(Staging &staging, size_t segment)
{
    uint32_t fence = staging.segmentFences[segment];
    if (fence == 0 || gpu::HasPassed(fence))
        return;
    uint64_t started = __builtin_ia32_rdtsc();
    profile::BeginWait("staging room");
    if (!gpu::WaitForFence(fence, STAGING_TIMEOUT_MILLISECONDS))
        debug::output::Print("OpenGL: the GPU did not finish with the staging memory within %u ms\n", STAGING_TIMEOUT_MILLISECONDS);
    profile::EndWait("staging room");
    staging.waits++;
    staging.waitCycles += __builtin_ia32_rdtsc() - started;
}

}  // namespace

uint8_t *AllocateStaging(Context &context, size_t bytes)
{
    Staging &staging = context.staging;
    if (bytes == 0 || bytes > staging.bytes)
        return nullptr;
    FenceLeftSegments(staging);
    size_t start = (staging.head + STAGING_ALIGNMENT - 1) & ~(STAGING_ALIGNMENT - 1);
    if (start + bytes > staging.bytes) {
        // Around to the front: the segments to the end are behind the head now (and only earlier draws read them).
        LeaveSegments(staging, staging.segment, STAGING_SEGMENTS - 1);
        FenceLeftSegments(staging);
        start = 0;
        staging.segment = 0;
        staging.laps++;
        EnterSegment(staging, 0);
    }
    size_t last = (start + bytes - 1) / (staging.bytes / STAGING_SEGMENTS);
    for (size_t segment = staging.segment + 1; segment <= last; segment++)
        EnterSegment(staging, segment);
    // The segments before the last one this allocation reaches are behind the head once its draw is in the push buffer.
    if (last > staging.segment)
        LeaveSegments(staging, staging.segment, last - 1);
    staging.segment = last;
    staging.head = start + bytes;
    return staging.memory + start;
}

}  // namespace xodk::graphics::gl
