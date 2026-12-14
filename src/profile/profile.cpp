// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The profiler's recorder (profile.hpp): a ring of events in the title's memory and the state block the PC finds by its
// symbol, xodk_profile_state, in the title's main.exe. `xodk profile capture` reads the block and the ring through the
// console's debugger, and asks a running title to start or stop by writing the block's request word, which EndFrame
// answers at the next frame.

#include <xodk/profile/profile.hpp>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <new>
#include <xmmintrin.h>
#include <xodk/runtime/memory.hpp>

#include "runtime/kernel/kernel.h"

// The state the PC reads (and writes the request word of), at a fixed layout that tools/xodk/xodk.py mirrors. In C
// linkage so that its symbol keeps its name in main.exe.
extern "C" {
struct xodk_profile_state_block {
    uint32_t magic = 0x46525058;          // "XPRF"
    uint32_t version = 1;                 // the format's version
    uint32_t eventBytes = xodk::profile::EVENT_BYTES;
    uint32_t capacity = 0;                // events in the ring (a power of two); 0 before the first Start
    uint32_t ring = 0;                    // the ring's address
    volatile uint32_t recording = 0;      // 1 while recording
    volatile uint32_t request = 0;        // written by the PC: 1 start, 2 stop; 0 once answered
    uint32_t requestedRingBytes = 0;      // with a start request: the ring's size (0: the default)
    std::atomic<uint32_t> written{0};     // events written since Start (the next event's index)
    uint32_t frames = 0;                  // frames ended since Start
    uint64_t cyclesPerSecond = 0;         // the processor's clock
};
xodk_profile_state_block xodk_profile_state;
}

// The offsets tools/xodk/xodk.py reads and writes (PROFILE_STATE, PROFILE_REQUEST_OFFSET, PROFILE_REQUESTED_BYTES_OFFSET).
static_assert(offsetof(xodk_profile_state_block, request) == 24 && offsetof(xodk_profile_state_block, requestedRingBytes) == 28);
static_assert(offsetof(xodk_profile_state_block, written) == 32 && offsetof(xodk_profile_state_block, cyclesPerSecond) == 40);
static_assert(sizeof(xodk_profile_state_block) == 48);

namespace xodk::profile {

namespace detail {
std::atomic<bool> recording{false};
}  // namespace detail

namespace {

// What the PC writes into the request word.
constexpr uint32_t REQUEST_START = 1;
constexpr uint32_t REQUEST_STOP = 2;
// The smallest ring: 2048 events.
constexpr size_t SMALLEST_RING_BYTES = 64 * 1024;
// How long the processor's clock is timed against the kernel's performance counter, once.
constexpr uint64_t CLOCK_MEASURE_DIVISOR = 50;  // a fiftieth of a second

Event *ring = nullptr;

// The processor's cycles a second, timed against the kernel's performance counter over a fiftieth of a second.
uint64_t MeasureCyclesPerSecond()
{
    uint64_t frequency = KeQueryPerformanceFrequency();
    uint64_t counterStart = KeQueryPerformanceCounter();
    uint64_t cyclesStart = __builtin_ia32_rdtsc();
    uint64_t counterEnd = counterStart;
    while (counterEnd - counterStart < frequency / CLOCK_MEASURE_DIVISOR)
        counterEnd = KeQueryPerformanceCounter();
    uint64_t cycles = __builtin_ia32_rdtsc() - cyclesStart;
    return cycles * frequency / (counterEnd - counterStart);
}

// The events a ring of bytes holds: a power of two, at least SMALLEST_RING_BYTES worth.
uint32_t EventsFor(size_t bytes)
{
    size_t events = std::max(bytes, SMALLEST_RING_BYTES) / EVENT_BYTES;
    uint32_t capacity = 1;
    while (static_cast<size_t>(capacity) * 2 <= events)
        capacity *= 2;
    return capacity;
}

}  // namespace

namespace detail {

void Write(EventType type, const char *name, int64_t value, uint16_t extra)
{
    xodk_profile_state_block &state = xodk_profile_state;
    uint32_t index = state.written.fetch_add(1, std::memory_order_relaxed);
    // Made on the stack, then stored into the ring with SSE's non-temporal stores: each event is a new 32-byte line, and a
    // plain store would first read that line from memory (about 500 cycles a span on a 1.4; the ring is far larger than
    // the cache). The next event's locked add, or the stop of the title the PC reads it in, flushes them.
    union alignas(16) {
        Event event;
        __m128 halves[2];
    } made;
    made.event.time = __builtin_ia32_rdtsc();
    made.event.sequence = index + 1;
    made.event.thread = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(KeGetCurrentThread()));
    made.event.name = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(name));
    made.event.type = static_cast<uint8_t>(type);
    // The sequence's low byte again in the second half, so that the PC can tell a half left from an earlier lap.
    made.event.check = static_cast<uint8_t>(index + 1);
    made.event.extra = extra;
    made.event.value = value;
    auto *slot = reinterpret_cast<float *>(&ring[index & (state.capacity - 1)]);
    _mm_stream_ps(slot, made.halves[0]);
    _mm_stream_ps(slot + 4, made.halves[1]);
}

}  // namespace detail

StartResult Start(const Settings &settings)
{
    xodk_profile_state_block &state = xodk_profile_state;
    if (detail::recording.load())
        return StartResult::ALREADY_RECORDING;
    uint32_t capacity = EventsFor(settings.ringBytes);
    // A ring of another size replaces the old one only while nothing records (a probe that tested the flag just before
    // Stop could still be writing for a moment: a title changes the size between captures, not during one).
    if (ring == nullptr || capacity != state.capacity) {
        // 32-byte aligned for the non-temporal stores (Write).
        auto *made = new (std::align_val_t{alignof(Event) > 32 ? alignof(Event) : 32}, std::nothrow) Event[capacity];
        if (made == nullptr)
            return StartResult::OUT_OF_MEMORY;
        if (ring != nullptr)
            ::operator delete[](ring, std::align_val_t{32});
        ring = made;
        state.capacity = capacity;
        state.ring = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(ring));
    }
    std::memset(static_cast<void *>(ring), 0, static_cast<size_t>(capacity) * EVENT_BYTES);
    if (state.cyclesPerSecond == 0)
        state.cyclesPerSecond = MeasureCyclesPerSecond();
    state.written.store(0);
    state.frames = 0;
    state.recording = 1;
    detail::recording.store(true);
    detail::Write(EventType::START, nullptr, static_cast<int64_t>(state.cyclesPerSecond));
    return StartResult::SUCCESS;
}

const char *DescribeStartResult(StartResult result)
{
    switch (result) {
    case StartResult::SUCCESS:
        return "recording";
    case StartResult::ALREADY_RECORDING:
        return "already recording";
    case StartResult::OUT_OF_MEMORY:
        return "no memory for the ring";
    }
    return "unknown";
}

void Stop()
{
    detail::recording.store(false);
    xodk_profile_state.recording = 0;
}

bool IsRecording()
{
    return detail::recording.load();
}

void EndFrame()
{
    xodk_profile_state_block &state = xodk_profile_state;
    uint32_t request = state.request;
    if (request != 0) {
        state.request = 0;
        if (request == REQUEST_START) {
            Settings settings;
            if (state.requestedRingBytes != 0)
                settings.ringBytes = state.requestedRingBytes;
            static_cast<void>(Start(settings));
        } else if (request == REQUEST_STOP) {
            Stop();
        }
    }
    if (!detail::recording.load(std::memory_order_relaxed))
        return;
    state.frames++;
    detail::Write(EventType::FRAME, nullptr, state.frames);
    detail::Write(EventType::COUNT, "free memory", static_cast<int64_t>(runtime::memory::GetAvailableMemoryBytes()));
}

Statistics GetStatistics()
{
    const xodk_profile_state_block &state = xodk_profile_state;
    uint64_t written = state.written.load();
    uint64_t overwritten = written > state.capacity ? written - state.capacity : 0;
    return Statistics{written, overwritten, state.frames};
}

}  // namespace xodk::profile
