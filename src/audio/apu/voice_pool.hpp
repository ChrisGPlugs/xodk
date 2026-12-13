// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Sound effects on the APU: a pool of 2D voices that plays each sound on whichever voice is free, once or looped, at a
// gain, pitch, pan and reverb send. A full pool fails the sound or stops the voice that started longest ago for it. The
// C API is <xodk/audio/voice_pool.h>.
//
//     apu::VoicePool *effects = apu::CreateVoicePool(16, apu::WhenPoolFull::STOP_OLDEST);
//     static const apu::Sound jump{{samples, bytes}, {22050, 1, 2, apu::Codec::PCM, apu::VoiceType::STATIC_2D}};
//     static_cast<void>(apu::PlaySound(effects, jump, {.gain = 0.8f, .pitch = 1.1f}));
//
// A pool is for one thread at a time (a title's main loop), after apu::Initialize or apu::Acquire. A sound's Buffer and
// samples stay alive and unchanged while a voice plays them, as with SubmitBuffer: keep Sounds static or with the assets.

#pragma once

#include <cstdint>
#include <xodk/audio/apu.hpp>

namespace xodk::audio::apu {

// A pool of voices (CreateVoicePool).
struct VoicePool;

// What PlaySound does when every voice of the pool is busy (playing, paused or stopping).
enum class WhenPoolFull : uint8_t {
    FAIL,         // returns OUT_OF_VOICES; the sounds playing go on
    STOP_OLDEST,  // stops the voice started longest ago (StopVoiceAndWait, about a millisecond) and plays on it
};

// A sound to play: its samples and their format, whose type is VoiceType::STATIC_2D.
struct Sound {
    Buffer buffer;
    Format format;
};

// How PlaySound plays a sound; the defaults play it as recorded, in the middle, without reverb.
struct PlayParameters {
    float gain = 1.0f;        // the voice's master gain (SetMasterGain): 0 to 1, up to 2 overdrives
    float pitch = 1.0f;       // a multiple of the sound's sample rate (SetPitch)
    float pan = 0.0f;         // -1 left only, 0 both sides at full gain, 1 right only
    float reverbSend = 0.0f;  // into the reverb (SetVoiceSend with Send::REVERB; <xodk/audio/effects.hpp>)
    bool looping = false;     // loops until the title stops the voice (GetPoolVoice, StopVoice)
};

// The most voices a pool takes: the APU's 2D voices.
inline constexpr uint32_t MAX_POOL_VOICES = 192;
// The voice number PlaySound gives when no voice took the sound.
inline constexpr uint32_t NO_POOL_VOICE = 0xFFFFFFFF;

// Makes a pool of voiceCount (1 to MAX_POOL_VOICES) stopped 2D voices. Null on failure, with the reason in *result when
// result is not null: INVALID_PARAMETER, OUT_OF_MEMORY, or OUT_OF_VOICES when the APU has fewer voices free.
[[nodiscard]] VoicePool *CreateVoicePool(uint32_t voiceCount, WhenPoolFull whenFull, Result *result = nullptr);

// Stops the pool's voices, waits for them (DestroyVoice) and frees the pool. Null does nothing.
void DestroyVoicePool(VoicePool *pool);

// Plays sound on a stopped voice of the pool, or as WhenPoolFull says when none is stopped, and puts that voice's
// number (0 to the pool's voice count - 1) in *voiceNumber when voiceNumber is not null (NO_POOL_VOICE when none took
// it). A voice that played the same sound last replays it without mapping its buffer again. INVALID_PARAMETER for a
// format that is not STATIC_2D, an empty buffer, a pitch of 0 or less or a gain or send outside 0 to 2; TIMED_OUT when
// the voice stopped for it did not stop in time.
[[nodiscard]] Result PlaySound(VoicePool *pool, const Sound &sound, const PlayParameters &parameters = {}, uint32_t *voiceNumber = nullptr);

// The pool's voice number voiceNumber, for the voice functions (fading it with SetMasterGain, stopping a looped sound
// with StopVoice, reading GetVoiceState); null for a number outside the pool. PlaySound sets its gain, pitch, pan,
// reverb send and looping again the next time it takes the voice; anything else a title changes stays.
[[nodiscard]] Voice *GetPoolVoice(VoicePool *pool, uint32_t voiceNumber);

// The pool's voice count, and how many of its voices are not stopped (playing, paused or stopping).
[[nodiscard]] uint32_t GetPoolVoiceCount(const VoicePool *pool);
[[nodiscard]] uint32_t CountBusyPoolVoices(const VoicePool *pool);

// Stops every voice of the pool (StopVoice: they are stopped about a millisecond later).
void StopPoolVoices(VoicePool *pool);

}  // namespace xodk::audio::apu
