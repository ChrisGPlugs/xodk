// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// A video's sound and its clock (sound_track.h).

#include "media/video/sound_track.h"

#include "media/video/program_stream.h"

#include <algorithm>
#include <xodk/debug/output.hpp>

namespace xodk::media::video {

namespace {

// The sound written ahead of the voice: enough for the longest picture decode, which a decode cannot break into.
constexpr double SOUND_AHEAD_SECONDS = 0.75;

// A voice that has not moved for this long has stopped: the processor's clock takes over.
constexpr double SOUND_STALL_SECONDS = 0.5;

}  // namespace

// --- Opening and closing

bool SoundTrack::Open(ProgramStream &programStream, AudioDecoder &audioDecoder, uint32_t rate, float volume)
{
    Close();
    stream = &programStream;
    audio = &audioDecoder;
    if (!programStream.HasAudio() || !audioDecoder.Start(programStream) || !output.Open(rate, volume)) {
        programStream.SetAudioKept(false);
        return false;
    }
    open = true;
    sampleRate = rate;
    ended = false;
    pendingFrames = 0;
    return true;
}

void SoundTrack::Close()
{
    if (!open)
        return;
    output.Close();
    stream->SetAudioKept(false);
    open = false;
}

bool SoundTrack::IsOpen() const
{
    return open;
}

bool SoundTrack::Restart()
{
    if (!open)
        return false;
    ended = false;
    pendingFrames = 0;
    if (output.Restart())
        return true;
    stream->SetAudioKept(false);
    open = false;
    return false;
}

// --- Writing the sound

double SoundTrack::WriteLeadingSilence(const ProgramStream &programStream)
{
    const double videoStart = programStream.GetVideoStartTime();
    const double audioStart = open ? programStream.GetAudioStartTime() : videoStart;
    const double earliest = std::min(videoStart, audioStart);
    if (open) {
        auto silence = static_cast<uint32_t>((audioStart - earliest) * sampleRate);
        decoded.fill(0);
        while (silence > 0 && output.GetWritableFrames() > 0) {
            const uint32_t count = std::min({silence, AudioDecoder::MAX_FRAME_SAMPLES, output.GetWritableFrames()});
            output.Write(decoded.data(), count);
            silence -= count;
        }
    }
    return videoStart - earliest;
}

void SoundTrack::Feed()
{
    if (!open)
        return;
    const auto ahead = static_cast<uint32_t>(SOUND_AHEAD_SECONDS * sampleRate);
    while (output.GetQueuedFrames() < ahead) {
        if (pendingFrames == 0) {
            if (ended)
                break;
            pendingFrames = audio->Decode(decoded.data());
            if (pendingFrames == 0) {
                ended = true;
                output.FinishWriting();
                break;
            }
        }
        if (output.GetWritableFrames() < pendingFrames)
            break;
        output.Write(decoded.data(), pendingFrames);
        pendingFrames = 0;
    }
}

void SoundTrack::Align(double pictureTime)
{
    double soundTime = 0.0;
    if (!open || !stream->FindSoundResumeTime(&soundTime))
        return;
    if (soundTime > pictureTime) {
        // The sound starts later: silence until it does (at most what the ring holds).
        auto silence = static_cast<uint32_t>((soundTime - pictureTime) * sampleRate);
        decoded.fill(0);
        while (silence > 0 && output.GetWritableFrames() > 0) {
            const uint32_t count = std::min({silence, AudioDecoder::MAX_FRAME_SAMPLES, output.GetWritableFrames()});
            output.Write(decoded.data(), count);
            silence -= count;
        }
        return;
    }
    // The sound starts earlier: its frames before the picture are decoded and dropped, the frame across it cut.
    auto drop = static_cast<uint64_t>((pictureTime - soundTime) * sampleRate);
    while (drop > 0) {
        const uint32_t count = audio->Decode(decoded.data());
        if (count == 0) {
            ended = true;
            output.FinishWriting();
            return;
        }
        if (count <= drop) {
            drop -= count;
            continue;
        }
        const auto kept = static_cast<uint32_t>(count - drop);
        std::copy(decoded.begin() + static_cast<std::ptrdiff_t>(drop * 2), decoded.begin() + static_cast<std::ptrdiff_t>(count * 2), decoded.begin());
        pendingFrames = kept;
        drop = 0;
    }
}

// --- The clock

double SoundTrack::ProcessorSeconds() const
{
    return std::chrono::duration<double>(Clock::now() - clockStart - pausedTotal).count();
}

void SoundTrack::StartClock(double seconds)
{
    clockOffset = seconds;
    processorClock = false;
    processorOffset = 0.0;
    lastPlayedFrames = 0;
    lastAdvance = 0.0;
    paused = false;
    pausedTotal = Clock::duration{};
    clockStart = Clock::now();
    if (open)
        output.Start();
}

double SoundTrack::Now()
{
    if (paused)
        return pausedSeconds;
    const double processor = ProcessorSeconds();
    if (open && !processorClock) {
        const double clock = output.GetClockSeconds();
        const uint64_t played = output.GetPlayedFrames();
        if (played != lastPlayedFrames) {
            lastPlayedFrames = played;
            lastAdvance = processor;
        }
        const bool stalled = processor - lastAdvance > SOUND_STALL_SECONDS;
        const bool finished = ended && pendingFrames == 0 && output.GetQueuedFrames() == 0;
        if (!stalled && !finished)
            return clockOffset + clock;
        // The sound has played out before the picture (or its voice stopped): the processor's clock goes on from it.
        processorClock = true;
        processorOffset = clock - processor;
        if (stalled)
            debug::output::Print("video: the sound stopped playing; the picture goes on by the processor's clock\n");
    }
    return clockOffset + processor + processorOffset;
}

void SoundTrack::Pause()
{
    if (paused)
        return;
    pausedSeconds = Now();
    paused = true;
    pauseStart = Clock::now();
    if (open)
        output.Pause();
}

void SoundTrack::Resume()
{
    if (!paused)
        return;
    paused = false;
    pausedTotal += Clock::now() - pauseStart;
    // The voice stood still while paused: that is no stall.
    lastAdvance = ProcessorSeconds();
    if (open)
        output.Resume();
}

bool SoundTrack::IsPaused() const
{
    return paused;
}

SoundOutput &SoundTrack::GetOutput()
{
    return output;
}

}  // namespace xodk::media::video
