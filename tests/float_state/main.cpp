// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Checks that float results stay right while threads, the GPU and the APU run: the main thread draws OpenGL frames
// and two more threads run float work whose results are known to the bit (float_work.hpp: SSE and x87), first alone,
// then while an APU stream plays whose buffer callback (run in the APU's DPC) does float work of its own and leaves
// every XMM register, the x87 stack and both control words changed. A DPC runs on whichever thread it interrupts, so a
// callback whose float state is not saved around it changes that thread's results. It also checks the float state
// each thread and the callback start with. Each check prints "float_state: PASS ..." or "float_state: FAIL ..." to
// the debug output, then "float_state: done"; the title then keeps drawing frames with the verdict at the top. It runs
// in xemu with a serial OXOS kernel (OXOS's SERIAL=1 build), offscreen:
//
//     python3 -I tests/network_sockets/run_in_xemu.py SERIAL_BIOS.bin build/tests/float_state/Float_state_test.iso \
//         --network none --done "float_state: done"

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <thread>
#include <xodk.hpp>

#include "float_work.hpp"
#include "test_status.hpp"

namespace status = tests::status;
namespace apu = xodk::audio::apu;
using namespace tests::float_work;

namespace {

constexpr int WORKER_COUNT = 2;
constexpr int PHASE_SECONDS = 10;

// The x87 control word's precision, rounding and exception mask fields, and their values for rounding to nearest
// with 53-bit precision and every exception masked; MXCSR's control bits (its low six bits are the exceptions raised
// so far) and their default: every exception masked, rounding to nearest.
constexpr uint16_t X87_CONTROL_FIELDS = 0x0F3F;
constexpr uint16_t X87_CONTROL_EXPECTED = 0x023F;
constexpr uint32_t MXCSR_CONTROL_FIELDS = 0xFFC0;
constexpr uint32_t MXCSR_DEFAULT = 0x1F80;

int failures = 0;

void Report(bool passed, const char *format, ...) __attribute__((format(printf, 2, 3)));

void Report(bool passed, const char *format, ...)
{
    char line[200];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(line, sizeof(line), format, arguments);
    va_end(arguments);
    if (!passed)
        failures++;
    status::Report(passed ? status::Verdict::PASS : status::Verdict::FAIL, "float_state: %s %s\n", passed ? "PASS" : "FAIL", line);
}

uint16_t ReadX87ControlWord()
{
    uint16_t word;
    __asm__ volatile("fnstcw %0" : "=m"(word));
    return word;
}

uint32_t ReadMxcsr()
{
    uint32_t value;
    __asm__ volatile("stmxcsr %0" : "=m"(value));
    return value;
}

bool IsDefaultFloatState(uint16_t x87ControlWord, uint32_t mxcsr)
{
    return (x87ControlWord & X87_CONTROL_FIELDS) == X87_CONTROL_EXPECTED && (mxcsr & MXCSR_CONTROL_FIELDS) == MXCSR_DEFAULT;
}

// --- The checked work

// The seeds, read at run time so the compiler cannot work the results out itself.
volatile float floatSeed = FLOAT_SEED;
volatile double doubleSeed = DOUBLE_SEED;

// One thread's count of runs and wrong results in the current phase, and the bits of its last wrong ones.
struct Tally {
    std::atomic<uint32_t> runs{0};
    std::atomic<uint32_t> wrongFloats{0};
    std::atomic<uint32_t> wrongDoubles{0};
    std::atomic<uint32_t> lastWrongFloatBits{0};
    std::atomic<uint64_t> lastWrongDoubleBits{0};
};

// Runs both chains once and counts the results in tally.
void RunAndCheck(Tally &tally)
{
    uint32_t floatBits = BitsOf(FloatWork(floatSeed));
    uint64_t doubleBits = BitsOf(DoubleWork(doubleSeed));
    if (floatBits != EXPECTED_FLOAT_BITS) {
        tally.wrongFloats++;
        tally.lastWrongFloatBits = floatBits;
    }
    if (doubleBits != EXPECTED_DOUBLE_BITS) {
        tally.wrongDoubles++;
        tally.lastWrongDoubleBits = doubleBits;
    }
    tally.runs++;
}

void ReportTally(const char *phase, const char *thread, const Tally &tally)
{
    uint32_t runs = tally.runs.load();
    uint32_t wrongFloats = tally.wrongFloats.load();
    uint32_t wrongDoubles = tally.wrongDoubles.load();
    Report(runs > 0 && wrongFloats == 0 && wrongDoubles == 0,
           "%s: %s: %lu runs, %lu wrong floats (last 0x%08lx), %lu wrong doubles (last 0x%016llx)", phase, thread,
           static_cast<unsigned long>(runs), static_cast<unsigned long>(wrongFloats), static_cast<unsigned long>(tally.lastWrongFloatBits.load()),
           static_cast<unsigned long>(wrongDoubles), static_cast<unsigned long long>(tally.lastWrongDoubleBits.load()));
}

// --- The worker threads

// Each worker's tally, the float state it started with, and whether the workers go on.
std::array<Tally, WORKER_COUNT> workerTallies;
std::array<uint16_t, WORKER_COUNT> workerStartX87ControlWords;
std::array<uint32_t, WORKER_COUNT> workerStartMxcsrs;
std::atomic<bool> workersRun{true};

void RunWorker(int index)
{
    workerStartX87ControlWords[static_cast<size_t>(index)] = ReadX87ControlWord();
    workerStartMxcsrs[static_cast<size_t>(index)] = ReadMxcsr();
    while (workersRun.load())
        RunAndCheck(workerTallies[static_cast<size_t>(index)]);
}

void ResetTallies(Tally &mainTally)
{
    for (Tally &tally : workerTallies) {
        tally.runs = 0;
        tally.wrongFloats = 0;
        tally.wrongDoubles = 0;
    }
    mainTally.runs = 0;
    mainTally.wrongFloats = 0;
    mainTally.wrongDoubles = 0;
}

// --- The APU stream

// 256 frames of 16-bit stereo at 48 kHz a buffer: about 190 callbacks a second.
constexpr uint32_t BUFFER_BYTES = 256 * 2 * 2;

// The stream's voice and buffers (the callback queues each again once it has played), and what the callback counts.
struct Stream {
    apu::Voice voice{};
    std::array<apu::Buffer, 2> buffers{};
    std::array<void *, 2> memory{};
    uint32_t nextBuffer = 0;
    float gain = 0.0f;
    double position = 0.0;
    std::atomic<uint64_t> lastTicks{0};
    std::atomic<uint32_t> callbacks{0};
    std::atomic<uint32_t> callbacksInOtherState{0};
    std::atomic<uint32_t> lastOtherX87ControlWord{0};
    std::atomic<uint32_t> lastOtherMxcsr{0};
};

Stream stream;

// Leaves NaN in every XMM register, the x87 stack empty with 24-bit precision and MXCSR rounding toward zero: what code
// that uses the registers freely, or changes the rounding for itself, may leave behind.
void LeaveFloatStateChanged()
{
    static const float notANumber = std::numeric_limits<float>::quiet_NaN();
    static const uint16_t singlePrecision = 0x007F;
    static const uint32_t roundTowardZero = 0x7F80;
    __asm__ volatile("movss %0, %%xmm0\n\t"
                     "shufps $0, %%xmm0, %%xmm0\n\t"
                     "movaps %%xmm0, %%xmm1\n\t"
                     "movaps %%xmm0, %%xmm2\n\t"
                     "movaps %%xmm0, %%xmm3\n\t"
                     "movaps %%xmm0, %%xmm4\n\t"
                     "movaps %%xmm0, %%xmm5\n\t"
                     "movaps %%xmm0, %%xmm6\n\t"
                     "movaps %%xmm0, %%xmm7\n\t"
                     "fninit\n\t"
                     "fldcw %1\n\t"
                     "ldmxcsr %2"
                     :
                     : "m"(notANumber), "m"(singlePrecision), "m"(roundTowardZero)
                     : "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7", "memory");
}

// Runs in the APU's DPC when a buffer has played: checks the float state it starts in, does float work as a title's
// callback does (a gain in float, a position in double, a 64-bit atomic, which clang moves through an XMM register on
// the Pentium III), changes the float state and queues the buffer again.
void OnBufferPlayed(apu::Voice *, void *)
{
    uint16_t x87ControlWord = ReadX87ControlWord();
    uint32_t mxcsr = ReadMxcsr();
    if (!IsDefaultFloatState(x87ControlWord, mxcsr)) {
        stream.callbacksInOtherState++;
        stream.lastOtherX87ControlWord = x87ControlWord;
        stream.lastOtherMxcsr = mxcsr;
    }
    stream.gain = stream.gain * 0.99f + 0.01f;
    stream.position = stream.position + 256.0 / 48000.0;
    stream.lastTicks = SDL_GetTicksNS();
    stream.callbacks++;
    LeaveFloatStateChanged();
    static_cast<void>(apu::QueueBuffer(stream.voice, stream.buffers[stream.nextBuffer]));
    stream.nextBuffer ^= 1;
}

bool StartStream()
{
    apu::Result started = apu::Initialize();
    if (started != apu::Result::SUCCESS) {
        Report(false, "apu::Initialize: %s", apu::DescribeResult(started));
        return false;
    }
    apu::Format format{48000, 2, 2, apu::Codec::PCM, apu::VoiceType::STREAM_2D};
    if (apu::CreateVoice(stream.voice, format) != apu::Result::SUCCESS) {
        Report(false, "apu::CreateVoice");
        return false;
    }
    for (size_t index = 0; index < stream.buffers.size(); index++) {
        // Silence: the APU reads the buffers from contiguous memory.
        stream.memory[index] = xodk::runtime::memory::AllocateContiguous(BUFFER_BYTES);
        if (stream.memory[index] == nullptr) {
            Report(false, "no contiguous memory for the stream");
            return false;
        }
        memset(stream.memory[index], 0, BUFFER_BYTES);
        stream.buffers[index] = apu::Buffer{stream.memory[index], BUFFER_BYTES};
        if (apu::QueueBuffer(stream.voice, stream.buffers[index]) != apu::Result::SUCCESS) {
            Report(false, "apu::QueueBuffer");
            return false;
        }
    }
    apu::SetBufferCallback(stream.voice, OnBufferPlayed, nullptr);
    if (apu::StartVoice(stream.voice) != apu::Result::SUCCESS) {
        Report(false, "apu::StartVoice");
        return false;
    }
    return true;
}

void StopStream()
{
    apu::DestroyVoice(stream.voice);
    for (void *memory : stream.memory)
        xodk::runtime::memory::FreeContiguous(memory);
    apu::Shutdown();
}

// --- The phases

void DrainEvents()
{
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        // Nothing to handle: the test only keeps SDL's queue empty.
    }
}

// Draws frames for seconds seconds, each after one checked run on the main thread.
void DrawFrames(SDL_Window *window, Tally &mainTally, int seconds)
{
    auto end = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    for (int frame = 0; std::chrono::steady_clock::now() < end; frame++) {
        DrainEvents();
        RunAndCheck(mainTally);
        float shade = static_cast<float>(frame % 60) / 60.0f;
        glClearColor(shade, 0.2f, 1.0f - shade, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        SDL_GL_SwapWindow(window);
    }
}

void ReportPhase(const char *phase, const Tally &mainTally)
{
    ReportTally(phase, "main thread", mainTally);
    for (size_t index = 0; index < workerTallies.size(); index++) {
        char name[32];
        snprintf(name, sizeof(name), "worker %u", static_cast<unsigned>(index + 1));
        ReportTally(phase, name, workerTallies[index]);
    }
}

}  // namespace

int main()
{
    // The reference run, before anything else runs: the main thread's own state and results.
    uint16_t mainX87ControlWord = ReadX87ControlWord();
    uint32_t mainMxcsr = ReadMxcsr();
    uint32_t floatBits = BitsOf(FloatWork(floatSeed));
    uint64_t doubleBits = BitsOf(DoubleWork(doubleSeed));

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::printf("float_state: FAIL SDL_Init %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window *window = SDL_CreateWindow("float_state", 640, 480, SDL_WINDOW_OPENGL);
    SDL_GLContext context = window != nullptr ? SDL_GL_CreateContext(window) : nullptr;
    status::Start("float_state", 4, status::Display::OVER_GPU);

    status::Begin("reference");
    Report(IsDefaultFloatState(mainX87ControlWord, mainMxcsr), "main thread starts with x87 control 0x%04x, MXCSR 0x%08lx", mainX87ControlWord,
           static_cast<unsigned long>(mainMxcsr));
    Report(floatBits == EXPECTED_FLOAT_BITS, "float chain alone: 0x%08lx (expected 0x%08lx)", static_cast<unsigned long>(floatBits),
           static_cast<unsigned long>(EXPECTED_FLOAT_BITS));
    Report(doubleBits == EXPECTED_DOUBLE_BITS, "double chain alone: 0x%016llx (expected 0x%016llx)", static_cast<unsigned long long>(doubleBits),
           static_cast<unsigned long long>(EXPECTED_DOUBLE_BITS));
    if (context == nullptr) {
        Report(false, "SDL_GL_CreateContext: %s", SDL_GetError());
        status::Finish();
        return 1;
    }

    status::Begin("threads and frames");
    Tally mainTally;
    std::array<std::thread, WORKER_COUNT> workers;
    for (int index = 0; index < WORKER_COUNT; index++)
        workers[static_cast<size_t>(index)] = std::thread(RunWorker, index);
    DrawFrames(window, mainTally, PHASE_SECONDS);
    for (int index = 0; index < WORKER_COUNT; index++) {
        uint16_t x87ControlWord = workerStartX87ControlWords[static_cast<size_t>(index)];
        uint32_t mxcsr = workerStartMxcsrs[static_cast<size_t>(index)];
        Report(IsDefaultFloatState(x87ControlWord, mxcsr), "worker %d starts with x87 control 0x%04x, MXCSR 0x%08lx", index + 1, x87ControlWord,
               static_cast<unsigned long>(mxcsr));
    }
    ReportPhase("threads and frames", mainTally);

    status::Begin("threads, frames and an APU stream");
    ResetTallies(mainTally);
    if (StartStream()) {
        DrawFrames(window, mainTally, PHASE_SECONDS);
        uint32_t callbacks = stream.callbacks.load();
        uint32_t inOtherState = stream.callbacksInOtherState.load();
        Report(callbacks > 0, "the stream's callback ran %lu times", static_cast<unsigned long>(callbacks));
        Report(inOtherState == 0, "the callback started in the default float state %lu of %lu times (last other: x87 control 0x%04lx, MXCSR 0x%08lx)",
               static_cast<unsigned long>(callbacks - inOtherState), static_cast<unsigned long>(callbacks),
               static_cast<unsigned long>(stream.lastOtherX87ControlWord.load()), static_cast<unsigned long>(stream.lastOtherMxcsr.load()));
        ReportPhase("with the APU stream", mainTally);
        StopStream();
    }

    status::Begin("main thread after the stream");
    Report(IsDefaultFloatState(ReadX87ControlWord(), ReadMxcsr()), "main thread ends with x87 control 0x%04x, MXCSR 0x%08lx", ReadX87ControlWord(),
           static_cast<unsigned long>(ReadMxcsr()));
    workersRun = false;
    for (std::thread &worker : workers)
        worker.join();
    std::printf("float_state: done, %d failures\n", failures);
    status::Finish();

    for (;;) {
        DrainEvents();
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        status::DrawOverFrame();
        SDL_GL_SwapWindow(window);
    }
}
