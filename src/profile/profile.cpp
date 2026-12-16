// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The profiler's recorder (profile.hpp): a ring of events in the title's memory and the state block the PC finds by its
// symbol, xodk_profile_state, in the title's main.exe. `xodk profile capture` reads the block and the ring through the
// console's debugger, and asks a running title to start or stop by writing the block's request word, which EndFrame
// answers at the next frame.

#include <xodk/profile/profile.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <iterator>
#include <malloc.h>
#include <mutex>
#include <new>
#include <thread>
#include <xmmintrin.h>
#include <xodk/runtime/memory.hpp>

#include "runtime/kernel/kernel.h"

// The state the PC reads (and writes the request word of), at a fixed layout that tools/xodk/xodk.py mirrors. In C
// linkage so that its symbol keeps its name in main.exe.
extern "C" {
struct xodk_profile_state_block {
    uint32_t magic = 0x46525058;          // "XPRF"
    uint32_t version = 5;                 // the format's version (2: the pictures after requestedOptions; 3: the stacks and
                                          // allocations after them; 4: the thread names table; 5: the debug output ring)
    uint32_t eventBytes = xodk::profile::EVENT_BYTES;
    uint32_t capacity = 0;                // events in the ring (a power of two); 0 before the first Start
    uint32_t ring = 0;                    // the ring's address
    volatile uint32_t recording = 0;      // 1 while recording
    volatile uint32_t request = 0;        // written by the PC: 1 start, 2 stop; 0 once answered
    uint32_t requestedRingBytes = 0;      // with a start request: the ring's size (0: the default)
    std::atomic<uint32_t> written{0};     // events written since Start (the next event's index)
    uint32_t frames = 0;                  // frames ended since Start
    uint64_t cyclesPerSecond = 0;         // the processor's clock
    uint32_t options = 0;                 // while recording: 1 draws recorded in detail
    uint32_t requestedOptions = 0;        // with a start request: the options (the same bits)
    uint32_t pictures = 0;                // the pictures of a frame's draws (Settings::pictures): their memory's address;
    uint32_t pictureUsed = 0;             // the bytes taken: each picture a u16 width and height, then its RGB565 pixels
    uint32_t pictureCount = 0;            // pictures taken
    uint32_t pictureBytes = 0;            // the memory's size
    uint32_t stacks = 0;                  // the stacks' ring (RecordStack): its address, STACK_SLOT_BYTES a stack
    uint32_t stackSlots = 0;              // its stacks (a power of two)
    std::atomic<uint32_t> stackWritten{0};  // stacks written since Start (stack number N is in slot (N - 1) % stackSlots)
    uint32_t allocations = 0;             // the outstanding allocations (Settings::allocations): their records' address,
    uint32_t allocationSlots = 0;         // the records (ALLOCATION_SLOT_BYTES each; an address of 0 is a free one)
    uint32_t allocationsMade = 0;         // allocations made while recording
    uint32_t allocationsUntracked = 0;    // and those with no free record (outstanding ones the PC cannot see)
    uint32_t allocationBytesMade = 0;     // the bytes the allocations made while recording asked for
    uint32_t threadNames = 0;             // the thread names table (xodk_profile_threads): its address
    uint32_t threadNameSlots = 0;         // its entries
    uint32_t logRing = 0;                 // the debug output's text ring: its address
    uint32_t logSize = 0;                 // its bytes
    std::atomic<uint32_t> logWritten{0};  // lines written since Start (positions count bytes, modulo logSize)
};
xodk_profile_state_block xodk_profile_state;

// The thread names NameThread records: a count, then entries of the kernel thread object address (the same as Event::thread)
// and a name of up to 27 bytes and its terminator. Keep the layout in step with tools/xodk/xodk.py (PROFILE_THREAD_NAME).
struct xodk_profile_thread_name_entry {
    uint32_t thread;
    char name[28];
};
struct xodk_profile_thread_names {
    uint32_t count;
    xodk_profile_thread_name_entry entries[32];
};
xodk_profile_thread_names xodk_profile_threads;
}

// The offsets tools/xodk/xodk.py reads and writes (PROFILE_STATE, PROFILE_REQUEST_OFFSET, PROFILE_REQUESTED_BYTES_OFFSET).
static_assert(offsetof(xodk_profile_state_block, request) == 24 && offsetof(xodk_profile_state_block, requestedRingBytes) == 28);
static_assert(offsetof(xodk_profile_state_block, written) == 32 && offsetof(xodk_profile_state_block, cyclesPerSecond) == 40);
static_assert(offsetof(xodk_profile_state_block, options) == 48 && offsetof(xodk_profile_state_block, requestedOptions) == 52);
static_assert(offsetof(xodk_profile_state_block, pictures) == 56 && offsetof(xodk_profile_state_block, pictureUsed) == 60
              && offsetof(xodk_profile_state_block, pictureCount) == 64);
static_assert(offsetof(xodk_profile_state_block, stacks) == 72 && offsetof(xodk_profile_state_block, stackWritten) == 80
              && offsetof(xodk_profile_state_block, allocations) == 84 && offsetof(xodk_profile_state_block, allocationBytesMade) == 100);
static_assert(offsetof(xodk_profile_state_block, threadNames) == 104 && offsetof(xodk_profile_state_block, threadNameSlots) == 108);
static_assert(offsetof(xodk_profile_state_block, logRing) == 112 && offsetof(xodk_profile_state_block, logSize) == 116
              && offsetof(xodk_profile_state_block, logWritten) == 120);
static_assert(sizeof(xodk_profile_state_block) == 128);
static_assert(sizeof(xodk_profile_thread_name_entry) == 32 && sizeof(xodk_profile_thread_names) == 1028);

namespace xodk::profile {

namespace detail {
std::atomic<bool> recording{false};
std::atomic<bool> recordingDraws{false};
std::atomic<bool> capturingFrame{false};
std::atomic<bool> capturingPictures{false};
std::atomic<bool> recordingAllocations{false};
uint32_t drawCallSite = 0;
}  // namespace detail

namespace {

// The options' bits (the state block's options and requestedOptions).
constexpr uint32_t OPTION_DRAWS = 1;
constexpr uint32_t OPTION_CAPTURE_FRAME = 2;
constexpr uint32_t OPTION_PICTURES = 4;
constexpr uint32_t OPTION_ALLOCATIONS = 8;
// What the PC writes into the request word.
constexpr uint32_t REQUEST_START = 1;
constexpr uint32_t REQUEST_STOP = 2;
constexpr uint32_t REQUEST_SNAPSHOT = 3;
// The frames between two counts of the heap.
constexpr uint32_t HEAP_COUNT_FRAMES = 60;
// The smallest ring: 2048 events.
constexpr size_t SMALLEST_RING_BYTES = 64 * 1024;
// How long the processor's clock is timed against the kernel's performance counter, once.
constexpr uint64_t CLOCK_MEASURE_DIVISOR = 50;  // a fiftieth of a second

Event *ring = nullptr;
// The snapshots asked for (Snapshot, or the PC's request).
std::atomic<uint32_t> snapshotNumber{0};
// The draws of a captured frame recorded with their GPU time since Start.
std::atomic<uint32_t> gpuDraws{0};

// The paths files were opened with while recording (KeepPath), each where the PC reads names (a string of at most
// PATH_BYTES - 1 bytes), and the open handles' paths (RememberFile): made with the first recording, never freed (the
// ring's events point into it), behind one lock, as opens and closes are rare next to the reads they name.
constexpr size_t PATH_BYTES = 128;
constexpr size_t PATHS = 256;
constexpr size_t HANDLES = 64;
struct FileNames {
    char paths[PATHS][PATH_BYTES];
    size_t pathCount;
    void *handles[HANDLES];
    const char *handlePaths[HANDLES];
};
FileNames *fileNames = nullptr;
std::mutex fileNamesLock;
// Protects the thread names table (NameThread), which any thread may write while the PC reads it.
std::mutex threadNamesLock;
// The names of paths the profiler did not keep.
constexpr const char *OTHER_PATHS = "(more paths than the profiler keeps)";
constexpr const char *EARLIER_FILE = "(a file opened before the recording)";
// Run-time span names (KeepName): 1,024 names of 64 bytes, made on first use and never freed (the ring's events point at
// them), behind one lock.
constexpr size_t RUNTIME_NAME_BYTES = 64;
constexpr size_t RUNTIME_NAMES = 1024;
struct RuntimeNames {
    char names[RUNTIME_NAMES][RUNTIME_NAME_BYTES];
    size_t count;
};
RuntimeNames *runtimeNames = nullptr;
std::mutex runtimeNamesLock;
constexpr const char *OTHER_NAMES = "(more names than the profiler keeps)";
// The debug output's text ring (WriteLog): a power of two, allocated with recording and freed at Stop.
constexpr size_t LOG_RING_BYTES = 64 * 1024;
char *logRing = nullptr;
// Pictures asked for: taken in the first frame after the timed one (or after the next EndFrame without one), so their
// waits for the GPU never reach the per-draw GPU times. Their memory, made at Start and given back at Stop.
std::atomic<bool> picturesAsked{false};
uint8_t *pictureMemory = nullptr;
// A frame capture asked for: the frame after the next EndFrame is captured.
std::atomic<bool> frameCaptureAsked{false};

// The stacks' ring (RecordStack): slots of a stack's number, then its copy. The PC checks the number, so a slot written
// again after a lap is not taken for the stack it held. Made at Start, given back at the next.
struct StackSlot {
    uint32_t number;
    uint32_t spare;
    StackCopy copy;
};
static_assert(sizeof(StackSlot) == 512);
StackSlot *stackSlots = nullptr;

// The outstanding allocations (RecordAllocation, RecordFree): records found by their address through buckets of
// chains, unused records on a chain of their own. Made at Start, given back at Stop, all behind one spin lock (the heap's
// callers are on any thread, and the lock must not allocate).
struct AllocationSlot {
    uint32_t address;  // 0: not in use
    uint32_t bytes;
    uint32_t next;     // the next record on its chain, plus 1 (0: the end)
    uint32_t frame;    // the frame it was allocated in (frames since Start)
    StackCopy copy;
};
static_assert(sizeof(AllocationSlot) == 520);
AllocationSlot *allocationSlots = nullptr;
uint32_t *allocationBuckets = nullptr;
uint32_t allocationBucketMask = 0;
uint32_t freeAllocationSlots = 0;  // the first unused record, plus 1
uint32_t outstandingAllocations = 0;  // the records in use
std::atomic_flag allocationLock;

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

// Copies the state of this function's caller as it will be once this returns: the return address, the stack pointer
// above it, the caller's frame pointer (saved first by this function, which has a frame of its own as it asks for its
// frame's address) and the stack from there up, at most to the thread's stack base.
[[gnu::noinline]] void CopyStack(StackCopy &copy)
{
    auto *frame = static_cast<uint32_t *>(__builtin_frame_address(0));
    uint32_t esp = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(frame)) + 8;
    copy.eip = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(__builtin_return_address(0)));
    copy.esp = esp;
    copy.ebp = frame[0];
    uint32_t base = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(KeGetCurrentThread()->StackBase));
    uint32_t words = base > esp ? std::min<uint32_t>((base - esp) / 4, STACK_WORDS) : 0;
    copy.words = static_cast<uint16_t>(words);
    std::memcpy(copy.stack, reinterpret_cast<const void *>(static_cast<uintptr_t>(esp)), words * 4);
}

// Spins a little, then sleeps a millisecond a try: a lower-priority thread holding the lock runs only while the waiting
// one sleeps (the console schedules by priority, so a yield or a spin would wait for ever, as the heap's own lock says in
// src/runtime/c/memory_mapping.cpp).
void LockAllocations()
{
    int tries = 0;
    while (allocationLock.test_and_set(std::memory_order_acquire)) {
        if (++tries < 64)
            __builtin_ia32_pause();
        else
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

void UnlockAllocations()
{
    allocationLock.clear(std::memory_order_release);
}

uint32_t BucketOf(uint32_t address)
{
    // Heap blocks are 8-byte aligned: the bits above those, mixed.
    return ((address >> 3) * 2654435761u >> 7) & allocationBucketMask;
}

// The allocation records' memory: what was asked for, at most a third of what is free (null with allocations off).
void MakeAllocationRecords(const Settings &settings)
{
    xodk_profile_state_block &state = xodk_profile_state;
    state.allocationsMade = state.allocationsUntracked = state.allocationBytesMade = 0;
    if (!settings.allocations)
        return;
    size_t bytes = std::min(settings.allocationBytes, runtime::memory::GetAvailableMemoryBytes() / 3);
    auto slots = static_cast<uint32_t>(bytes / sizeof(AllocationSlot));
    uint32_t buckets = 1;
    while (buckets < slots)
        buckets *= 2;
    if (slots == 0)
        return;
    allocationSlots = new (std::nothrow) AllocationSlot[slots];
    allocationBuckets = new (std::nothrow) uint32_t[buckets]();
    if (allocationSlots == nullptr || allocationBuckets == nullptr) {
        delete[] allocationSlots;
        delete[] allocationBuckets;
        allocationSlots = nullptr;
        allocationBuckets = nullptr;
        return;
    }
    for (uint32_t index = 0; index < slots; index++) {
        allocationSlots[index].address = 0;
        allocationSlots[index].next = index + 1 < slots ? index + 2 : 0;
    }
    freeAllocationSlots = 1;
    outstandingAllocations = 0;
    allocationBucketMask = buckets - 1;
    state.allocations = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(allocationSlots));
    state.allocationSlots = slots;
}

// Gives the allocation records back, once nothing records into them.
void FreeAllocationRecords()
{
    detail::recordingAllocations.store(false);
    LockAllocations();
    AllocationSlot *slots = allocationSlots;
    uint32_t *buckets = allocationBuckets;
    allocationSlots = nullptr;
    allocationBuckets = nullptr;
    xodk_profile_state.allocations = xodk_profile_state.allocationSlots = 0;
    UnlockAllocations();
    delete[] slots;
    delete[] buckets;
}

}  // namespace

namespace detail {

// Writes one event at index (its place: index modulo the ring's size).
void WriteAt(uint32_t index, EventType type, const char *name, int64_t value, uint16_t extra)
{
    xodk_profile_state_block &state = xodk_profile_state;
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

void Write(EventType type, const char *name, int64_t value, uint16_t extra)
{
    WriteAt(xodk_profile_state.written.fetch_add(1, std::memory_order_relaxed), type, name, value, extra);
}

void WriteLog(const char *text, size_t length)
{
    if (!recording.load(std::memory_order_relaxed) || text == nullptr)
        return;
    xodk_profile_state_block &state = xodk_profile_state;
    char *ring = logRing;
    uint32_t size = state.logSize;
    if (ring == nullptr || size == 0)
        return;
    // One LOG event per line, its newline (and a CR before it) left out; a piece with no line end is an entry of its own.
    size_t start = 0;
    while (start < length) {
        size_t end = start;
        while (end < length && text[end] != '\n')
            end++;
        size_t lineEnd = end;
        if (end < length)
            end++;
        if (lineEnd > start && text[lineEnd - 1] == '\r')
            lineEnd--;
        size_t lineLength = lineEnd - start;
        if (lineLength > size)
            lineLength = size;
        if (lineLength > 0) {
            uint32_t position = state.logWritten.fetch_add(static_cast<uint32_t>(lineLength), std::memory_order_relaxed);
            for (size_t index = 0; index < lineLength; index++)
                ring[(position + index) & (size - 1)] = text[start + index];
            uint64_t value = static_cast<uint64_t>(position) | (static_cast<uint64_t>(lineLength) << 32);
            Write(EventType::LOG, nullptr, static_cast<int64_t>(value));
        }
        start = end;
    }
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
    {
        std::lock_guard<std::mutex> locked(fileNamesLock);
        if (fileNames == nullptr)
            fileNames = new (std::nothrow) FileNames{};
        else
            fileNames->pathCount = 0;
    }
    if (state.cyclesPerSecond == 0)
        state.cyclesPerSecond = MeasureCyclesPerSecond();
    state.threadNames = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&::xodk_profile_threads));
    state.threadNameSlots = static_cast<uint32_t>(std::size(::xodk_profile_threads.entries));
    state.written.store(0);
    state.frames = 0;
    bool draws = settings.draws || settings.captureFrame || settings.pictures;
    state.options = (draws ? OPTION_DRAWS : 0) | (settings.captureFrame ? OPTION_CAPTURE_FRAME : 0) | (settings.pictures ? OPTION_PICTURES : 0);
    // The pictures' memory: what was asked for, at most a third of what is free.
    delete[] pictureMemory;
    pictureMemory = nullptr;
    state.pictures = state.pictureBytes = state.pictureCount = state.pictureUsed = 0;
    if (settings.pictures) {
        size_t bytes = std::min(settings.pictureBytes, runtime::memory::GetAvailableMemoryBytes() / 3) & ~static_cast<size_t>(31);
        pictureMemory = new (std::nothrow) uint8_t[bytes];
        if (pictureMemory != nullptr) {
            state.pictures = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(pictureMemory));
            state.pictureBytes = static_cast<uint32_t>(bytes);
        }
    }
    picturesAsked.store(settings.pictures && pictureMemory != nullptr);
    // The stacks' ring: a power of two slots in what was asked for.
    delete[] stackSlots;
    stackSlots = nullptr;
    state.stacks = state.stackSlots = 0;
    state.stackWritten.store(0);
    uint32_t slots = 1;
    while (static_cast<size_t>(slots) * 2 * sizeof(StackSlot) <= settings.stackBytes)
        slots *= 2;
    if (settings.stackBytes >= sizeof(StackSlot)) {
        stackSlots = new (std::nothrow) StackSlot[slots];
        if (stackSlots != nullptr) {
            std::memset(static_cast<void *>(stackSlots), 0, slots * sizeof(StackSlot));
            state.stacks = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(stackSlots));
            state.stackSlots = slots;
        }
    }
    // The debug output's text ring.
    delete[] logRing;
    logRing = nullptr;
    state.logRing = state.logSize = 0;
    state.logWritten.store(0);
    logRing = new (std::nothrow) char[LOG_RING_BYTES];
    if (logRing != nullptr) {
        state.logRing = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(logRing));
        state.logSize = static_cast<uint32_t>(LOG_RING_BYTES);
    }
    FreeAllocationRecords();
    MakeAllocationRecords(settings);
    state.recording = 1;
    detail::recordingDraws.store(draws);
    frameCaptureAsked.store(settings.captureFrame);
    gpuDraws.store(0);
    state.options |= allocationSlots != nullptr ? OPTION_ALLOCATIONS : 0;
    detail::recording.store(true);
    detail::recordingAllocations.store(allocationSlots != nullptr);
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
    detail::recordingDraws.store(false);
    detail::capturingFrame.store(false);
    detail::capturingPictures.store(false);
    frameCaptureAsked.store(false);
    picturesAsked.store(false);
    detail::recording.store(false);
    detail::drawCallSite = 0;
    // The allocation records go back (the PC reads them before it asks for the stop); the stacks stay until the next Start
    // (the ring's events name them, and the PC may read after a title stops on its own).
    FreeAllocationRecords();
    xodk_profile_state.recording = 0;
    // The pictures' memory goes back (the PC reads the pictures before it asks for the stop).
    xodk_profile_state.pictures = xodk_profile_state.pictureBytes = 0;
    delete[] pictureMemory;
    pictureMemory = nullptr;
    // The debug output's text ring stays until the next Start, like the stacks' ring: its events remain readable.
}

bool IsRecording()
{
    return detail::recording.load();
}

void NameThread(const char *name)
{
    if (name == nullptr)
        return;
    uint32_t thread = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(KeGetCurrentThread()));
    constexpr size_t NAME_BYTES = sizeof(::xodk_profile_threads.entries[0].name) - 1;
    size_t length = std::strlen(name);
    if (length > NAME_BYTES) {
        // Cut a long name before a character whose bytes go past the limit, not in the middle of a UTF-8 sequence.
        length = NAME_BYTES;
        while (length > 0 && (static_cast<unsigned char>(name[length]) & 0xC0) == 0x80)
            length--;
    }
    std::lock_guard<std::mutex> locked(threadNamesLock);
    xodk_profile_thread_names &table = ::xodk_profile_threads;
    size_t slot = 0;
    while (slot < table.count && table.entries[slot].thread != thread)
        slot++;
    bool added = slot == table.count;
    if (added && table.count == std::size(table.entries))
        return;
    std::memset(table.entries[slot].name, 0, sizeof(table.entries[slot].name));
    std::memcpy(table.entries[slot].name, name, length);
    table.entries[slot].thread = thread;
    if (added)
        table.count++;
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
            settings.draws = (state.requestedOptions & OPTION_DRAWS) != 0;
            settings.captureFrame = (state.requestedOptions & OPTION_CAPTURE_FRAME) != 0;
            settings.pictures = (state.requestedOptions & OPTION_PICTURES) != 0;
            settings.allocations = (state.requestedOptions & OPTION_ALLOCATIONS) != 0;
            static_cast<void>(Start(settings));
        } else if (request == REQUEST_STOP) {
            Stop();
        } else if (request == REQUEST_SNAPSHOT) {
            Snapshot();
        }
    }
    if (!detail::recording.load(std::memory_order_relaxed))
        return;
    // A captured frame ends here; one asked for is the next.
    detail::capturingFrame.store(frameCaptureAsked.exchange(false));
    // The pictures' frame: the first one that is not the timed one.
    bool pictures = !detail::capturingFrame.load() && picturesAsked.exchange(false);
    detail::capturingPictures.store(pictures);
    state.frames++;
    detail::Write(EventType::FRAME, nullptr, state.frames);
    detail::Write(EventType::COUNT, "free memory", static_cast<int64_t>(runtime::memory::GetAvailableMemoryBytes()));
    // The C library's heap: what the title and the SDK allocated from it (new, malloc). Once every 60 frames: mallinfo
    // walks the heap, 0.27 ms a frame in a title with a large one on a 1.4.
    if (state.frames % HEAP_COUNT_FRAMES == 1)
        detail::Write(EventType::COUNT, "heap used", static_cast<int64_t>(mallinfo().uordblks));
}

const char *KeepPath(const char *path)
{
    if (!detail::recording.load(std::memory_order_relaxed) || path == nullptr)
        return nullptr;
    std::lock_guard<std::mutex> locked(fileNamesLock);
    if (fileNames == nullptr)
        return OTHER_PATHS;
    // The end of a long path says the most: its file's name.
    size_t length = std::strlen(path);
    const char *kept = length < PATH_BYTES ? path : path + length - (PATH_BYTES - 1);
    for (size_t index = 0; index < fileNames->pathCount; index++) {
        if (std::strcmp(fileNames->paths[index], kept) == 0)
            return fileNames->paths[index];
    }
    if (fileNames->pathCount == PATHS)
        return OTHER_PATHS;
    char *slot = fileNames->paths[fileNames->pathCount++];
    std::strncpy(slot, kept, PATH_BYTES - 1);
    slot[PATH_BYTES - 1] = '\0';
    return slot;
}

const char *KeepName(std::string_view text)
{
    // A name over the limit loses its tail, cut before a UTF-8 character's bytes, not inside it.
    size_t length = text.size();
    if (length > RUNTIME_NAME_BYTES - 1) {
        length = RUNTIME_NAME_BYTES - 1;
        while (length > 0 && (static_cast<unsigned char>(text[length]) & 0xC0) == 0x80)
            length--;
    }
    char kept[RUNTIME_NAME_BYTES];
    if (length > 0)
        std::memcpy(kept, text.data(), length);
    kept[length] = '\0';
    std::lock_guard<std::mutex> locked(runtimeNamesLock);
    if (runtimeNames == nullptr) {
        runtimeNames = new (std::nothrow) RuntimeNames{};
        if (runtimeNames == nullptr)
            return OTHER_NAMES;
    }
    for (size_t index = 0; index < runtimeNames->count; index++) {
        if (std::strcmp(runtimeNames->names[index], kept) == 0)
            return runtimeNames->names[index];
    }
    if (runtimeNames->count == RUNTIME_NAMES)
        return OTHER_NAMES;
    char *slot = runtimeNames->names[runtimeNames->count++];
    std::memcpy(slot, kept, length + 1);
    return slot;
}

void RememberFile(void *handle, const char *keptPath)
{
    if (keptPath == nullptr || handle == nullptr)
        return;
    std::lock_guard<std::mutex> locked(fileNamesLock);
    if (fileNames == nullptr)
        return;
    // The handle's own place if it has one (a handle number used again), else the first free one; a full table drops it.
    size_t free = HANDLES;
    for (size_t index = 0; index < HANDLES; index++) {
        if (fileNames->handles[index] == handle) {
            fileNames->handlePaths[index] = keptPath;
            return;
        }
        if (fileNames->handles[index] == nullptr && free == HANDLES)
            free = index;
    }
    if (free < HANDLES) {
        fileNames->handles[free] = handle;
        fileNames->handlePaths[free] = keptPath;
    }
}

void ForgetFile(void *handle)
{
    if (!detail::recording.load(std::memory_order_relaxed))
        return;
    std::lock_guard<std::mutex> locked(fileNamesLock);
    if (fileNames == nullptr)
        return;
    for (size_t index = 0; index < HANDLES; index++) {
        if (fileNames->handles[index] == handle)
            fileNames->handles[index] = nullptr;
    }
}

const char *PathOf(void *handle)
{
    std::lock_guard<std::mutex> locked(fileNamesLock);
    if (fileNames != nullptr) {
        for (size_t index = 0; index < HANDLES; index++) {
            if (fileNames->handles[index] == handle)
                return fileNames->handlePaths[index];
        }
    }
    return EARLIER_FILE;
}

uint16_t *NextPicture(uint32_t width, uint32_t height, uint32_t *offset)
{
    xodk_profile_state_block &state = xodk_profile_state;
    if (!detail::capturingPictures.load(std::memory_order_relaxed) || pictureMemory == nullptr || width == 0 || height == 0 || width > 0xFFFF
        || height > 0xFFFF)
        return nullptr;
    // A picture: its width and height (u16 each), then its pixels, after the pictures before it.
    size_t bytes = 4 + static_cast<size_t>(width) * height * 2;
    if (state.pictureUsed + bytes > state.pictureBytes)
        return nullptr;
    *offset = state.pictureUsed;
    auto *header = reinterpret_cast<uint16_t *>(pictureMemory + state.pictureUsed);
    header[0] = static_cast<uint16_t>(width);
    header[1] = static_cast<uint16_t>(height);
    state.pictureUsed += static_cast<uint32_t>(bytes);
    state.pictureCount++;
    return header + 2;
}

void RecordDrawPicture(uint32_t drawEvent, uint32_t offset, bool upsideDown)
{
    if (!detail::recording.load(std::memory_order_relaxed))
        return;
    // The name field holds the draw's sequence number, its index + 1 (EventType::DRAW_PICTURE).
    detail::Write(EventType::DRAW_PICTURE, reinterpret_cast<const char *>(static_cast<uintptr_t>(drawEvent + 1)),
                  static_cast<int64_t>(offset | (static_cast<uint64_t>(upsideDown ? 1 : 0) << 32)));
}

void Snapshot()
{
    snapshotNumber.fetch_add(1, std::memory_order_relaxed);
}

uint32_t GetSnapshotNumber()
{
    return snapshotNumber.load(std::memory_order_relaxed);
}

void BeginSnapshot(const char *owner, uint32_t resources)
{
    if (detail::recording.load(std::memory_order_relaxed))
        detail::Write(EventType::SNAPSHOT, owner, resources);
}

void RecordResource(const Resource &resource)
{
    if (!detail::recording.load(std::memory_order_relaxed))
        return;
    // Both places claimed at once, so that the resource's events stay together whatever other threads write.
    uint32_t index = xodk_profile_state.written.fetch_add(2, std::memory_order_relaxed);
    uint64_t sized = resource.bytes | (static_cast<uint64_t>(resource.name) << 32);
    uint64_t shape = resource.width | (static_cast<uint64_t>(resource.height) << 16) | (static_cast<uint64_t>(resource.depth) << 32) |
                     (static_cast<uint64_t>(resource.format) << 48);
    detail::WriteAt(index, EventType::RESOURCE, resource.kind, static_cast<int64_t>(sized), resource.levels);
    // The name field holds the site's address, not a name (EventType::RESOURCE_SHAPE).
    detail::WriteAt(index + 1, EventType::RESOURCE_SHAPE, reinterpret_cast<const char *>(static_cast<uintptr_t>(resource.site)),
                    static_cast<int64_t>(shape), resource.faces);
}

uint32_t RecordDraw(const DrawRecord &record)
{
    if (!detail::recordingDraws.load(std::memory_order_relaxed))
        return NO_EVENT;
    // Four places claimed at once, so that the draw's events stay together whatever other threads write.
    uint32_t index = xodk_profile_state.written.fetch_add(4, std::memory_order_relaxed);
    auto field = [](uint32_t cycles) {
        return static_cast<uint64_t>(std::min<uint32_t>(cycles, 0xFFFF));
    };
    uint64_t draw = record.cycles | (static_cast<uint64_t>(record.elements) << 32);
    // The name field holds the call site's address, not a name (EventType::DRAW).
    detail::WriteAt(index, EventType::DRAW, reinterpret_cast<const char *>(static_cast<uintptr_t>(record.callSite)), static_cast<int64_t>(draw), 0);
    uint64_t parts = field(record.stateCycles) | (field(record.programCycles) << 16) | (field(record.stageCycles) << 32)
                     | (field(record.combinerCycles) << 48);
    auto arrays = static_cast<uint16_t>(std::min<uint32_t>(record.arrayCycles / 16, 0xFFFF));
    detail::WriteAt(index + 1, EventType::DRAW_PARTS, nullptr, static_cast<int64_t>(parts), arrays);
    auto copied = static_cast<uint16_t>(std::min<uint32_t>((record.stagedBytes + 63) / 64, 0xFFFF));
    detail::WriteAt(index + 2, EventType::DRAW_STATE, nullptr, record.groups, copied);
    uint64_t setup = field(record.checkCycles) | (field(record.claimCycles) << 16) | (field(record.setupCycles) << 32)
                     | (field(record.blockCycles) << 48);
    detail::WriteAt(index + 3, EventType::DRAW_SETUP, nullptr, static_cast<int64_t>(setup), 0);
    return index;
}

void RecordDrawGpu(uint32_t drawEvent, uint32_t nanoseconds, uint32_t pixels)
{
    if (!detail::recording.load(std::memory_order_relaxed))
        return;
    gpuDraws.fetch_add(1, std::memory_order_relaxed);
    // The name field holds the draw's sequence number, its index + 1 (EventType::DRAW_GPU).
    detail::Write(EventType::DRAW_GPU, reinterpret_cast<const char *>(static_cast<uintptr_t>(drawEvent + 1)),
                  static_cast<int64_t>(nanoseconds | (static_cast<uint64_t>(pixels) << 32)));
}

Statistics GetStatistics()
{
    const xodk_profile_state_block &state = xodk_profile_state;
    uint64_t written = state.written.load();
    uint64_t overwritten = written > state.capacity ? written - state.capacity : 0;
    return Statistics{written, overwritten, state.frames, gpuDraws.load(std::memory_order_relaxed), state.allocationsMade, outstandingAllocations};
}

uint32_t RecordStack()
{
    xodk_profile_state_block &state = xodk_profile_state;
    StackSlot *slots = stackSlots;
    if (!detail::recording.load(std::memory_order_relaxed) || slots == nullptr)
        return 0;
    uint32_t number = state.stackWritten.fetch_add(1, std::memory_order_relaxed) + 1;
    StackSlot &slot = slots[(number - 1) & (state.stackSlots - 1)];
    slot.number = 0;
    CopyStack(slot.copy);
    slot.number = number;
    return number;
}

void RecordAllocation(const void *memory, size_t bytes)
{
    xodk_profile_state_block &state = xodk_profile_state;
    LockAllocations();
    if (allocationSlots == nullptr || !detail::recordingAllocations.load(std::memory_order_relaxed)) {
        UnlockAllocations();
        return;
    }
    state.allocationsMade++;
    state.allocationBytesMade += static_cast<uint32_t>(bytes);
    if (freeAllocationSlots == 0) {
        state.allocationsUntracked++;
        UnlockAllocations();
        return;
    }
    AllocationSlot &slot = allocationSlots[freeAllocationSlots - 1];
    uint32_t index = freeAllocationSlots;
    freeAllocationSlots = slot.next;
    auto address = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(memory));
    slot.address = address;
    slot.bytes = static_cast<uint32_t>(bytes);
    slot.frame = state.frames;
    CopyStack(slot.copy);
    uint32_t &bucket = allocationBuckets[BucketOf(address)];
    slot.next = bucket;
    bucket = index;
    outstandingAllocations++;
    UnlockAllocations();
}

void RecordFree(const void *memory)
{
    LockAllocations();
    if (allocationSlots == nullptr) {
        UnlockAllocations();
        return;
    }
    auto address = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(memory));
    // Its record, if it was allocated while recording: taken off its bucket's chain and put on the unused one.
    uint32_t *link = &allocationBuckets[BucketOf(address)];
    while (*link != 0) {
        AllocationSlot &slot = allocationSlots[*link - 1];
        if (slot.address == address) {
            uint32_t index = *link;
            *link = slot.next;
            slot.address = 0;
            slot.next = freeAllocationSlots;
            freeAllocationSlots = index;
            outstandingAllocations--;
            break;
        }
        link = &slot.next;
    }
    UnlockAllocations();
}

}  // namespace xodk::profile
