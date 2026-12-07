// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// A video's sound and the clock the pictures follow, for Play and for the frame by frame calls (StartSound): the sound
// is decoded from the program stream and written ahead of where its voice plays (sound_output.h), and the clock is the
// sound played, from the time it was started at. When the sound has played out, or its voice stops moving, the
// processor's clock goes on from where the sound's was; without sound the processor's clock is the clock throughout.
// Paused, the voice and the clock stand still.

#pragma once

#include <array>
#include <chrono>
#include <cstdint>

#include "media/video/audio_decoder.h"
#include "media/video/sound_output.h"

namespace xodk::media::video {

class ProgramStream;

class SoundTrack {
public:
    // Starts decoding stream's sound with audio, from where the stream is (its start after a Rewind), and opens a voice
    // at sampleRate and volume (0 to 1); false, with the stream keeping no sound, when it has none the decoder takes or
    // the APU, a voice or the memory for them is not there.
    [[nodiscard]] bool Open(ProgramStream &stream, AudioDecoder &audio, uint32_t sampleRate, float volume);

    // Stops the voice and gives it back; the stream keeps no sound from here on. Does nothing when it is not open.
    void Close();

    [[nodiscard]] bool IsOpen() const;

    // At the start of the stream: how much later the first picture's time stamp is than the earliest of the two
    // streams' first stamps (the picture waits that long on the clock), with the silence written before the sound when
    // it starts later than the picture. Without sound, 0.
    [[nodiscard]] double WriteLeadingSilence(const ProgramStream &stream);

    // Decodes and writes sound until SOUND_AHEAD_SECONDS are written ahead of the voice (or the sound has ended).
    void Feed();

    // After a seek, with the sound not started again yet: drops the sound before pictureTime (seconds from the first
    // picture), or writes silence up to where it starts.
    void Align(double pictureTime);

    // Throws away the sound written and the voice, for a new start after a Rewind or a seek; false when there is no
    // voice for it (the track is then closed).
    [[nodiscard]] bool Restart();

    // Starts the clock at seconds (and the voice when it is open).
    void StartClock(double seconds);

    // The clock: seconds (as StartClock took them) plus the sound played since, or the processor's time since.
    [[nodiscard]] double Now();

    // Pauses and resumes the voice and the clock.
    void Pause();
    void Resume();
    [[nodiscard]] bool IsPaused() const;

    // The voice, for its counts (queued frames, gaps, its own clock).
    [[nodiscard]] SoundOutput &GetOutput();

private:
    using Clock = std::chrono::steady_clock;

    // The processor's seconds since StartClock, the time spent paused left out.
    [[nodiscard]] double ProcessorSeconds() const;

    ProgramStream *stream = nullptr;
    AudioDecoder *audio = nullptr;
    SoundOutput output;
    bool open = false;
    uint32_t sampleRate = 0;
    bool ended = false;
    std::array<int16_t, AudioDecoder::MAX_FRAME_SAMPLES * 2> decoded{};
    // The decoded sound not written yet (it did not fit), and how much of it.
    uint32_t pendingFrames = 0;
    // The clock: where it started and at what time, whether the processor's clock stands in for the sound's (and its
    // offset to it when it took over), and when the voice last moved.
    Clock::time_point clockStart;
    double clockOffset = 0.0;
    bool processorClock = false;
    double processorOffset = 0.0;
    uint64_t lastPlayedFrames = 0;
    double lastAdvance = 0.0;
    // Pausing: whether paused, the clock's time when it was, when the pause began and the time spent paused.
    bool paused = false;
    double pausedSeconds = 0.0;
    Clock::time_point pauseStart;
    Clock::duration pausedTotal{};
};

}  // namespace xodk::media::video
