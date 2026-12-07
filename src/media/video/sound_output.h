// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The sound of a playing video on the APU (xodk::audio::apu): one stereo 16-bit voice looping over a ring of samples,
// written ahead of where the voice plays, as SDL's audio driver does (src/engines/sdl3/audio/sdl_audio.cpp: a stream
// voice's buffer switches click in xemu). Where the voice plays is the video's clock. The ring's part the voice has
// played is silenced at once, so when the writing falls behind the voice plays silence, and that silence is left out of
// the clock: the picture waits for the sound instead of drifting from it.

#pragma once

#include <cstdint>
#include <xodk/audio/apu.hpp>

namespace xodk::media::video {

class SoundOutput {
public:
    SoundOutput() = default;
    SoundOutput(const SoundOutput &) = delete;
    SoundOutput &operator=(const SoundOutput &) = delete;
    ~SoundOutput();

    // Takes the APU (shared, apu::Acquire) and a stopped voice at sampleRate and volume (0 to 1) over a silent ring;
    // false when the APU, a voice or the ring's memory is not there.
    [[nodiscard]] bool Open(uint32_t sampleRate, float volume);

    // Stops the voice and gives back what Open took. Does nothing when it is not open.
    void Close();

    // Starts the voice from the ring's start.
    void Start();
    // Pauses the started voice where it is, and lets it go on from there; the clock stands still in between.
    void Pause();
    void Resume();
    // Throws away the sound written and starts over as Open left it (a stopped voice over a silent ring, the counts at
    // 0), keeping the APU: a new voice replaces the old one. False when there is no voice for it (the sound is then
    // closed).
    [[nodiscard]] bool Restart();

    // The sample frames written and not played yet, and how many more fit into the ring.
    [[nodiscard]] uint32_t GetQueuedFrames();
    [[nodiscard]] uint32_t GetWritableFrames();

    // Writes frames sample frames (left and right interleaved) after those written before; at most GetWritableFrames.
    void Write(const int16_t *samples, uint32_t frames);

    // Says the sound has ended: the voice running out of written frames from here on is not a gap.
    void FinishWriting();

    // Seconds of the sound played since Start, the silence played while the writing was behind left out.
    [[nodiscard]] double GetClockSeconds();

    // The sample frames the voice played since Start, silence included.
    [[nodiscard]] uint64_t GetPlayedFrames();

    // The times the voice ran out of written sound.
    [[nodiscard]] uint32_t GetGapCount() const;

private:
    // Creates the voice over the ring at volume and loops it; false when it cannot.
    [[nodiscard]] bool CreateRingVoice();
    // Sets the counts to 0.
    void ResetCounts();
    // Reads where the voice is, counts what it played since the last call and silences it.
    void Update();
    void Silence(uint64_t firstFrame, uint64_t endFrame);

    audio::apu::Voice voice{};
    audio::apu::Buffer ring{};
    uint32_t *samples = nullptr;  // the ring: one 32-bit word per stereo sample frame
    uint32_t ringFrames = 0;
    uint32_t sampleRate = 0;
    float volume = 1.0f;
    bool apuTaken = false;
    bool voiceCreated = false;
    bool started = false;
    // Counted from Start: frames the voice played, frames written, frames of silence played while the writing was
    // behind; and the voice's last position in the ring.
    uint64_t playedFrames = 0;
    uint64_t writtenFrames = 0;
    uint64_t silentFrames = 0;
    uint32_t lastPosition = 0;
    // The times the voice ran out of written frames, and whether it is out of them now.
    uint32_t gapCount = 0;
    bool dry = false;
    bool finishedWriting = false;
};

}  // namespace xodk::media::video
