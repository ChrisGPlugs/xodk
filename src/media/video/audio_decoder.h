// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The sound's decoder: MPEG-1 Layer II with pl_mpeg's decoder, every other MPEG audio layer and version (Layer III,
// Layer I, the lower rates of MPEG-2 and 2.5) with dr_mp3's. Either gives 16-bit stereo samples.

#pragma once

#include <cstdint>
#include <memory>

namespace xodk::media::video {

class ProgramStream;

class AudioDecoder {
public:
    // The most sample frames one MPEG audio frame decodes to.
    static constexpr uint32_t MAX_FRAME_SAMPLES = 1152;

    AudioDecoder();
    AudioDecoder(const AudioDecoder &) = delete;
    AudioDecoder &operator=(const AudioDecoder &) = delete;
    ~AudioDecoder();

    // Sets up the decoder for stream's sound (the stream keeps its sound's bytes from here on); false when the stream has
    // none or there is no memory.
    [[nodiscard]] bool Start(ProgramStream &stream);

    // Decodes the next frame of sound into samples, left and right interleaved, at most MAX_FRAME_SAMPLES of each;
    // returns the sample frames written, 0 at the end of the sound.
    [[nodiscard]] uint32_t Decode(int16_t *samples);

    // Back to the sound's start (after the program stream's own Rewind).
    void Rewind();

    // The decoders' state, which only audio_decoder.cpp sees (its buffer callback too).
    struct State;

private:
    std::unique_ptr<State> state;
};

}  // namespace xodk::media::video
