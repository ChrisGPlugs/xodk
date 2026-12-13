// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The APU driver's start and stop: the APU started and stopped 20 times, a voice playing each time, and after each stop
// both AC97 bus masters idle (stopped, halted) with their descriptor bases zeroed, read from the registers. Then the
// title relaunches itself with the APU running: the driver's shutdown notification prints "APU: stopped before the
// console moves on" to the debug output, and the relaunched title checks that the APU starts again after it. Each
// check prints "apu_lifecycle: PASS ..." or "apu_lifecycle: FAIL ..." to the debug output; the status screen
// (tests/common/test_status.hpp) shows the progress and the verdict of each run.

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <numbers>
#include <xodk.hpp>
#include <thread>

#include "test_status.hpp"

namespace apu = xodk::audio::apu;
namespace status = tests::status;

namespace {

int failures = 0;

void Report(bool passed, const char *check, const char *detail)
{
    if (!passed)
        failures++;
    status::Report(passed ? status::Verdict::PASS : status::Verdict::FAIL, "apu_lifecycle: %s %s %s\n", passed ? "PASS" : "FAIL", check, detail);
}

// The AC97 controller's bus master registers (the MCPX's AC97 at 0xFEC00000, the bus master at +0x100).
constexpr uintptr_t AC97_BUS_MASTER = 0xFEC00100;

uint32_t Read32(uint32_t offset)
{
    return *reinterpret_cast<volatile uint32_t *>(AC97_BUS_MASTER + offset);
}

uint8_t Read8(uint32_t offset)
{
    return *reinterpret_cast<volatile uint8_t *>(AC97_BUS_MASTER + offset);
}

// The state of both bus masters after a stop: control 0, halted (status bit 0), descriptor bases 0.
bool BusMastersIdle(char *detail, size_t size)
{
    uint8_t pcmOutControl = Read8(0x1B);
    uint8_t spdifControl = Read8(0x7B);
    uint8_t pcmOutStatus = Read8(0x16);
    uint8_t spdifStatus = Read8(0x76);
    uint32_t pcmOutDescriptors = Read32(0x10);
    uint32_t spdifDescriptors = Read32(0x70);
    std::snprintf(detail, size, "control %02x %02x, status %02x %02x, descriptor bases %08lx %08lx", pcmOutControl, spdifControl, pcmOutStatus,
                  spdifStatus, static_cast<unsigned long>(pcmOutDescriptors), static_cast<unsigned long>(spdifDescriptors));
    return pcmOutControl == 0 && spdifControl == 0 && (pcmOutStatus & 1) != 0 && (spdifStatus & 1) != 0 && pcmOutDescriptors == 0
           && spdifDescriptors == 0;
}

bool CodecReady()
{
    return (Read32(0x30) & 0x100) != 0;
}

constexpr uint32_t SAMPLE_RATE = 48000;
// A second of a 220 Hz tone (it must stay in memory while a voice plays it).
std::array<int16_t, SAMPLE_RATE> tone;

// Starts the APU, plays the tone for 30 ms and checks that the voice moved on; returns whether it did.
bool PlayOnce(char *detail, size_t size)
{
    apu::Result started = apu::Initialize();
    if (started != apu::Result::SUCCESS) {
        std::snprintf(detail, size, "Initialize: %s", apu::DescribeResult(started));
        return false;
    }
    apu::Voice voice;
    if (apu::CreateVoice(voice, {SAMPLE_RATE, 1, 2, apu::Codec::PCM, apu::VoiceType::STATIC_2D}) != apu::Result::SUCCESS) {
        std::snprintf(detail, size, "CreateVoice failed");
        apu::Shutdown();
        return false;
    }
    static const apu::Buffer buffer{tone.data(), static_cast<uint32_t>(tone.size() * sizeof(int16_t))};
    bool playing = apu::SubmitBuffer(voice, buffer) == apu::Result::SUCCESS && apu::SetLooping(voice, true) == apu::Result::SUCCESS
                   && apu::StartVoice(voice) == apu::Result::SUCCESS;
    uint32_t before = apu::GetPlaybackOffset(voice);
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    uint32_t after = apu::GetPlaybackOffset(voice);
    bool ready = CodecReady();
    static_cast<void>(apu::StopVoice(voice));
    apu::DestroyVoice(voice);
    apu::Shutdown();
    std::snprintf(detail, size, "codec %s, position %lu -> %lu", ready ? "ready" : "not ready", static_cast<unsigned long>(before),
                  static_cast<unsigned long>(after));
    return playing && ready && before != after;
}

void TestStartAndStop()
{
    char detail[160];
    int played = 0;
    int idle = 0;
    char firstFailure[200] = "";
    // The round count is kept in memory and printed each round, before and after the APU's start and stop: on a
    // console (the 1.6, 2026-11-28) this loop once ran on past 20 rounds.
    for (volatile int round = 0; round < 20; round = round + 1) {
        const int started = round;
        bool playedOnce = PlayOnce(detail, sizeof(detail));
        std::printf("apu_lifecycle: INFO round %d (%d after the start and stop, at %p): %s, %s\n", started, static_cast<int>(round),
                    static_cast<void *>(const_cast<int *>(&round)), playedOnce ? "played" : "did not play", detail);
        if (playedOnce)
            played++;
        else if (firstFailure[0] == '\0')
            std::snprintf(firstFailure, sizeof(firstFailure), "round %d: %s", started, detail);
        if (BusMastersIdle(detail, sizeof(detail)))
            idle++;
        else if (firstFailure[0] == '\0')
            std::snprintf(firstFailure, sizeof(firstFailure), "round %d after stop: %s", started, detail);
        if (round != started) {
            Report(false, "round count", "changed during a round");
            round = started;
        }
    }
    char summary[300];
    std::snprintf(summary, sizeof(summary), "%d of 20 played, %d of 20 idle after stop%s%s", played, idle, firstFailure[0] != '\0' ? "; " : "",
                  firstFailure);
    Report(played == 20 && idle == 20, "start and stop 20x", summary);
    static_cast<void>(BusMastersIdle(detail, sizeof(detail)));
    Report(idle == 20, "bus masters after stop", detail);
}

// The launch data the first run hands the relaunched one.
constexpr char RELAUNCHED[] = "apu_lifecycle relaunched";

void Finish(const char *run)
{
    std::printf("apu_lifecycle: %s (%d failures, %s)\n", failures == 0 ? "ALL PASS" : "DONE", failures, run);
    status::Finish();
}

}  // namespace

int main()
{
    for (size_t index = 0; index < tone.size(); index++)
        tone[index] = static_cast<int16_t>(4000.0f * std::sin(2.0f * std::numbers::pi_v<float> * 220.0f * static_cast<float>(index) / SAMPLE_RATE));

    const uint8_t *launchData = nullptr;
    bool relaunched = xodk::title::GetLaunchData(&launchData) == xodk::title::LaunchKind::BY_TITLE && launchData != nullptr
                      && std::memcmp(launchData, RELAUNCHED, sizeof(RELAUNCHED)) == 0;
    char detail[160];
    if (relaunched) {
        // The APU of the title before was stopped by its shutdown notification; it must start again.
        status::Start("apu_lifecycle", 1);
        status::Begin("relaunched: start after the previous title");
        bool idleAtStart = BusMastersIdle(detail, sizeof(detail));
        Report(idleAtStart, "bus masters idle after the previous title", detail);
        bool played = PlayOnce(detail, sizeof(detail));
        Report(played, "start after the previous title", detail);
        Finish("relaunched");
        for (;;)
            std::this_thread::sleep_for(std::chrono::seconds(1));
    }

    status::Start("apu_lifecycle", 1);
    status::Begin("start and stop 20x");
    TestStartAndStop();
    Finish("first run");

    // Relaunch with the APU running: its shutdown notification stops it.
    if (apu::Initialize() != apu::Result::SUCCESS) {
        Report(false, "start before the relaunch", "Initialize failed");
        return 1;
    }
    char path[256];
    std::array<uint8_t, xodk::title::LAUNCH_DATA_BYTES> data{};
    std::memcpy(data.data(), RELAUNCHED, sizeof(RELAUNCHED));
    std::printf("apu_lifecycle: relaunching with the APU running\n");
    bool launched = xodk::title::GetImagePath(path, sizeof(path)) && xodk::title::LaunchTitle(path, data.data());
    Report(launched, "relaunch", "LaunchTitle returned");
    return 1;
}
