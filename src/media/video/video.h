// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of <xodk/media/video.hpp>: MPEG program stream videos (.mpg, MPEG-1 or MPEG-2 video, MP1/MP2/MP3 sound)
// played full screen with their sound, or decoded frame by frame and drawn with the GPU's colour conversion. Each function calls
// its C++ twin; the structures have the C++ ones' layouts.

#pragma once

#include <stdint.h>

#ifndef __cplusplus
#include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum xodk_media_open_result {
    XODK_MEDIA_OPEN_SUCCESS = 0,
    XODK_MEDIA_OPEN_CANNOT_OPEN = 1,
    XODK_MEDIA_OPEN_NOT_A_PROGRAM_STREAM = 2,
    XODK_MEDIA_OPEN_NO_VIDEO = 3,
    XODK_MEDIA_OPEN_MPEG2_NOT_SUPPORTED = 4,
    XODK_MEDIA_OPEN_OUT_OF_MEMORY = 5,
} xodk_media_open_result;

typedef enum xodk_media_play_result {
    XODK_MEDIA_PLAY_ENDED = 0,
    XODK_MEDIA_PLAY_STOPPED = 1,
    XODK_MEDIA_PLAY_NO_DISPLAY = 2,
    XODK_MEDIA_PLAY_OUT_OF_MEMORY = 3,
} xodk_media_play_result;

typedef enum xodk_media_sound_result {
    XODK_MEDIA_SOUND_STARTED = 0,
    XODK_MEDIA_SOUND_NO_SOUND = 1,
    XODK_MEDIA_SOUND_NO_VOICE = 2,
} xodk_media_sound_result;

// The values of xodk_media_information's audio_codec.
#define XODK_MEDIA_AUDIO_NONE 0
#define XODK_MEDIA_AUDIO_MP1 1
#define XODK_MEDIA_AUDIO_MP2 2
#define XODK_MEDIA_AUDIO_MP3 3

// The values of xodk_media_information's video_codec.
#define XODK_MEDIA_VIDEO_MPEG1 0
#define XODK_MEDIA_VIDEO_MPEG2 1

// The values of xodk_media_play_command's action.
#define XODK_MEDIA_PLAY_CONTINUE 0
#define XODK_MEDIA_PLAY_STOP 1
#define XODK_MEDIA_PLAY_SEEK_TO 2
#define XODK_MEDIA_PLAY_SEEK_BY 3

// The values of xodk_media_play_options's fit.
#define XODK_MEDIA_FIT_LETTERBOX 0
#define XODK_MEDIA_FIT_CROP 1
#define XODK_MEDIA_FIT_STRETCH 2

typedef struct xodk_media_video xodk_media_video;

typedef struct xodk_media_information {
    uint32_t width;
    uint32_t height;
    double frames_per_second;
    double pixel_aspect_ratio;
    double duration_seconds;
    uint8_t audio_codec;  // XODK_MEDIA_AUDIO_...
    uint32_t sample_rate;
    uint32_t audio_channels;
    uint8_t video_codec;  // XODK_MEDIA_VIDEO_...
    bool interlaced;
} xodk_media_information;

typedef struct xodk_media_play_position {
    double seconds;
    double duration_seconds;
} xodk_media_play_position;

typedef struct xodk_media_play_command {
    uint8_t action;  // XODK_MEDIA_PLAY_CONTINUE, ..._STOP, ..._SEEK_TO, ..._SEEK_BY
    double seconds;
} xodk_media_play_command;

typedef struct xodk_media_play_options {
    uint8_t fit;  // XODK_MEDIA_FIT_...
    uint32_t lead_in_milliseconds;
    bool (*should_stop)(void *context);
    xodk_media_play_command (*control)(const xodk_media_play_position *position, void *context);
    void *context;
    bool sound;
    float volume;
    bool log_statistics;
    bool keep_picture;
} xodk_media_play_options;

typedef struct xodk_media_play_statistics {
    uint32_t frames_decoded;
    uint32_t frames_shown;
    uint32_t frames_skipped;
    double average_decode_milliseconds;
    double longest_decode_milliseconds;
    double average_upload_milliseconds;
    double average_present_milliseconds;
    double average_sound_milliseconds;
    double average_read_milliseconds;
    double frames_per_second;
    double played_seconds;
    double average_drift_milliseconds;
    double longest_drift_milliseconds;
    double earliest_drift_milliseconds;
    double first_minute_drift_milliseconds;
    double last_minute_drift_milliseconds;
    bool sound_played;
    uint32_t sound_gaps;
    double sound_clock_rate;
    uint32_t seeks;
    double longest_seek_milliseconds;
} xodk_media_play_statistics;

typedef struct xodk_media_plane {
    const uint8_t *data;
    uint32_t width;
    uint32_t height;
    uint32_t pitch;
} xodk_media_plane;

typedef struct xodk_media_frame {
    double time;
    uint32_t width;
    uint32_t height;
    xodk_media_plane luma;
    xodk_media_plane blue_difference;
    xodk_media_plane red_difference;
} xodk_media_frame;

typedef struct xodk_media_rectangle {
    int x;
    int y;
    int width;
    int height;
} xodk_media_rectangle;

const char *xodk_media_describe_open_result(xodk_media_open_result result);
const char *xodk_media_describe_play_result(xodk_media_play_result result);
const char *xodk_media_describe_audio_codec(uint8_t codec);
const char *xodk_media_describe_video_codec(uint8_t codec);
const char *xodk_media_describe_sound_result(xodk_media_sound_result result);

xodk_media_open_result xodk_media_open_video(const char *path, xodk_media_video **video);
void xodk_media_close_video(xodk_media_video *video);
xodk_media_information xodk_media_get_information(const xodk_media_video *video);

// Fills options with the defaults: letterboxed, no lead-in, no stop or control callback, sound at full volume, statistics logged,
// black until the first frame.
void xodk_media_default_play_options(xodk_media_play_options *options);
// statistics may be null.
xodk_media_play_result xodk_media_play_video(xodk_media_video *video, const xodk_media_play_options *options, xodk_media_play_statistics *statistics);

bool xodk_media_next_frame(xodk_media_video *video, xodk_media_frame *frame);
void xodk_media_rewind(xodk_media_video *video);
bool xodk_media_seek(xodk_media_video *video, double seconds);
bool xodk_media_draw_frame(xodk_media_video *video, const xodk_media_frame *frame, const xodk_media_rectangle *target);
// texture is an OpenGL texture name (GLuint); only a title calling this links OpenGL for it.
bool xodk_media_draw_frame_to_texture(xodk_media_video *video, const xodk_media_frame *frame, unsigned int texture);

xodk_media_sound_result xodk_media_start_sound(xodk_media_video *video, float volume);
void xodk_media_stop_sound(xodk_media_video *video);
void xodk_media_pause_sound(xodk_media_video *video, bool paused);
double xodk_media_get_sound_seconds(xodk_media_video *video);

#ifdef __cplusplus
}
#endif
