// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The sound's decoder (audio_decoder.h). MPEG-1 Layer II goes to pl_mpeg's decoder (third_party/pl_mpeg), which reads
// a buffer of its own that is filled from the program stream's sound queue; the rest goes to dr_mp3's frame decoder
// (SDL_mixer's copy, third_party/SDL_mixer/src/dr_libs, public domain or MIT-0), which reads the queue directly. dr_mp3's
// functions are static here, so they cannot clash with SDL_mixer's copy or a title's own.

#include "media/video/audio_decoder.h"

#include "media/video/program_stream.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <new>
#include <pl_mpeg.h>

#define DRMP3_API static
#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#define DR_MP3_NO_SIMD
#include <dr_mp3.h>

namespace xodk::media::video {

namespace {

// The sound bytes pl_mpeg's buffer takes from the queue at a time, and the buffer's first size.
constexpr size_t LAYER2_READ_BYTES = 4096;
constexpr size_t LAYER2_BUFFER_BYTES = 16 * 1024;

// The sound bytes dr_mp3 is given at a time: more than a frame (at most 2304 bytes) and the next frame's header, so it
// can check where the next frame starts; and how often it may skip data that is not a frame before giving up.
constexpr size_t LAYER3_READ_BYTES = 8192;
constexpr int LAYER3_ATTEMPTS = 8;

int16_t SampleOf(float value)
{
    float scaled = value * 32767.0f;
    return static_cast<int16_t>(std::clamp(scaled, -32768.0f, 32767.0f));
}

}  // namespace

struct AudioDecoder::State {
    State() = default;
    State(const State &) = delete;
    State &operator=(const State &) = delete;

    ~State()
    {
        if (layer2 != nullptr)
            plm_audio_destroy(layer2);
    }

    ProgramStream *stream = nullptr;
    AudioFormat format;
    // pl_mpeg's decoder (which owns its buffer) for MPEG-1 Layer II, otherwise dr_mp3's and its samples.
    plm_audio_t *layer2 = nullptr;
    drmp3dec mp3{};
    std::array<drmp3_int16, DRMP3_MAX_SAMPLES_PER_FRAME> pcm{};
};

namespace {

// pl_mpeg's buffer wants more of the sound: the queue's bytes, or the end once the queue has ended.
void LoadLayer2(plm_buffer_t *buffer, void *context)
{
    auto *state = static_cast<AudioDecoder::State *>(context);
    size_t available = 0;
    const uint8_t *bytes = state->stream->PeekAudio(LAYER2_READ_BYTES, &available);
    if (available > 0) {
        // pl_mpeg copies the bytes; it takes them as non-const.
        plm_buffer_write(buffer, const_cast<uint8_t *>(bytes), available);
        state->stream->ConsumeAudio(available);
    } else if (state->stream->HasAudioEnded()) {
        plm_buffer_signal_end(buffer);
    }
}

}  // namespace

AudioDecoder::AudioDecoder() = default;

AudioDecoder::~AudioDecoder() = default;

bool AudioDecoder::Start(ProgramStream &stream)
{
    if (!stream.HasAudio())
        return false;
    state.reset(new (std::nothrow) State);
    if (state == nullptr)
        return false;
    state->stream = &stream;
    state->format = stream.GetAudioFormat();
    stream.SetAudioKept(true);
    if (state->format.codec == AudioCodec::MP2 && state->format.mpeg1) {
        plm_buffer_t *buffer = plm_buffer_create_with_capacity(LAYER2_BUFFER_BYTES);
        plm_buffer_set_load_callback(buffer, LoadLayer2, state.get());
        state->layer2 = plm_audio_create_with_buffer(buffer, 1);
    } else {
        drmp3dec_init(&state->mp3);
    }
    return true;
}

uint32_t AudioDecoder::Decode(int16_t *samples)
{
    if (state == nullptr)
        return 0;
    bool mono = state->format.channels == 1;
    if (state->layer2 != nullptr) {
        plm_samples_t *decoded = plm_audio_decode(state->layer2);
        if (decoded == nullptr)
            return 0;
        // pl_mpeg writes a mono frame's samples to the left channel only.
        for (uint32_t frame = 0; frame < decoded->count; frame++) {
            int16_t left = SampleOf(decoded->interleaved[frame * 2]);
            samples[frame * 2] = left;
            samples[frame * 2 + 1] = mono ? left : SampleOf(decoded->interleaved[frame * 2 + 1]);
        }
        return decoded->count;
    }

    for (int attempt = 0; attempt < LAYER3_ATTEMPTS; attempt++) {
        size_t available = 0;
        const uint8_t *bytes = state->stream->PeekAudio(LAYER3_READ_BYTES, &available);
        if (available == 0)
            return 0;
        drmp3dec_frame_info information{};
        int frames = drmp3dec_decode_frame(&state->mp3, bytes, static_cast<int>(available), state->pcm.data(), &information);
        if (information.frame_bytes == 0) {
            // No whole frame in the bytes: the sound's last, cut-off frame, or bytes that hold none.
            if (available < LAYER3_READ_BYTES)
                return 0;
            state->stream->ConsumeAudio(available);
            continue;
        }
        state->stream->ConsumeAudio(static_cast<size_t>(information.frame_bytes));
        if (frames <= 0)
            continue;
        uint32_t count = std::min(static_cast<uint32_t>(frames), MAX_FRAME_SAMPLES);
        for (uint32_t frame = 0; frame < count; frame++) {
            if (information.channels == 1) {
                samples[frame * 2] = state->pcm[frame];
                samples[frame * 2 + 1] = state->pcm[frame];
            } else {
                samples[frame * 2] = state->pcm[frame * 2];
                samples[frame * 2 + 1] = state->pcm[frame * 2 + 1];
            }
        }
        return count;
    }
    return 0;
}

void AudioDecoder::Rewind()
{
    if (state == nullptr)
        return;
    if (state->layer2 != nullptr)
        plm_audio_rewind(state->layer2);
    else
        drmp3dec_init(&state->mp3);
}

}  // namespace xodk::media::video
