// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Ryzee119
// SPDX-FileCopyrightText: 2026 XODK contributors

// Audio Stream: streams a looping Xbox ADPCM WAV file (assets/adpcm_stereo.wav, public domain, mauvecloud.net) through
// a 2D stream voice with two buffers: each time one has played, the APU's callback counts it and the main loop refills
// and queues it again. START ends the title.
//
// SDL's WAV loader does not take Xbox ADPCM, so the RIFF chunks are read here.

#include <SDL3/SDL.h>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <xodk.hpp>
#include <string_view>
#include <thread>

using namespace xodk;
namespace apu = xodk::audio::apu;
using debug::screen::Print;

namespace {

constexpr uint8_t WAV_FILE[] = {
#embed "assets/adpcm_stereo.wav"
};

constexpr int BUFFER_COUNT = 2;
// 128 ADPCM blocks of 36 bytes.
constexpr uint32_t BUFFER_BYTES = 128 * 36;
constexpr uint16_t WAV_FORMAT_XBOX_ADPCM = 0x0069;

// A chunk of a RIFF file: its data and size, or null when the file has none called name.
struct Chunk {
    const uint8_t *data = nullptr;
    uint32_t bytes = 0;
};

template <typename Value>
Value Read(const uint8_t *at)
{
    Value value;
    memcpy(&value, at, sizeof(value));
    return value;
}

Chunk FindChunk(const uint8_t *file, size_t fileBytes, std::string_view name)
{
    const uint8_t *chunk = file + 12;
    while (chunk + 8 <= file + fileBytes) {
        auto bytes = Read<uint32_t>(chunk + 4);
        if (std::string_view(reinterpret_cast<const char *>(chunk), 4) == name)
            return Chunk{chunk + 8, bytes};
        chunk += 8 + bytes + (bytes % 2);
    }
    return Chunk{};
}

// The stream: the two buffers, which one is refilled next, how many have played, and where the file data is read.
struct Stream {
    apu::Buffer buffers[BUFFER_COUNT];
    uint8_t *memory[BUFFER_COUNT];
    int nextToFill = 0;
    std::atomic<int> played = 0;
    Chunk samples;
    uint32_t position = 0;
};

// Runs in the APU's DPC: it only counts, the main loop refills. Debug output is safe there; the screen is not.
void OnBufferPlayed(apu::Voice *, void *context)
{
    auto *stream = static_cast<Stream *>(context);
    stream->played++;
    debug::output::Print("Buffer played (%d waiting)\n", stream->played.load());
}

// Copies the next bytes of the file into memory, looping at the end.
void Fill(Stream &stream, uint8_t *memory)
{
    for (uint32_t written = 0; written < BUFFER_BYTES;) {
        if (stream.position >= stream.samples.bytes)
            stream.position = 0;
        uint32_t count = std::min(BUFFER_BYTES - written, stream.samples.bytes - stream.position);
        memcpy(memory + written, stream.samples.data + stream.position, count);
        written += count;
        stream.position += count;
    }
}

// Whether START is pressed on the gamepad, opening one when it is plugged in.
bool StartPressed(SDL_Gamepad *&gamepad)
{
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_QUIT)
            return true;
        if (event.type == SDL_EVENT_GAMEPAD_ADDED && gamepad == nullptr)
            gamepad = SDL_OpenGamepad(event.gdevice.which);
        if (event.type == SDL_EVENT_GAMEPAD_REMOVED && gamepad != nullptr && event.gdevice.which == SDL_GetGamepadID(gamepad)) {
            SDL_CloseGamepad(gamepad);
            gamepad = nullptr;
        }
    }
    return gamepad != nullptr && SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_START);
}

}  // namespace

int main()
{
    if (!graphics::video::SetMode(640, 480, 32, graphics::video::DEFAULT_REFRESH_HZ))
        return 1;
    if (!SDL_Init(SDL_INIT_GAMEPAD))
        Print("SDL_Init failed: %s\n", SDL_GetError());
    apu::Result started = apu::Initialize();
    if (started != apu::Result::SUCCESS) {
        Print("APU: %s\n", apu::DescribeResult(started));
        return 1;
    }

    Chunk format = FindChunk(WAV_FILE, sizeof(WAV_FILE), "fmt ");
    Stream stream;
    stream.samples = FindChunk(WAV_FILE, sizeof(WAV_FILE), "data");
    if (format.data == nullptr || stream.samples.data == nullptr || stream.samples.bytes == 0) {
        Print("The WAV file is not valid\n");
        apu::Shutdown();
        return 1;
    }
    auto formatTag = Read<uint16_t>(format.data);
    auto channels = Read<uint16_t>(format.data + 2);
    auto sampleRate = Read<uint32_t>(format.data + 4);
    auto bitsPerSample = Read<uint16_t>(format.data + 14);
    bool adpcm = formatTag == WAV_FORMAT_XBOX_ADPCM;

    debug::screen::Clear();
    Print("Streaming Audio Test\n\nSTART = Exit\n\n");
    Print("WAV: %lu Hz, %u-bit, %u ch, %lu bytes\n", static_cast<unsigned long>(sampleRate), bitsPerSample, channels,
          static_cast<unsigned long>(stream.samples.bytes));

    apu::Voice voice;
    apu::Format voiceFormat{sampleRate, static_cast<uint8_t>(channels), static_cast<uint8_t>(adpcm ? 0 : bitsPerSample / 8),
                            adpcm ? apu::Codec::ADPCM : apu::Codec::PCM, apu::VoiceType::STREAM_2D};
    if (apu::CreateVoice(voice, voiceFormat) != apu::Result::SUCCESS || apu::SetMasterGain(voice, 1.0f) != apu::Result::SUCCESS) {
        Print("No voice for the stream\n");
        apu::Shutdown();
        return 1;
    }
    for (int index = 0; index < BUFFER_COUNT; index++) {
        // The APU reads the buffers from contiguous memory.
        stream.memory[index] = static_cast<uint8_t *>(runtime::memory::AllocateContiguous(BUFFER_BYTES));
        if (stream.memory[index] == nullptr) {
            Print("Out of memory for the buffers\n");
            apu::Shutdown();
            return 1;
        }
        Fill(stream, stream.memory[index]);
        stream.buffers[index] = apu::Buffer{stream.memory[index], BUFFER_BYTES};
        if (apu::QueueBuffer(voice, stream.buffers[index]) != apu::Result::SUCCESS)
            Print("Buffer %d not queued\n", index);
    }
    apu::SetBufferCallback(voice, OnBufferPlayed, &stream);
    if (apu::StartVoice(voice) != apu::Result::SUCCESS)
        Print("The stream did not start\n");

    SDL_Gamepad *gamepad = nullptr;
    while (!StartPressed(gamepad)) {
        for (; stream.played > 0; stream.played--) {
            int index = stream.nextToFill;
            Fill(stream, stream.memory[index]);
            if (apu::QueueBuffer(voice, stream.buffers[index]) != apu::Result::SUCCESS)
                Print("Buffer %d not queued\n", index);
            stream.nextToFill = (index + 1) % BUFFER_COUNT;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }

    apu::DestroyVoice(voice);
    for (uint8_t *memory : stream.memory)
        runtime::memory::FreeContiguous(memory);
    apu::Shutdown();
    if (gamepad != nullptr)
        SDL_CloseGamepad(gamepad);
    SDL_Quit();
    return 0;
}
