// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// SDL audio's tests: the device list, recording refused, every sample format and 1, 2, 4, 6 and 8 channels played at
// the hardware's pace, surround channels reaching the stereo output through their mixbins (read back from the AC97
// output buffer), two streams on one device, and SDL's device opened and closed 50 times while a voice of the title's
// own keeps playing. Each check prints "sdl_audio: PASS ..." or "sdl_audio: FAIL ..." to the debug output; the status
// screen (tests/common/test_status.hpp) shows the progress.

#include <SDL3/SDL.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <numbers>
#include <xodk.hpp>
#include <vector>

#include "test_status.hpp"

namespace apu = xodk::audio::apu;
namespace status = tests::status;

namespace {

int failures = 0;

void Report(bool passed, const char *check, const char *detail)
{
    if (!passed)
        failures++;
    status::Report(passed ? status::Verdict::PASS : status::Verdict::FAIL, "sdl_audio: %s %s %s\n", passed ? "PASS" : "FAIL", check, detail);
}

constexpr int SAMPLE_RATE = 48000;

// Interleaved float frames of a 440 Hz tone on the channels whose bit is set in channelMask.
std::vector<float> Tone(int channels, uint32_t channelMask, int milliseconds)
{
    int frames = SAMPLE_RATE * milliseconds / 1000;
    std::vector<float> samples(static_cast<size_t>(frames) * channels, 0.0f);
    for (int frame = 0; frame < frames; frame++) {
        float value = 0.5f * std::sin(2.0f * std::numbers::pi_v<float> * 440.0f * static_cast<float>(frame) / SAMPLE_RATE);
        for (int channel = 0; channel < channels; channel++) {
            if ((channelMask & (1u << channel)) != 0)
                samples[static_cast<size_t>(frame) * channels + channel] = value;
        }
    }
    return samples;
}

// Converts float samples to an SDL format's bytes.
std::vector<uint8_t> Convert(const std::vector<float> &samples, SDL_AudioFormat format, int channels)
{
    SDL_AudioSpec from{SDL_AUDIO_F32, channels, SAMPLE_RATE};
    SDL_AudioSpec to{format, channels, SAMPLE_RATE};
    Uint8 *converted = nullptr;
    int bytes = 0;
    if (!SDL_ConvertAudioSamples(&from, reinterpret_cast<const Uint8 *>(samples.data()), static_cast<int>(samples.size() * sizeof(float)), &to,
                                 &converted, &bytes))
        return {};
    std::vector<uint8_t> result(converted, converted + bytes);
    SDL_free(converted);
    return result;
}

// Waits until stream has played what it was given; the milliseconds that took, or -1 after timeoutMs.
int WaitForDrain(SDL_AudioStream *stream, int timeoutMs)
{
    Uint64 start = SDL_GetTicks();
    while (SDL_GetAudioStreamQueued(stream) > 0) {
        if (SDL_GetTicks() - start > static_cast<Uint64>(timeoutMs))
            return -1;
        SDL_Delay(2);
    }
    return static_cast<int>(SDL_GetTicks() - start);
}

// Plays a tone of milliseconds in format and channels on SDL's default device; the milliseconds it took to play
// (about milliseconds when the hardware sets the pace), or -1.
int PlayTone(SDL_AudioFormat format, int channels, uint32_t channelMask, int milliseconds, int *deviceChannels)
{
    SDL_AudioSpec spec{format, channels, SAMPLE_RATE};
    SDL_AudioStream *stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (stream == nullptr)
        return -1;
    SDL_AudioSpec deviceSpec{};
    int sampleFrames = 0;
    static_cast<void>(SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(stream), &deviceSpec, &sampleFrames));
    if (deviceChannels != nullptr)
        *deviceChannels = deviceSpec.channels;
    std::vector<uint8_t> bytes = Convert(Tone(channels, channelMask, milliseconds), format, channels);
    static_cast<void>(SDL_PutAudioStreamData(stream, bytes.data(), static_cast<int>(bytes.size())));
    static_cast<void>(SDL_FlushAudioStream(stream));
    static_cast<void>(SDL_ResumeAudioStreamDevice(stream));
    int elapsed = WaitForDrain(stream, milliseconds * 3 + 500);
    SDL_DestroyAudioStream(stream);
    return elapsed;
}

// --- The device list and recording

void TestDevices()
{
    char detail[128];
    const char *driver = SDL_GetCurrentAudioDriver();
    Report(driver != nullptr && SDL_strcmp(driver, "xodk_audio") == 0, "driver", driver != nullptr ? driver : "none");
    int playback = 0;
    SDL_AudioDeviceID *devices = SDL_GetAudioPlaybackDevices(&playback);
    SDL_free(devices);
    std::snprintf(detail, sizeof(detail), "%d playback device(s)", playback);
    Report(playback == 1, "playback devices", detail);
    int recording = 0;
    devices = SDL_GetAudioRecordingDevices(&recording);
    SDL_free(devices);
    SDL_AudioDeviceID opened = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_RECORDING, nullptr);
    std::snprintf(detail, sizeof(detail), "%d recording device(s), open: %s", recording, opened == 0 ? SDL_GetError() : "opened");
    Report(recording == 0 && opened == 0, "recording refused", detail);
    if (opened != 0)
        SDL_CloseAudioDevice(opened);
}

// --- Formats and channels

void TestFormatsAndChannels()
{
    constexpr std::array<SDL_AudioFormat, 4> FORMATS = {SDL_AUDIO_U8, SDL_AUDIO_S16LE, SDL_AUDIO_S32LE, SDL_AUDIO_F32LE};
    for (SDL_AudioFormat format : FORMATS) {
        int elapsed = PlayTone(format, 2, 0x3, 300, nullptr);
        char detail[96];
        std::snprintf(detail, sizeof(detail), "%s: 300 ms played in %d ms", SDL_GetAudioFormatName(format), elapsed);
        Report(elapsed >= 150 && elapsed <= 700, "format", detail);
    }
    constexpr std::array<int, 5> CHANNELS = {1, 2, 4, 6, 8};
    for (int channels : CHANNELS) {
        int deviceChannels = 0;
        int elapsed = PlayTone(SDL_AUDIO_F32, channels, (1u << channels) - 1, 300, &deviceChannels);
        // SDL opens mono as stereo (its minimum), and 6.1 and 7.1 as 5.1 (the APU's six mixbins).
        int expected = SDL_clamp(channels, 2, 6);
        char detail[96];
        std::snprintf(detail, sizeof(detail), "%d channels: device %d channels, 300 ms played in %d ms", channels, deviceChannels, elapsed);
        Report(deviceChannels == expected && elapsed >= 150 && elapsed <= 700, "channels", detail);
    }
}

// --- Surround routing, read back from the stereo output

// The GP DSP's output buffer (16-bit stereo frames, 0x2000 bytes), which the AC97 plays: the first of the scatter-gather
// entries the APU register 0x2044 points at (https://xboxdevwiki.net/APU). Both are contiguous memory, which the
// kernel maps at 0x80000000 on.
constexpr uintptr_t GP_FIFO_ENTRIES_ADDRESS = 0xFE802044;
constexpr uintptr_t CONTIGUOUS_MAPPING = 0x80000000;
constexpr size_t OUTPUT_FRAMES = 0x2000 / 4;

struct Energy {
    double left;
    double right;
};

// The mean absolute level of each side of the output buffer.
Energy MeasureOutput()
{
    uint32_t entries = *reinterpret_cast<volatile uint32_t *>(GP_FIFO_ENTRIES_ADDRESS);
    uint32_t buffer = *reinterpret_cast<volatile uint32_t *>(CONTIGUOUS_MAPPING | entries);
    const auto *frames = reinterpret_cast<const volatile int16_t *>(CONTIGUOUS_MAPPING | buffer);
    Energy energy{0.0, 0.0};
    for (size_t frame = 0; frame < OUTPUT_FRAMES; frame++) {
        energy.left += std::fabs(static_cast<double>(frames[frame * 2]));
        energy.right += std::fabs(static_cast<double>(frames[frame * 2 + 1]));
    }
    energy.left /= OUTPUT_FRAMES;
    energy.right /= OUTPUT_FRAMES;
    return energy;
}

// Plays a tone on one 5.1 channel and measures the output while it plays.
Energy MeasureChannel(int channel)
{
    SDL_AudioSpec spec{SDL_AUDIO_F32, 6, SAMPLE_RATE};
    SDL_AudioStream *stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (stream == nullptr)
        return {0.0, 0.0};
    std::vector<float> tone = Tone(6, 1u << channel, 1000);
    static_cast<void>(SDL_PutAudioStreamData(stream, tone.data(), static_cast<int>(tone.size() * sizeof(float))));
    static_cast<void>(SDL_ResumeAudioStreamDevice(stream));
    SDL_Delay(300);
    Energy energy = MeasureOutput();
    SDL_DestroyAudioStream(stream);
    return energy;
}

void TestSurroundRouting()
{
    struct Case {
        int channel;
        const char *name;
        bool left;
        bool right;
    };
    constexpr Case CASES[] = {
        {0, "front left", true, false}, {1, "front right", false, true}, {2, "centre", true, true},
        {3, "LFE", true, true},         {4, "rear left", true, false},   {5, "rear right", false, true},
    };
    // The title holds the APU, so its output buffer stays while SDL's device is opened and closed. The routing is
    // checked in stereo, whatever the console's speaker setting (mono puts every channel on both sides).
    if (apu::Acquire() != apu::Result::SUCCESS) {
        Report(false, "surround routing", "the APU did not start");
        return;
    }
    apu::SpeakerMode consoleMode = apu::GetSpeakerMode();
    static_cast<void>(apu::SetSpeakerMode(apu::SpeakerMode::STEREO));
    Energy silence = MeasureOutput();
    for (const Case &test : CASES) {
        Energy energy = MeasureChannel(test.channel);
        // A side is "on" well above the other side and the silence measured before.
        double floor = SDL_max(silence.left, silence.right) + 50.0;
        bool leftOn = energy.left > floor && energy.left > energy.right * 0.25;
        bool rightOn = energy.right > floor && energy.right > energy.left * 0.25;
        char detail[128];
        std::snprintf(detail, sizeof(detail), "%s: output left %.0f right %.0f (silence %.0f %.0f)", test.name, energy.left, energy.right, silence.left,
                      silence.right);
        Report(leftOn == test.left && rightOn == test.right, "surround routing", detail);
    }
    static_cast<void>(apu::SetSpeakerMode(consoleMode));
    apu::Release();
}

// --- Several streams

void TestTwoStreams()
{
    SDL_AudioDeviceID device = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);
    SDL_AudioSpec spec{SDL_AUDIO_F32, 2, SAMPLE_RATE};
    SDL_AudioStream *streams[2] = {SDL_CreateAudioStream(&spec, nullptr), SDL_CreateAudioStream(&spec, nullptr)};
    bool bound = device != 0 && streams[0] != nullptr && streams[1] != nullptr && SDL_BindAudioStreams(device, streams, 2);
    if (bound)
        static_cast<void>(SDL_ResumeAudioDevice(device));
    std::vector<float> tone = Tone(2, 0x3, 300);
    for (SDL_AudioStream *stream : streams) {
        if (stream == nullptr)
            continue;
        // Flushed: a stream holds back its last frames for resampling until then.
        static_cast<void>(SDL_PutAudioStreamData(stream, tone.data(), static_cast<int>(tone.size() * sizeof(float))));
        static_cast<void>(SDL_FlushAudioStream(stream));
    }
    int first = bound ? WaitForDrain(streams[0], 1500) : -1;
    int second = bound ? WaitForDrain(streams[1], 1500) : -1;
    char detail[160];
    std::snprintf(detail, sizeof(detail), "300 ms each, played in %d and %d ms%s%s", first, second, bound ? "" : "; ", bound ? "" : SDL_GetError());
    Report(bound && first >= 150 && second >= 0, "two streams", detail);
    for (SDL_AudioStream *stream : streams)
        SDL_DestroyAudioStream(stream);
    if (device != 0)
        SDL_CloseAudioDevice(device);
}

// --- Sharing the APU with the title's own voice

// A second of a 220 Hz tone the title's voice loops (it must stay in memory while the voice plays it).
std::array<int16_t, SAMPLE_RATE> titleTone;

void TestSharedApu()
{
    for (size_t index = 0; index < titleTone.size(); index++)
        titleTone[index] = static_cast<int16_t>(4000.0f * std::sin(2.0f * std::numbers::pi_v<float> * 220.0f * static_cast<float>(index) / SAMPLE_RATE));
    // Each step's result, so a failure names the call that failed.
    apu::Result started = apu::Initialize();
    apu::Voice voice;
    apu::Result creation = started == apu::Result::SUCCESS ? apu::CreateVoice(voice, {SAMPLE_RATE, 1, 2, apu::Codec::PCM, apu::VoiceType::STATIC_2D}) : started;
    bool created = creation == apu::Result::SUCCESS;
    static const apu::Buffer buffer{titleTone.data(), static_cast<uint32_t>(titleTone.size() * sizeof(int16_t))};
    apu::Result submitted = created ? apu::SubmitBuffer(voice, buffer) : creation;
    apu::Result looped = submitted == apu::Result::SUCCESS ? apu::SetLooping(voice, true) : submitted;
    apu::Result voiceStarted = looped == apu::Result::SUCCESS ? apu::StartVoice(voice) : looped;
    bool playing = voiceStarted == apu::Result::SUCCESS;
    char steps[200];
    std::snprintf(steps, sizeof(steps), "Initialize %s, CreateVoice %s, SubmitBuffer %s, SetLooping %s, StartVoice %s", apu::DescribeResult(started),
                  apu::DescribeResult(creation), apu::DescribeResult(submitted), apu::DescribeResult(looped), apu::DescribeResult(voiceStarted));
    Report(playing, "title voice", steps);
    if (!created)
        return;

    int opened = 0;
    bool stillPlaying = true;
    std::vector<float> tone = Tone(2, 0x3, 20);
    SDL_AudioSpec spec{SDL_AUDIO_F32, 2, SAMPLE_RATE};
    for (int round = 0; round < 50; round++) {
        // Every tenth round restarts SDL's audio subsystem as well.
        if (round % 10 == 9) {
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
            static_cast<void>(SDL_InitSubSystem(SDL_INIT_AUDIO));
        }
        SDL_AudioStream *stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (stream != nullptr) {
            opened++;
            static_cast<void>(SDL_PutAudioStreamData(stream, tone.data(), static_cast<int>(tone.size() * sizeof(float))));
            static_cast<void>(SDL_ResumeAudioStreamDevice(stream));
            SDL_Delay(5);
            SDL_DestroyAudioStream(stream);
        }
        if (apu::GetVoiceState(voice) != apu::VoiceState::PLAYING)
            stillPlaying = false;
    }
    uint32_t before = apu::GetPlaybackOffset(voice);
    SDL_Delay(50);
    uint32_t after = apu::GetPlaybackOffset(voice);
    char detail[128];
    std::snprintf(detail, sizeof(detail), "%d of 50 opened; title voice %s, position %lu -> %lu", opened, stillPlaying ? "kept playing" : "stopped",
                  static_cast<unsigned long>(before), static_cast<unsigned long>(after));
    Report(opened == 50 && stillPlaying && before != after, "open and close 50x beside a title voice", detail);
    static_cast<void>(apu::StopVoice(voice));
    apu::DestroyVoice(voice);
    apu::Shutdown();
}

}  // namespace

int main(int, char **)
{
    static_cast<void>(xodk::graphics::video::SetMode(640, 480, 32, xodk::graphics::video::DEFAULT_REFRESH_HZ));
    status::Start("sdl_audio", 5);
    if (!SDL_Init(SDL_INIT_AUDIO)) {
        status::Report(status::Verdict::FAIL, "sdl_audio: FAIL SDL_Init %s\n", SDL_GetError());
        status::Finish();
        return 1;
    }
    status::Begin("devices");
    TestDevices();
    status::Begin("formats and channels");
    TestFormatsAndChannels();
    status::Begin("surround routing");
    TestSurroundRouting();
    status::Begin("two streams");
    TestTwoStreams();
    status::Begin("shared APU");
    TestSharedApu();
    std::printf("sdl_audio: %s (%d failures)\n", failures == 0 ? "ALL PASS" : "DONE", failures);
    status::Finish();
    SDL_Quit();
    for (;;)
        SDL_Delay(1000);
}
