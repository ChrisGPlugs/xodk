// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of <xodk/audio/apu.hpp>: hardware audio on the APU. Each function calls its C++ twin; the functions that
// can fail return XODK_AUDIO_SUCCESS (0) or the reason.

#pragma once

#include <stdint.h>

#ifndef __cplusplus
#include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum xodk_audio_result {
    XODK_AUDIO_SUCCESS,
    XODK_AUDIO_OUT_OF_MEMORY,
    XODK_AUDIO_OUT_OF_VOICES,
    XODK_AUDIO_INVALID_PARAMETER,
    XODK_AUDIO_INVALID_STATE,
    XODK_AUDIO_UNSUPPORTED,
    XODK_AUDIO_QUEUE_FULL,
    XODK_AUDIO_CHAIN_FULL,
    XODK_AUDIO_TIMED_OUT,
} xodk_audio_result;

typedef enum xodk_audio_voice_state {
    XODK_AUDIO_PLAYING,
    XODK_AUDIO_PAUSED,
    XODK_AUDIO_STOPPING,
    XODK_AUDIO_STOPPED,
} xodk_audio_voice_state;

typedef enum xodk_audio_voice_type {
    XODK_AUDIO_STATIC_2D,
    XODK_AUDIO_STREAM_2D,
    XODK_AUDIO_STATIC_3D,
    XODK_AUDIO_STREAM_3D,
} xodk_audio_voice_type;

typedef enum xodk_audio_codec {
    XODK_AUDIO_PCM,
    XODK_AUDIO_ADPCM,
} xodk_audio_codec;

typedef struct xodk_audio_format {
    uint32_t sample_rate;
    uint8_t channels;
    uint8_t bytes_per_sample;
    xodk_audio_codec codec;
    xodk_audio_voice_type type;
} xodk_audio_format;

typedef enum xodk_audio_filter_mode {
    XODK_AUDIO_FILTER_BYPASS = 0,
    XODK_AUDIO_FILTER_MONO_LOW_PASS = 1,
    XODK_AUDIO_FILTER_MONO_PARAMETRIC_EQ = 2,
    XODK_AUDIO_FILTER_MONO_LOW_PASS_PARAMETRIC_EQ = 3,
    XODK_AUDIO_FILTER_STEREO_LOW_PASS = 1,
    XODK_AUDIO_FILTER_STEREO_PARAMETRIC_EQ = 2,
    XODK_AUDIO_FILTER_THREE_D_LOW_PASS_REVERB = 1,
    XODK_AUDIO_FILTER_THREE_D_PARAMETRIC_EQ_REVERB = 2,
    XODK_AUDIO_FILTER_THREE_D_REVERB = 3,
} xodk_audio_filter_mode;

typedef struct xodk_audio_hrtf_filter {
    int8_t left[31];
    int8_t right[31];
    int16_t interaural_delay;
} xodk_audio_hrtf_filter;

#define XODK_AUDIO_HRTF_ENTRIES 128
#define XODK_AUDIO_NO_HRTF 0xFFFF

typedef struct xodk_audio_buffer {
    const void *data;
    uint32_t bytes;
} xodk_audio_buffer;

typedef struct xodk_audio_envelope {
    uint32_t delay;
    uint32_t attack;
    uint32_t hold;
    uint32_t decay;
    uint32_t sustain_level;
    uint32_t release;
} xodk_audio_envelope;

// A voice: the C++ Voice's storage; the caller allocates it, the driver owns its contents.
#define XODK_AUDIO_VOICE_WORDS 54
typedef struct xodk_audio_voice {
    uint32_t storage[XODK_AUDIO_VOICE_WORDS];
} xodk_audio_voice;

typedef void (*xodk_audio_buffer_callback)(xodk_audio_voice *voice, void *context);

const char *xodk_audio_describe_result(xodk_audio_result result);
xodk_audio_result xodk_audio_initialize(void);
void xodk_audio_shutdown(void);
xodk_audio_result xodk_audio_acquire(void);
void xodk_audio_release(void);

xodk_audio_result xodk_audio_create_voice(xodk_audio_voice *voice, const xodk_audio_format *format);
void xodk_audio_destroy_voice(xodk_audio_voice *voice);
xodk_audio_result xodk_audio_start_voice(xodk_audio_voice *voice);
xodk_audio_result xodk_audio_release_voice(xodk_audio_voice *voice);
xodk_audio_result xodk_audio_stop_voice(xodk_audio_voice *voice);
// Stops the voice and waits up to timeout_microseconds (XODK_AUDIO_STOP_WAIT_MICROSECONDS: the C++ default) until it is
// stopped: XODK_AUDIO_SUCCESS or XODK_AUDIO_TIMED_OUT.
#define XODK_AUDIO_STOP_WAIT_MICROSECONDS 20000
xodk_audio_result xodk_audio_stop_voice_and_wait(xodk_audio_voice *voice, uint32_t timeout_microseconds);
// Plays a static voice's buffer again from its start: stops it, waits, rewinds it and starts it.
xodk_audio_result xodk_audio_restart_voice(xodk_audio_voice *voice);
xodk_audio_result xodk_audio_pause_voice(xodk_audio_voice *voice);
xodk_audio_voice_state xodk_audio_get_voice_state(const xodk_audio_voice *voice);
xodk_audio_result xodk_audio_set_format(xodk_audio_voice *voice, const xodk_audio_format *format);
xodk_audio_result xodk_audio_set_master_gain(xodk_audio_voice *voice, float gain);
xodk_audio_result xodk_audio_set_channel_gains(xodk_audio_voice *voice, float front_left, float front_right, float centre, float lfe,
                                                float rear_left, float rear_right);
xodk_audio_result xodk_audio_set_looping(xodk_audio_voice *voice, bool looping);
xodk_audio_result xodk_audio_set_pitch(xodk_audio_voice *voice, float pitch);
xodk_audio_result xodk_audio_set_amplitude_envelope(xodk_audio_voice *voice, const xodk_audio_envelope *envelope);
xodk_audio_result xodk_audio_set_filter_envelope(xodk_audio_voice *voice, const xodk_audio_envelope *envelope);
xodk_audio_result xodk_audio_set_filter(xodk_audio_voice *voice, xodk_audio_filter_mode mode, uint8_t q, int16_t coefficient0, int16_t coefficient1,
                                        int16_t coefficient2, int16_t coefficient3);
uint32_t xodk_audio_get_playback_offset(const xodk_audio_voice *voice);
xodk_audio_result xodk_audio_set_playback_offset(xodk_audio_voice *voice, uint32_t byte_offset);

xodk_audio_result xodk_audio_submit_buffer(xodk_audio_voice *voice, const xodk_audio_buffer *buffer);
xodk_audio_result xodk_audio_queue_buffer(xodk_audio_voice *voice, const xodk_audio_buffer *buffer);
void xodk_audio_set_buffer_callback(xodk_audio_voice *voice, xodk_audio_buffer_callback callback, void *context);

xodk_audio_result xodk_audio_set_hrtf_filter(uint32_t index, const xodk_audio_hrtf_filter *filter);
xodk_audio_result xodk_audio_set_hrtf_filter_from_angles(uint32_t index, float azimuth, float elevation);
xodk_audio_result xodk_audio_set_hrtf_target(xodk_audio_voice *voice, uint16_t index);
xodk_audio_result xodk_audio_set_hrtf_gains(xodk_audio_voice *voice, float front_gain, float rear_gain);

#ifdef __cplusplus
}
#endif
