// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The profiler's recorder: what a title's frames, threads and waits do, as time-stamped events in a ring of memory, for
// `xodk profile` on the PC to read through the console's debugger and show (the timeline in VS Code's extension, a report
// for agents). The C API is <xodk/profile/profile.h>.
//
// Off by default: until Start (or `xodk profile capture`, which asks a running title to start), each probe costs one
// test of a flag. Recording, an event costs a read of the processor's clock and a few stores (no lock); the ring holds
// RING_BYTES / EVENT_BYTES events, the oldest overwritten first.
//
//     xodk::profile::Start();                     // or let `xodk profile capture` start it
//     for (;;) {
//         {
//             XODK_PROFILE_SCOPE("simulate");     // a span on this thread's track
//             Simulate();
//         }
//         xodk::profile::Count("enemies", enemies.size());
//         Draw();
//         SDL_GL_SwapWindow(window);              // the SDK marks the frame, the swap's wait and the GPU's passes
//     }
//
// The SDK records its own events where they matter: each frame (OpenGL's swap, the canvas and SDL's renderer), the swap's
// wait, the CPU's waits for push buffer and staging room, the GPU's time for each frame and pass (with frame statistics,
// <xodk/graphics/gl/frame_statistics.hpp>), and free memory and the GPU heap each frame. Names are string literals: the
// ring keeps their addresses, and the PC reads the text from the console.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace xodk::profile {

// The ring's size by default, and the bytes of one event.
inline constexpr size_t DEFAULT_RING_BYTES = 2 * 1024 * 1024;
inline constexpr size_t EVENT_BYTES = 32;

// What an event records (the ring's format, which `xodk profile` reads; tools/xodk/xodk.py mirrors it).
enum class EventType : uint8_t {
    START = 1,        // recording started: value is the processor's clock in cycles a second
    SCOPE_BEGIN = 2,  // a span starts on the thread
    SCOPE_END = 3,    // and ends
    MARK = 4,         // a moment, with value
    COUNT = 5,        // a counter's value
    FRAME = 6,        // a frame ended: value is its number
    WAIT_BEGIN = 7,   // the thread waits for the GPU (push buffer or staging room, a back buffer)
    WAIT_END = 8,
    GPU_FRAME = 9,    // the GPU's time for a frame, in nanoseconds (read a few frames later); extra: the frame's number
    GPU_PASS = 10,    // the GPU's time for a pass of that frame (frame statistics' passes)
};

// One event as the ring holds it (EVENT_BYTES).
struct Event {
    uint64_t time;       // the processor's clock (rdtsc)
    uint32_t sequence;   // the event's number since Start, plus 1 (0: not written yet)
    uint32_t thread;     // the thread that wrote it (its kernel thread object)
    uint32_t name;       // the address of its name (a string literal), or 0
    uint8_t type;        // EventType
    uint8_t check;       // the sequence's low byte again: a half left from an earlier lap does not match
    uint16_t extra;      // GPU events: the frame's number (its low 16 bits)
    int64_t value;
};
static_assert(sizeof(Event) == EVENT_BYTES);

namespace detail {
// Whether recording is on: the probes' one test.
extern std::atomic<bool> recording;
void Write(EventType type, const char *name, int64_t value, uint16_t extra = 0);
}  // namespace detail

struct Settings {
    size_t ringBytes = DEFAULT_RING_BYTES;  // rounded down to a power of two events, at least 64 KB
};

enum class StartResult : uint8_t {
    SUCCESS,
    ALREADY_RECORDING,
    OUT_OF_MEMORY,
};

// Starts recording into a ring of settings.ringBytes (made the first time, and made again for another size).
[[nodiscard]] StartResult Start(const Settings &settings = {});
[[nodiscard]] const char *DescribeStartResult(StartResult result);

// Stops recording; the ring keeps what it holds until the next Start, for the PC to read.
void Stop();

[[nodiscard]] bool IsRecording();

// Spans on the calling thread's track: BeginScope and EndScope pair up by nesting (the name of EndScope is for the
// report's checks). Prefer XODK_PROFILE_SCOPE, which ends the span when the block does.
inline void BeginScope(const char *name)
{
    if (detail::recording.load(std::memory_order_relaxed))
        detail::Write(EventType::SCOPE_BEGIN, name, 0);
}

inline void EndScope(const char *name)
{
    if (detail::recording.load(std::memory_order_relaxed))
        detail::Write(EventType::SCOPE_END, name, 0);
}

// A moment on the calling thread's track (a checkpoint, an event in the title), with a value.
inline void Mark(const char *name, int64_t value = 0)
{
    if (detail::recording.load(std::memory_order_relaxed))
        detail::Write(EventType::MARK, name, value);
}

// A value over time (a counter's track): enemies alive, bytes loaded, voices playing.
inline void Count(const char *name, int64_t value)
{
    if (detail::recording.load(std::memory_order_relaxed))
        detail::Write(EventType::COUNT, name, value);
}

// A wait for the GPU on the calling thread (the SDK's own: push buffer and staging room, a back buffer).
inline void BeginWait(const char *name)
{
    if (detail::recording.load(std::memory_order_relaxed))
        detail::Write(EventType::WAIT_BEGIN, name, 0);
}

inline void EndWait(const char *name)
{
    if (detail::recording.load(std::memory_order_relaxed))
        detail::Write(EventType::WAIT_END, name, 0);
}

// A frame ends: the SDK calls it at each swap; a title that presents frames another way calls it itself. It also starts
// or stops recording when the PC asked for it (`xodk profile capture`).
void EndFrame();

// What the recorder has written since Start, for a title's own checks: events, and those overwritten before being read
// (the ring wrapped).
struct Statistics {
    uint64_t events;
    uint64_t overwritten;
    uint64_t frames;
};
[[nodiscard]] Statistics GetStatistics();

// A span that ends with the block it is made in.
class Scope {
public:
    explicit Scope(const char *name) : name(name)
    {
        BeginScope(name);
    }

    ~Scope()
    {
        EndScope(name);
    }

    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;

private:
    const char *name;
};

}  // namespace xodk::profile

#define XODK_PROFILE_JOIN_NAMES(first, second) first##second
#define XODK_PROFILE_SCOPE_NAMED(name, line) ::xodk::profile::Scope XODK_PROFILE_JOIN_NAMES(profileScope, line)(name)
// A span named name (a string literal) from here to the end of the block.
#define XODK_PROFILE_SCOPE(name) XODK_PROFILE_SCOPE_NAMED(name, __LINE__)
