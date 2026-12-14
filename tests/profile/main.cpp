// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The profiler's recorder (<xodk/profile/profile.hpp>): starting and stopping, spans, marks and counters from two
// threads, the SDK's frame and swap events, what a probe costs with recording on and off. Each check prints
// "profile: PASS ..." or "profile: FAIL ...", then "profile: done, N passed, M failed". Afterwards the title keeps
// drawing frames with a span, a counter and a mark a second in each, recording off, for `xodk profile capture` to
// start and read (tests/profile/run_capture.py does it in xemu); "profile: ready" says it is drawing.

#include <GL/gl.h>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <xodk.hpp>

#include "test_status.hpp"

namespace status = tests::status;
namespace profile = xodk::profile;
using namespace xodk::graphics;
using Clock = std::chrono::steady_clock;

namespace {

int passed = 0;
int failed = 0;

void Report(bool ok, const char *check, const char *detail = "")
{
    if (ok)
        passed++;
    else
        failed++;
    status::Report(ok ? status::Verdict::PASS : status::Verdict::FAIL, "profile: %s %s (%s)\n", ok ? "PASS" : "FAIL", check, detail);
}

// Keeps the processor busy for a while, standing in for a title's work.
void Work(std::chrono::microseconds duration)
{
    Clock::time_point start = Clock::now();
    while (Clock::now() - start < duration) {
        // Busy.
    }
}

// One frame: a span of work, a counter, the clear and the swap (the SDK adds the frame and the swap's wait).
void Frame(gl::FrameStatistics *statistics, int frame)
{
    gl::BeginFrame(statistics);
    {
        XODK_PROFILE_SCOPE("simulate");
        Work(std::chrono::microseconds(2000));
    }
    profile::Count("frame number", frame);
    if (frame % 60 == 30)
        profile::Mark("a second", frame);
    gl::BeginPass(statistics, "clear");
    glClearColor(0.1f, 0.2f, 0.3f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    gl::EndPass(statistics);
    gl::EndFrame(statistics);
    gl::SwapBuffers();
}

// The cycles a pair of probes costs, recording or not.
double CyclesPerScopePair()
{
    constexpr int PAIRS = 10000;
    uint64_t start = __builtin_ia32_rdtsc();
    for (int pair = 0; pair < PAIRS; pair++) {
        profile::BeginScope("probe cost");
        profile::EndScope("probe cost");
    }
    return static_cast<double>(__builtin_ia32_rdtsc() - start) / PAIRS;
}

}  // namespace

int main()
{
    if (!video::SetMode(640, 480, 32, video::DEFAULT_REFRESH_HZ))
        return 1;
    gl::Context *context = gl::CreateContext(gl::ContextAttributes{});
    if (context == nullptr || !gl::MakeCurrent(context))
        return 1;
    status::Start("profile", 3, status::Display::OVER_GPU);
    gl::FrameStatistics *statistics = gl::CreateFrameStatistics({.reportSeconds = 60.0f, .printToDebugOutput = false});

    status::Begin("starting");
    Report(!profile::IsRecording() && profile::GetStatistics().events == 0, "off until started");
    double offCycles = CyclesPerScopePair();
    profile::StartResult started = profile::Start();
    Report(started == profile::StartResult::SUCCESS && profile::IsRecording(), "Start", profile::DescribeStartResult(started));
    Report(profile::Start() == profile::StartResult::ALREADY_RECORDING, "Start again: already recording");

    status::Begin("recording");
    double onCycles = CyclesPerScopePair();
    uint64_t beforeFrames = profile::GetStatistics().events;
    std::atomic<bool> stop{false};
    std::atomic<int> steps{0};
    std::thread worker([&stop, &steps] {
        while (!stop.load()) {
            XODK_PROFILE_SCOPE("worker step");
            Work(std::chrono::microseconds(500));
            steps++;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    });
    constexpr int FRAMES = 60;
    for (int frame = 0; frame < FRAMES; frame++)
        Frame(statistics, frame);
    stop = true;
    worker.join();
    profile::Statistics recorded = profile::GetStatistics();
    char detail[160];
    std::snprintf(detail, sizeof(detail), "%llu frames, %llu events (%llu before the frames), %d worker steps",
                  static_cast<unsigned long long>(recorded.frames), static_cast<unsigned long long>(recorded.events),
                  static_cast<unsigned long long>(beforeFrames), steps.load());
    // Each frame: its span (2), counter, the swap's wait (2), the frame, free memory and GPU heap counters; each worker
    // step its span (2).
    uint64_t least = beforeFrames + FRAMES * 8ull + static_cast<uint64_t>(steps.load()) * 2;
    Report(recorded.frames == FRAMES && recorded.events >= least && recorded.overwritten == 0, "frames and events from two threads", detail);
    {
        // What each part of an event costs, for the recorder's tuning.
        constexpr int TIMES = 10000;
        std::atomic<uint32_t> counter{0};
        uint64_t sink = 0;
        uint64_t start = __builtin_ia32_rdtsc();
        for (int time = 0; time < TIMES; time++)
            sink += __builtin_ia32_rdtsc();
        uint64_t clockCycles = __builtin_ia32_rdtsc() - start;
        start = __builtin_ia32_rdtsc();
        for (int time = 0; time < TIMES; time++)
            sink += counter.fetch_add(1, std::memory_order_relaxed);
        uint64_t lockedCycles = __builtin_ia32_rdtsc() - start;
        status::Report(status::Verdict::INFO, "profile: parts of an event: the clock %.0f, the locked add %.0f cycles (%u)\n",
                       static_cast<double>(clockCycles) / TIMES, static_cast<double>(lockedCycles) / TIMES, static_cast<unsigned>(sink & 1));
    }
    std::snprintf(detail, sizeof(detail), "%.0f cycles a span recording, %.0f off", onCycles, offCycles);
    status::Report(status::Verdict::INFO, "profile: probe cost: %s\n", detail);
    Report(onCycles < 2000.0 && offCycles < onCycles, "a span costs a few cycles recording and less off", detail);

    status::Begin("stopping");
    profile::Stop();
    uint64_t stopped = profile::GetStatistics().events;
    CyclesPerScopePair();
    Frame(statistics, FRAMES);
    Report(!profile::IsRecording() && profile::GetStatistics().events == stopped, "nothing recorded after Stop");

    std::printf("profile: done, %d passed, %d failed\n", passed, failed);
    status::Finish();
    std::printf("profile: ready\n");
    for (int frame = FRAMES + 1;; frame++) {
        Frame(statistics, frame);
        status::DrawOverFrame();
    }
}
