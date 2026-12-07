// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// GPU timer queries (EXT_timer_query, ARB_timer_query) and the clocks under them: gpu::ReadReportTime, the time stamp the
// NV2A writes into each report once the draws before it are done, and gpu::GetGpuTime, its timer (PTIMER).
//
// Clocks: GetGpuTime against the CPU's steady clock over a sleep (it counts nanoseconds), and glGetInteger64v
// (GL_TIMESTAMP) against GetGpuTime.
//     gl_timer_query: RESULT gpu timer <ticks> over cpu <ns> (<ratio> per ns)
//
// Timing, at 640 x 480, for 1, 2, 4, 8 and 16 full-screen textured, blended layers, a few frames each: glFinish, then
// GetGpuTime and the CPU clock, a raw report (written past the GL), glQueryCounter, glBeginQuery(GL_TIME_ELAPSED), the
// layers, glEndQuery, glQueryCounter, another raw report, glFinish, GetGpuTime and the CPU clock again. One line per
// frame; the raw reports and the GPU timer readings show the time stamp's unit and whether it runs on PTIMER's clock:
//     gl_timer_query: RESULT layers <n>: elapsed <ns>, cpu <ns>, reports <stamp> -> <stamp> (<diff>),
//                     counters <ns> -> <ns> (<diff>), gpu timer <time> -> <time> (<diff>)
// The checks on the fastest frame of each count: elapsed grows with the layers, is at most the CPU's bracketed time
// (plus 0.2 ms) and at least half of it for 16 layers (the frame is the GPU's work), and the glQueryCounter difference
// holds the elapsed time. xemu writes a fixed time stamp into every report (gpu::XEMU_REPORT_TIME): there those checks
// are skipped and GL's results must be 0 instead.
//
// The API: the extension strings and entry points, the counter bits, GL_CURRENT_QUERY, errors for wrong targets and
// names, an occlusion query and a timer query active at once (the count stays right), GL_QUERY_RESULT_AVAILABLE never
// waiting, and deleting an active timer query.
//     gl_timer_query: PASS|FAIL|SKIP <check> (<detail>)
// then "gl_timer_query: done, P passed, F failed, S skipped", and the status stays up over a dark grey screen.

#include <GL/gl.h>
#include <GL/glext.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>
#include <xodk.hpp>

#include "test_status.hpp"

namespace status = tests::status;
using namespace xodk::graphics;
using Clock = std::chrono::steady_clock;

namespace {

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;
constexpr int TEXTURE_SIDE = 256;
// The layer counts timed, and the frames of each (the first is left out of the checks).
constexpr std::array<int, 5> LAYER_COUNTS = {1, 2, 4, 8, 16};
constexpr int FRAMES = 4;
// The report slots of the raw reports: far above the ones the GL's few queries take (it takes them from 0 upward).
constexpr uint32_t RAW_SLOT_BEFORE = 250;
constexpr uint32_t RAW_SLOT_AFTER = 251;
// How much the GPU's elapsed time may exceed the CPU's bracketed time, in nanoseconds.
constexpr uint64_t CPU_MARGIN_NANOSECONDS = 200000;

int passed = 0;
int failed = 0;
int skipped = 0;

// Counts and logs a check: "gl_timer_query: PASS|FAIL <check> (<detail>)".
void Report(bool ok, const char *check, const char *detail)
{
    if (ok)
        passed++;
    else
        failed++;
    status::Report(ok ? status::Verdict::PASS : status::Verdict::FAIL, "gl_timer_query: %s %s (%s)\n", ok ? "PASS" : "FAIL", check, detail);
}

void Skip(const char *check)
{
    skipped++;
    status::Report(status::Verdict::SKIP, "gl_timer_query: SKIP %s (xemu: time stamps are fake)\n", check);
}

void CheckError(const char *check, GLenum expected)
{
    GLenum error = glGetError();
    char detail[48];
    std::snprintf(detail, sizeof(detail), "0x%04X, expected 0x%04X", error, expected);
    Report(error == expected, check, detail);
}

uint64_t NanosecondsSince(Clock::time_point start)
{
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count());
}

// --- Drawing

GLuint texture = 0;

// A texture of noise, modulated with the layers' colour.
void MakeTexture()
{
    std::vector<uint32_t> texels(TEXTURE_SIDE * TEXTURE_SIDE);
    uint32_t seed = 4242;
    for (uint32_t &texel : texels) {
        seed = seed * 1664525u + 1013904223u;
        texel = (seed >> 8) | 0xFF404040u;
    }
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, TEXTURE_SIDE, TEXTURE_SIDE, 0, GL_BGRA, GL_UNSIGNED_BYTE, texels.data());
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
}

// count full-screen layers, textured and blended over each other.
void DrawLayers(int count)
{
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    for (int layer = 0; layer < count; layer++) {
        float shift = 0.07f * static_cast<float>(layer);
        glColor4ub(static_cast<GLubyte>(255 - layer * 10), 180, static_cast<GLubyte>(layer * 15), 160);
        glBegin(GL_QUADS);
        glTexCoord2f(shift, shift);
        glVertex2f(0.0f, 0.0f);
        glTexCoord2f(2.5f + shift, shift);
        glVertex2f(WIDTH, 0.0f);
        glTexCoord2f(2.5f + shift, 2.0f + shift);
        glVertex2f(WIDTH, HEIGHT);
        glTexCoord2f(shift, 2.0f + shift);
        glVertex2f(0.0f, HEIGHT);
        glEnd();
    }
    glDisable(GL_BLEND);
    glDisable(GL_TEXTURE_2D);
}

// An opaque untextured rectangle of width x height pixels at the bottom left.
void DrawRectangle(int width, int height)
{
    glColor4ub(40, 200, 90, 255);
    glBegin(GL_QUADS);
    glVertex2f(0.0f, 0.0f);
    glVertex2f(static_cast<float>(width), 0.0f);
    glVertex2f(static_cast<float>(width), static_cast<float>(height));
    glVertex2f(0.0f, static_cast<float>(height));
    glEnd();
}

// --- Raw reports

// Has the GPU write a report into slot once the draws before it are done (the report object set again makes xemu write
// it, as the GL does).
void WriteRawReport(uint32_t slot)
{
    gpu::ClearReport(slot);
    uint32_t report = (NV097_GET_REPORT_TYPE_ZPASS_PIXEL_CNT << 24) | gpu::ReportOffset(slot);
    gpu::PushBuffer push = gpu::Reserve(4);
    push.Method(NV097_GET_REPORT, report).Method(NV097_SET_CONTEXT_DMA_REPORT, gpu::REPORT_HANDLE);
    gpu::EndPush(push);
}

// The time stamp of slot once the GPU has written it (0 when it did not within a second).
uint64_t ReadRawReport(uint32_t slot)
{
    Clock::time_point start = Clock::now();
    while (!gpu::IsReportWritten(slot) && Clock::now() - start < std::chrono::seconds(1))
        std::this_thread::yield();
    return gpu::IsReportWritten(slot) ? gpu::ReadReportTime(slot) : 0;
}

// --- Clocks

// Whether the GPU's reports carry xemu's fixed time stamp.
bool fakeStamps = false;

void CheckClocks()
{
    status::Begin("clocks");
    Clock::time_point start = Clock::now();
    uint64_t gpuBefore = gpu::GetGpuTime();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    uint64_t gpuAfter = gpu::GetGpuTime();
    uint64_t cpu = NanosecondsSince(start);
    uint64_t ticks = gpuAfter - gpuBefore;
    double ratio = static_cast<double>(ticks) / static_cast<double>(cpu);
    std::printf("gl_timer_query: RESULT gpu timer %" PRIu64 " over cpu %" PRIu64 " ns (%.4f per ns)\n", ticks, cpu, ratio);
    char detail[64];
    std::snprintf(detail, sizeof(detail), "%.4f ticks per CPU nanosecond", ratio);
    Report(ratio > 0.99 && ratio < 1.01, "gpu::GetGpuTime counts nanoseconds", detail);

    uint64_t gpuNow = gpu::GetGpuTime();
    GLint64 timestamp = 0;
    glGetInteger64v(GL_TIMESTAMP, &timestamp);
    auto difference = static_cast<int64_t>(static_cast<uint64_t>(timestamp) - gpuNow);
    std::snprintf(detail, sizeof(detail), "%" PRId64 " ns after gpu::GetGpuTime", difference);
    Report(difference >= 0 && difference < 1000000, "glGetInteger64v(GL_TIMESTAMP) reads the GPU's timer", detail);
    CheckError("glGetInteger64v(GL_TIMESTAMP): no error", GL_NO_ERROR);

    WriteRawReport(RAW_SLOT_BEFORE);
    glFinish();
    uint64_t stamp = ReadRawReport(RAW_SLOT_BEFORE);
    fakeStamps = stamp == gpu::XEMU_REPORT_TIME;
    std::printf("gl_timer_query: RESULT a report's time stamp %" PRIu64 " (0x%016" PRIX64 ")%s\n", stamp, stamp,
                fakeStamps ? ": xemu's fixed one" : "");
}

// --- Timing

struct Sample {
    uint64_t elapsed = 0;          // GL_TIME_ELAPSED, nanoseconds
    uint64_t cpu = 0;              // the CPU's time from before the reports to after the glFinish
    uint64_t reportBefore = 0;     // the raw reports' time stamps
    uint64_t reportAfter = 0;
    uint64_t counterBefore = 0;    // glQueryCounter's results, nanoseconds
    uint64_t counterAfter = 0;
    uint64_t gpuTimeBefore = 0;    // gpu::GetGpuTime before and after
    uint64_t gpuTimeAfter = 0;
};

GLuint elapsedQuery = 0;
GLuint counterQueries[2] = {};
GLenum timingError = GL_NO_ERROR;

Sample Measure(int layers)
{
    Sample sample;
    glClear(GL_COLOR_BUFFER_BIT);
    glFinish();
    Clock::time_point start = Clock::now();
    sample.gpuTimeBefore = gpu::GetGpuTime();
    WriteRawReport(RAW_SLOT_BEFORE);
    glQueryCounter(counterQueries[0], GL_TIMESTAMP);
    glBeginQuery(GL_TIME_ELAPSED, elapsedQuery);
    DrawLayers(layers);
    glEndQuery(GL_TIME_ELAPSED);
    glQueryCounter(counterQueries[1], GL_TIMESTAMP);
    WriteRawReport(RAW_SLOT_AFTER);
    glFinish();
    sample.gpuTimeAfter = gpu::GetGpuTime();
    sample.cpu = NanosecondsSince(start);
    glGetQueryObjectui64v(elapsedQuery, GL_QUERY_RESULT, &sample.elapsed);
    glGetQueryObjectui64v(counterQueries[0], GL_QUERY_RESULT, &sample.counterBefore);
    glGetQueryObjectui64v(counterQueries[1], GL_QUERY_RESULT, &sample.counterAfter);
    sample.reportBefore = ReadRawReport(RAW_SLOT_BEFORE);
    sample.reportAfter = ReadRawReport(RAW_SLOT_AFTER);
    GLenum error = glGetError();
    if (error != GL_NO_ERROR)
        timingError = error;
    return sample;
}

void PrintSample(int layers, const Sample &sample)
{
    std::printf("gl_timer_query: RESULT layers %d: elapsed %" PRIu64 " ns, cpu %" PRIu64 " ns, reports %" PRIu64 " -> %" PRIu64 " (%" PRId64
                "), counters %" PRIu64 " -> %" PRIu64 " (%" PRId64 "), gpu timer %" PRIu64 " -> %" PRIu64 " (%" PRIu64 ")\n",
                layers, sample.elapsed, sample.cpu, sample.reportBefore, sample.reportAfter, static_cast<int64_t>(sample.reportAfter - sample.reportBefore),
                sample.counterBefore, sample.counterAfter, static_cast<int64_t>(sample.counterAfter - sample.counterBefore), sample.gpuTimeBefore,
                sample.gpuTimeAfter, sample.gpuTimeAfter - sample.gpuTimeBefore);
}

// The fastest measured frame of a layer count.
Sample TimeLayers(int layers)
{
    status::SetDetail("%d layers", layers);
    Sample fastest;
    for (int frame = 0; frame < FRAMES; frame++) {
        Sample sample = Measure(layers);
        gl::SwapBuffers();
        if (frame == 0)
            continue;
        PrintSample(layers, sample);
        bool faster = sample.elapsed < fastest.elapsed || (sample.elapsed == fastest.elapsed && sample.cpu < fastest.cpu);
        if (frame == 1 || faster)
            fastest = sample;
    }
    return fastest;
}

void CheckTiming()
{
    status::Begin("timing");
    glGenQueries(1, &elapsedQuery);
    glGenQueries(2, counterQueries);
    std::array<Sample, LAYER_COUNTS.size()> fastest{};
    for (size_t index = 0; index < LAYER_COUNTS.size(); index++)
        fastest[index] = TimeLayers(LAYER_COUNTS[index]);
    char detail[128];
    std::snprintf(detail, sizeof(detail), "0x%04X", timingError);
    Report(timingError == GL_NO_ERROR, "no GL errors while timing", detail);

    for (size_t index = 0; index < LAYER_COUNTS.size(); index++) {
        const Sample &sample = fastest[index];
        bool inside = sample.reportBefore >= sample.gpuTimeBefore && sample.reportAfter <= sample.gpuTimeAfter;
        status::Report(status::Verdict::INFO, "gl_timer_query: INFO layers %d: elapsed %.3f ms, cpu %.3f ms, reports inside the gpu timer readings: %s\n",
                       LAYER_COUNTS[index], static_cast<double>(sample.elapsed) / 1e6, static_cast<double>(sample.cpu) / 1e6, inside ? "yes" : "no");
    }

    if (fakeStamps) {
        bool zero = true;
        for (const Sample &sample : fastest)
            zero = zero && sample.elapsed == 0 && sample.counterBefore == 0 && sample.counterAfter == 0;
        Report(zero, "xemu's fixed time stamps give 0 for GL_TIME_ELAPSED and GL_TIMESTAMP", zero ? "all 0" : "not 0");
        Skip("GL_TIME_ELAPSED grows with the layers");
        Skip("GL_TIME_ELAPSED at most the CPU's bracketed time");
        Skip("GL_TIME_ELAPSED of 16 layers at least half the CPU's bracketed time");
        Skip("glQueryCounter's difference holds GL_TIME_ELAPSED");
        return;
    }
    for (size_t index = 0; index + 1 < LAYER_COUNTS.size(); index++) {
        std::snprintf(detail, sizeof(detail), "%d layers %" PRIu64 " ns, %d layers %" PRIu64 " ns", LAYER_COUNTS[index], fastest[index].elapsed,
                      LAYER_COUNTS[index + 1], fastest[index + 1].elapsed);
        Report(fastest[index + 1].elapsed > fastest[index].elapsed, "GL_TIME_ELAPSED grows with the layers", detail);
    }
    for (size_t index = 0; index < LAYER_COUNTS.size(); index++) {
        const Sample &sample = fastest[index];
        std::snprintf(detail, sizeof(detail), "%d layers: elapsed %" PRIu64 " ns, cpu %" PRIu64 " ns", LAYER_COUNTS[index], sample.elapsed, sample.cpu);
        Report(sample.elapsed > 0 && sample.elapsed <= sample.cpu + CPU_MARGIN_NANOSECONDS, "GL_TIME_ELAPSED at most the CPU's bracketed time", detail);
    }
    const Sample &most = fastest.back();
    std::snprintf(detail, sizeof(detail), "elapsed %" PRIu64 " ns, cpu %" PRIu64 " ns", most.elapsed, most.cpu);
    Report(most.elapsed * 2 >= most.cpu, "GL_TIME_ELAPSED of 16 layers at least half the CPU's bracketed time", detail);
    for (size_t index = 0; index < LAYER_COUNTS.size(); index++) {
        const Sample &sample = fastest[index];
        uint64_t counters = sample.counterAfter - sample.counterBefore;
        std::snprintf(detail, sizeof(detail), "%d layers: counters %" PRIu64 " ns, elapsed %" PRIu64 " ns", LAYER_COUNTS[index], counters, sample.elapsed);
        bool holds = sample.counterAfter > sample.counterBefore && counters >= sample.elapsed && counters <= sample.elapsed + sample.elapsed / 10 + 50000;
        Report(holds, "glQueryCounter's difference holds GL_TIME_ELAPSED", detail);
    }
}

// --- The API

void CheckStrings()
{
    status::Begin("strings and entry points");
    const char *extensions = reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS));
    Report(extensions != nullptr && std::strstr(extensions, "GL_EXT_timer_query") != nullptr, "GL_EXTENSIONS lists GL_EXT_timer_query", "");
    Report(extensions != nullptr && std::strstr(extensions, "GL_ARB_timer_query") != nullptr, "GL_EXTENSIONS lists GL_ARB_timer_query", "");
    for (const char *name : {"glQueryCounter", "glGetQueryObjecti64v", "glGetQueryObjectui64v", "glGetQueryObjecti64vEXT", "glGetQueryObjectui64vEXT",
                             "glGetInteger64v"}) {
        Report(gl::GetProcAddress(name) != nullptr, "the procedure table has it", name);
    }
}

void CheckQueries()
{
    status::Begin("query objects");
    char detail[96];
    GLint bits = 0;
    glGetQueryiv(GL_TIME_ELAPSED, GL_QUERY_COUNTER_BITS, &bits);
    std::snprintf(detail, sizeof(detail), "%d", bits);
    Report(bits == 64, "GL_QUERY_COUNTER_BITS of GL_TIME_ELAPSED is 64", detail);
    glGetQueryiv(GL_TIMESTAMP, GL_QUERY_COUNTER_BITS, &bits);
    std::snprintf(detail, sizeof(detail), "%d", bits);
    Report(bits == 64, "GL_QUERY_COUNTER_BITS of GL_TIMESTAMP is 64", detail);
    glGetQueryiv(GL_SAMPLES_PASSED, GL_QUERY_COUNTER_BITS, &bits);
    std::snprintf(detail, sizeof(detail), "%d", bits);
    Report(bits == 32, "GL_QUERY_COUNTER_BITS of GL_SAMPLES_PASSED stays 32", detail);
    CheckError("counter bits: no error", GL_NO_ERROR);

    GLuint queries[4] = {};
    glGenQueries(4, queries);
    GLuint timer = queries[0];
    GLuint occlusion = queries[1];
    GLuint other = queries[2];
    GLuint deleted = queries[3];

    glQueryCounter(timer, GL_TIME_ELAPSED);
    CheckError("glQueryCounter with GL_TIME_ELAPSED: GL_INVALID_ENUM", GL_INVALID_ENUM);
    glBeginQuery(GL_TIMESTAMP, timer);
    CheckError("glBeginQuery with GL_TIMESTAMP: GL_INVALID_ENUM", GL_INVALID_ENUM);

    // An occlusion query and a timer query active at once: the count stays right.
    glClear(GL_COLOR_BUFFER_BIT);
    glBeginQuery(GL_SAMPLES_PASSED, occlusion);
    glBeginQuery(GL_TIME_ELAPSED, timer);
    CheckError("an occlusion and a timer query begun together: no error", GL_NO_ERROR);
    GLint current = 0;
    glGetQueryiv(GL_TIME_ELAPSED, GL_CURRENT_QUERY, &current);
    std::snprintf(detail, sizeof(detail), "%d, expected %u", current, timer);
    Report(current == static_cast<GLint>(timer), "GL_CURRENT_QUERY of GL_TIME_ELAPSED names the active timer query", detail);
    glGetQueryiv(GL_SAMPLES_PASSED, GL_CURRENT_QUERY, &current);
    std::snprintf(detail, sizeof(detail), "%d, expected %u", current, occlusion);
    Report(current == static_cast<GLint>(occlusion), "GL_CURRENT_QUERY of GL_SAMPLES_PASSED names the active occlusion query", detail);
    glBeginQuery(GL_TIME_ELAPSED, other);
    CheckError("a second GL_TIME_ELAPSED query: GL_INVALID_OPERATION", GL_INVALID_OPERATION);
    glQueryCounter(timer, GL_TIMESTAMP);
    CheckError("glQueryCounter on the active query: GL_INVALID_OPERATION", GL_INVALID_OPERATION);
    GLuint64 value = 0;
    glGetQueryObjectui64v(timer, GL_QUERY_RESULT_AVAILABLE, &value);
    CheckError("the result of an active timer query: GL_INVALID_OPERATION", GL_INVALID_OPERATION);
    DrawRectangle(100, 100);
    glEndQuery(GL_TIME_ELAPSED);
    glEndQuery(GL_SAMPLES_PASSED);
    GLuint count = 0;
    glGetQueryObjectuiv(occlusion, GL_QUERY_RESULT, &count);
    std::snprintf(detail, sizeof(detail), "%u pixels, expected 10000", count);
    Report(count == 10000, "the occlusion query counts right with a timer query around it", detail);
    GLint64 elapsed = -1;
    glGetQueryObjecti64v(timer, GL_QUERY_RESULT, &elapsed);
    std::snprintf(detail, sizeof(detail), "%" PRId64 " ns", static_cast<int64_t>(elapsed));
    Report(elapsed >= 0, "the timer query's result arrives", detail);
    GLuint available = 0;
    glGetQueryObjectuiv(timer, GL_QUERY_RESULT_AVAILABLE, &available);
    Report(available == GL_TRUE, "GL_QUERY_RESULT_AVAILABLE after GL_QUERY_RESULT", available == GL_TRUE ? "true" : "false");
    CheckError("results: no error", GL_NO_ERROR);

    // A query keeps its target.
    glBeginQuery(GL_TIME_ELAPSED, occlusion);
    CheckError("an occlusion query begun as GL_TIME_ELAPSED: GL_INVALID_OPERATION", GL_INVALID_OPERATION);
    glQueryCounter(timer, GL_TIMESTAMP);
    CheckError("a GL_TIME_ELAPSED query used by glQueryCounter: GL_INVALID_OPERATION", GL_INVALID_OPERATION);

    // GL_QUERY_RESULT_AVAILABLE never waits, even for 16 layers still drawing.
    glFinish();
    glBeginQuery(GL_TIME_ELAPSED, timer);
    DrawLayers(16);
    glEndQuery(GL_TIME_ELAPSED);
    Clock::time_point start = Clock::now();
    glGetQueryObjectuiv(timer, GL_QUERY_RESULT_AVAILABLE, &available);
    uint64_t asked = NanosecondsSince(start);
    std::snprintf(detail, sizeof(detail), "%" PRIu64 " ns, available %s", asked, available == GL_TRUE ? "yes" : "no");
    Report(asked < 1000000, "GL_QUERY_RESULT_AVAILABLE never waits", detail);
    glFinish();
    gl::SwapBuffers();

    // Deleting the active timer query ends it.
    glBeginQuery(GL_TIME_ELAPSED, deleted);
    glDeleteQueries(1, &deleted);
    glGetQueryiv(GL_TIME_ELAPSED, GL_CURRENT_QUERY, &current);
    std::snprintf(detail, sizeof(detail), "%d", current);
    Report(current == 0, "deleting the active timer query ends it", detail);
    glBeginQuery(GL_TIME_ELAPSED, other);
    glEndQuery(GL_TIME_ELAPSED);
    glGetQueryObjectui64v(other, GL_QUERY_RESULT, &value);
    CheckError("a timer query after the deleted one: no error", GL_NO_ERROR);
    glDeleteQueries(3, queries);
}

}  // namespace

int main()
{
    if (!video::SetMode(WIDTH, HEIGHT, 32, video::DEFAULT_REFRESH_HZ))
        return 1;
    gl::ContextResult result = gl::ContextResult::SUCCESS;
    gl::Context *context = gl::CreateContext(gl::ContextAttributes{}, &result);
    if (context == nullptr || !gl::MakeCurrent(context)) {
        std::printf("gl_timer_query: no context: %s\n", gl::DescribeContextResult(result));
        return 1;
    }
    if (!gl::SetSwapInterval(0))
        std::printf("gl_timer_query: the swap interval stays as it was\n");
    std::printf("gl_timer_query: start\n");
    status::Start("gl_timer_query", 4, status::Display::OVER_GPU);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, WIDTH, 0.0, HEIGHT, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glDisable(GL_DEPTH_TEST);
    MakeTexture();

    CheckStrings();
    CheckClocks();
    CheckQueries();
    CheckTiming();
    std::printf("gl_timer_query: done, %d passed, %d failed, %d skipped\n", passed, failed, skipped);
    status::Finish();

    glClearColor(0.15f, 0.15f, 0.15f, 1.0f);
    for (;;) {
        glClear(GL_COLOR_BUFFER_BIT);
        status::DrawOverFrame();
        gl::SwapBuffers();
    }
}
