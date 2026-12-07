// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The media area's C API (<xodk/media/video.h>): each function is one call into its C++ twin, which link-time
// optimisation folds (docs/cpp_style.md §8). The C structures carry the C++ ones' layouts, checked here; a C video is a
// C++ Video.

#include <cstddef>
#include <cstring>
#include <xodk/media/video.h>
#include <xodk/media/video.hpp>

using namespace xodk::media;

static_assert(sizeof(xodk_media_information) == sizeof(video::Information));
static_assert(offsetof(xodk_media_information, audio_codec) == offsetof(video::Information, audioCodec));
static_assert(offsetof(xodk_media_information, audio_channels) == offsetof(video::Information, audioChannels));
static_assert(offsetof(xodk_media_information, video_codec) == offsetof(video::Information, videoCodec));
static_assert(offsetof(xodk_media_information, interlaced) == offsetof(video::Information, interlaced));
static_assert(sizeof(xodk_media_play_options) == sizeof(video::PlayOptions));
static_assert(offsetof(xodk_media_play_options, should_stop) == offsetof(video::PlayOptions, shouldStop));
static_assert(offsetof(xodk_media_play_options, control) == offsetof(video::PlayOptions, control));
static_assert(offsetof(xodk_media_play_options, context) == offsetof(video::PlayOptions, context));
static_assert(sizeof(xodk_media_play_position) == sizeof(video::PlayPosition));
static_assert(offsetof(xodk_media_play_position, duration_seconds) == offsetof(video::PlayPosition, durationSeconds));
static_assert(sizeof(xodk_media_play_command) == sizeof(video::PlayCommand));
static_assert(offsetof(xodk_media_play_command, seconds) == offsetof(video::PlayCommand, seconds));
static_assert(XODK_MEDIA_PLAY_SEEK_BY == static_cast<int>(video::PlayAction::SEEK_BY));
static_assert(offsetof(xodk_media_play_options, volume) == offsetof(video::PlayOptions, volume));
static_assert(offsetof(xodk_media_play_options, log_statistics) == offsetof(video::PlayOptions, logStatistics));
static_assert(offsetof(xodk_media_play_options, keep_picture) == offsetof(video::PlayOptions, keepPicture));
static_assert(sizeof(xodk_media_play_statistics) == sizeof(video::PlayStatistics));
static_assert(offsetof(xodk_media_play_statistics, average_read_milliseconds) == offsetof(video::PlayStatistics, averageReadMilliseconds));
static_assert(offsetof(xodk_media_play_statistics, sound_played) == offsetof(video::PlayStatistics, soundPlayed));
static_assert(offsetof(xodk_media_play_statistics, sound_clock_rate) == offsetof(video::PlayStatistics, soundClockRate));
static_assert(offsetof(xodk_media_play_statistics, longest_seek_milliseconds) == offsetof(video::PlayStatistics, longestSeekMilliseconds));
static_assert(sizeof(xodk_media_plane) == sizeof(video::Plane));
static_assert(sizeof(xodk_media_frame) == sizeof(video::Frame));
static_assert(offsetof(xodk_media_frame, red_difference) == offsetof(video::Frame, redDifference));
static_assert(sizeof(xodk_media_rectangle) == sizeof(video::Rectangle));
static_assert(XODK_MEDIA_OPEN_OUT_OF_MEMORY == static_cast<int>(video::OpenResult::OUT_OF_MEMORY));
static_assert(XODK_MEDIA_PLAY_OUT_OF_MEMORY == static_cast<int>(video::PlayResult::OUT_OF_MEMORY));
static_assert(XODK_MEDIA_SOUND_NO_VOICE == static_cast<int>(video::SoundResult::NO_VOICE));
static_assert(XODK_MEDIA_AUDIO_MP3 == static_cast<int>(video::AudioCodec::MP3));
static_assert(XODK_MEDIA_VIDEO_MPEG2 == static_cast<int>(video::VideoCodec::MPEG2));
static_assert(XODK_MEDIA_FIT_STRETCH == static_cast<int>(video::Fit::STRETCH));

namespace {

video::Video &VideoOf(xodk_media_video *opened)
{
    return *reinterpret_cast<video::Video *>(opened);
}

const video::Video &VideoOf(const xodk_media_video *opened)
{
    return *reinterpret_cast<const video::Video *>(opened);
}

}  // namespace

extern "C" const char *xodk_media_describe_open_result(xodk_media_open_result result)
{
    return video::DescribeOpenResult(static_cast<video::OpenResult>(result));
}

extern "C" const char *xodk_media_describe_play_result(xodk_media_play_result result)
{
    return video::DescribePlayResult(static_cast<video::PlayResult>(result));
}

extern "C" const char *xodk_media_describe_audio_codec(uint8_t codec)
{
    return video::DescribeAudioCodec(static_cast<video::AudioCodec>(codec));
}

extern "C" const char *xodk_media_describe_video_codec(uint8_t codec)
{
    return video::DescribeVideoCodec(static_cast<video::VideoCodec>(codec));
}

extern "C" const char *xodk_media_describe_sound_result(xodk_media_sound_result result)
{
    return video::DescribeSoundResult(static_cast<video::SoundResult>(result));
}

extern "C" xodk_media_open_result xodk_media_open_video(const char *path, xodk_media_video **opened)
{
    return static_cast<xodk_media_open_result>(video::Open(path, reinterpret_cast<video::Video **>(opened)));
}

extern "C" void xodk_media_close_video(xodk_media_video *opened)
{
    video::Close(reinterpret_cast<video::Video *>(opened));
}

extern "C" xodk_media_information xodk_media_get_information(const xodk_media_video *opened)
{
    video::Information information = video::GetInformation(VideoOf(opened));
    xodk_media_information converted;
    static_assert(sizeof(converted) == sizeof(information));
    std::memcpy(&converted, &information, sizeof(converted));
    return converted;
}

extern "C" void xodk_media_default_play_options(xodk_media_play_options *options)
{
    const video::PlayOptions defaults;
    std::memcpy(options, &defaults, sizeof(*options));
}

extern "C" xodk_media_play_result xodk_media_play_video(xodk_media_video *opened, const xodk_media_play_options *options,
                                                        xodk_media_play_statistics *statistics)
{
    return static_cast<xodk_media_play_result>(video::Play(VideoOf(opened), *reinterpret_cast<const video::PlayOptions *>(options),
                                                           reinterpret_cast<video::PlayStatistics *>(statistics)));
}

extern "C" bool xodk_media_next_frame(xodk_media_video *opened, xodk_media_frame *frame)
{
    return video::NextFrame(VideoOf(opened), reinterpret_cast<video::Frame *>(frame));
}

extern "C" void xodk_media_rewind(xodk_media_video *opened)
{
    video::Rewind(VideoOf(opened));
}

extern "C" bool xodk_media_seek(xodk_media_video *opened, double seconds)
{
    return video::Seek(VideoOf(opened), seconds);
}

extern "C" bool xodk_media_draw_frame(xodk_media_video *opened, const xodk_media_frame *frame, const xodk_media_rectangle *target)
{
    return video::DrawFrame(VideoOf(opened), *reinterpret_cast<const video::Frame *>(frame), *reinterpret_cast<const video::Rectangle *>(target));
}

// xodk_media_draw_frame_to_texture is in video/frame_texture.cpp, so that only a title calling it links OpenGL.

extern "C" xodk_media_sound_result xodk_media_start_sound(xodk_media_video *opened, float volume)
{
    return static_cast<xodk_media_sound_result>(video::StartSound(VideoOf(opened), volume));
}

extern "C" void xodk_media_stop_sound(xodk_media_video *opened)
{
    video::StopSound(VideoOf(opened));
}

extern "C" void xodk_media_pause_sound(xodk_media_video *opened, bool paused)
{
    video::PauseSound(VideoOf(opened), paused);
}

extern "C" double xodk_media_get_sound_seconds(xodk_media_video *opened)
{
    return video::GetSoundSeconds(VideoOf(opened));
}
