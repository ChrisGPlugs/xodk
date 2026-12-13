// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The video's sound on the APU (sound_output.h). The voice's playback offset is in sample frames within the ring, as
// SDL's audio driver reads it.

#include "media/video/sound_output.h"

#include <algorithm>
#include <cstring>
#include <xodk/runtime/memory.hpp>

namespace xodk::media::video {

namespace apu = xodk::audio::apu;

namespace {

// The ring holds two seconds: more than the longest picture decode (an intra picture of a 720p video), so the sound
// written before it keeps playing through it.
constexpr uint32_t RING_SECONDS = 2;

// Frames kept free between the writing and the voice, so a write never reaches the frames the voice is about to read.
constexpr uint32_t SAFETY_FRAMES = 1024;

}  // namespace

SoundOutput::~SoundOutput()
{
    Close();
}

bool SoundOutput::CreateRingVoice()
{
    if (apu::CreateVoice(voice, {sampleRate, 2, 2, apu::Codec::PCM, apu::VoiceType::STATIC_2D}) != apu::Result::SUCCESS)
        return false;
    voiceCreated = true;
    return apu::SubmitBuffer(voice, ring) == apu::Result::SUCCESS && apu::SetLooping(voice, true) == apu::Result::SUCCESS
           && apu::SetMasterGain(voice, std::clamp(volume, 0.0f, 1.0f)) == apu::Result::SUCCESS;
}

void SoundOutput::ResetCounts()
{
    playedFrames = 0;
    writtenFrames = 0;
    silentFrames = 0;
    lastPosition = 0;
    gapCount = 0;
    dry = false;
    finishedWriting = false;
    started = false;
}

bool SoundOutput::Open(uint32_t rate, float gain)
{
    if (apu::Acquire() != apu::Result::SUCCESS)
        return false;
    apuTaken = true;
    sampleRate = rate;
    volume = gain;
    ringFrames = rate * RING_SECONDS;
    samples = static_cast<uint32_t *>(runtime::memory::AllocateContiguous(ringFrames * sizeof(uint32_t), runtime::memory::CacheMode::WRITE_COMBINED));
    if (samples == nullptr) {
        Close();
        return false;
    }
    std::memset(samples, 0, ringFrames * sizeof(uint32_t));
    ring = apu::Buffer{samples, ringFrames * static_cast<uint32_t>(sizeof(uint32_t))};
    if (!CreateRingVoice()) {
        Close();
        return false;
    }
    ResetCounts();
    return true;
}

bool SoundOutput::Restart()
{
    if (!voiceCreated)
        return false;
    apu::DestroyVoice(voice);
    voiceCreated = false;
    std::memset(samples, 0, ringFrames * sizeof(uint32_t));
    if (!CreateRingVoice()) {
        Close();
        return false;
    }
    ResetCounts();
    return true;
}

void SoundOutput::Close()
{
    if (voiceCreated) {
        static_cast<void>(apu::StopVoice(voice));
        apu::DestroyVoice(voice);
        voiceCreated = false;
    }
    runtime::memory::FreeContiguous(samples);
    samples = nullptr;
    if (apuTaken) {
        apu::Release();
        apuTaken = false;
    }
    started = false;
}

void SoundOutput::Start()
{
    if (!voiceCreated || started)
        return;
    started = apu::StartVoice(voice) == apu::Result::SUCCESS;
}

void SoundOutput::Pause()
{
    if (started)
        static_cast<void>(apu::PauseVoice(voice));
}

void SoundOutput::Resume()
{
    if (started)
        static_cast<void>(apu::StartVoice(voice));
}

// --- Writing ahead of the voice

void SoundOutput::Silence(uint64_t firstFrame, uint64_t endFrame)
{
    while (firstFrame < endFrame) {
        uint32_t position = static_cast<uint32_t>(firstFrame % ringFrames);
        uint32_t count = static_cast<uint32_t>(std::min<uint64_t>(endFrame - firstFrame, ringFrames - position));
        std::memset(samples + position, 0, count * sizeof(uint32_t));
        firstFrame += count;
    }
}

void SoundOutput::Update()
{
    if (!started)
        return;
    uint32_t position = apu::GetPlaybackOffset(voice) % ringFrames;
    uint32_t advanced = (position + ringFrames - lastPosition) % ringFrames;
    lastPosition = position;
    uint64_t previous = playedFrames;
    playedFrames += advanced;
    // What was played is silenced, so the ring past the written frames is always silent.
    Silence(previous, std::min(playedFrames, writtenFrames));
    if (playedFrames > writtenFrames) {
        silentFrames += playedFrames - writtenFrames;
        writtenFrames = playedFrames;
        if (!dry && !finishedWriting)
            gapCount++;
        dry = true;
    }
}

uint32_t SoundOutput::GetQueuedFrames()
{
    Update();
    return static_cast<uint32_t>(writtenFrames - playedFrames);
}

uint32_t SoundOutput::GetWritableFrames()
{
    uint32_t queued = GetQueuedFrames();
    return queued + SAFETY_FRAMES >= ringFrames ? 0 : ringFrames - SAFETY_FRAMES - queued;
}

void SoundOutput::Write(const int16_t *frames, uint32_t count)
{
    while (count > 0) {
        uint32_t position = static_cast<uint32_t>(writtenFrames % ringFrames);
        uint32_t part = std::min(count, ringFrames - position);
        std::memcpy(samples + position, frames, part * sizeof(uint32_t));
        frames += part * 2;
        count -= part;
        writtenFrames += part;
        dry = false;
    }
}

double SoundOutput::GetClockSeconds()
{
    Update();
    return static_cast<double>(playedFrames - silentFrames) / static_cast<double>(sampleRate);
}

void SoundOutput::FinishWriting()
{
    finishedWriting = true;
}

uint64_t SoundOutput::GetPlayedFrames()
{
    Update();
    return playedFrames;
}

uint32_t SoundOutput::GetGapCount() const
{
    return gapCount;
}

}  // namespace xodk::media::video
