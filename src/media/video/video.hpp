// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Video playback: MPEG program stream files (.mpg, MPEG-1 or
// MPEG-2 systems) with MPEG-1 or MPEG-2 video (main profile, 4:2:0: progressive or interlaced, frame or field
// pictures) and MPEG audio sound (Layer I, II or III: MP1, MP2, MP3), played full screen with their sound by one call,
// or decoded frame by frame and drawn by the title (onto the screen, or into an OpenGL texture) with the sound played
// beside it on its clock. The picture is converted from Y, Cb and Cr to RGB on the GPU (the register combiners), not
// on the processor. The C API is <xodk/media/video.h>.
//
//     video::Video *clip = nullptr;
//     video::OpenResult opened = video::Open("D:\\intro.mpg", &clip);
//     if (opened != video::OpenResult::SUCCESS)
//         debug::screen::Print("%s\n", video::DescribeOpenResult(opened));
//     video::PlayResult played = video::Play(*clip, {});
//     video::Close(clip);
//
// Play times each picture against the sound: the sound's playing position is the clock, and a picture goes on the
// screen at the vertical blank nearest its time; a picture that is late is shown at once, and one more than a frame late
// is skipped. An interlaced picture (a frame picture of two fields, or two field pictures) is shown as one frame, its
// fields woven together, at the frame rate; a repeated field (repeat_first_field, as film converted to 29.97 frames a
// second has) holds the picture for the field's time longer.
//
// Seeking (Seek, or a ControlCallback while Play runs) finds the place in the file from its time stamps (a program
// stream has no index: a few guesses from the file's size and duration, each read near the guess), then decodes from
// the next intra picture there: the first picture after a seek is within about a group of pictures (usually half a
// second) of the time asked for. Play starts the sound and its clock again at that picture.
//
// Not played: MPEG-2 video in 4:2:2 or 4:4:4 chroma, scalable MPEG-2 (its layers beyond the first), and sound other than
// MPEG audio (AC-3, DTS, LPCM: private stream 1, as DVDs carry it). Open returns MPEG2_NOT_SUPPORTED for these; a file
// that has MPEG audio besides plays with that.

#pragma once

#include <cstdint>

namespace xodk::media::video {

// --- Opening a video

enum class OpenResult : uint8_t {
    SUCCESS,
    CANNOT_OPEN,           // no such file, or it cannot be opened
    NOT_A_PROGRAM_STREAM,  // not an MPEG program stream (.mpg), or a damaged one
    NO_VIDEO,              // no video stream, or none the decoder can read
    MPEG2_NOT_SUPPORTED,   // MPEG-2 the player does not decode: 4:2:2 or 4:4:4 chroma, a scalable stream, or only
                           // AC-3, DTS or LPCM sound (the debug output names which)
    OUT_OF_MEMORY,
};

[[nodiscard]] const char *DescribeOpenResult(OpenResult result);

// The sound of a video.
enum class AudioCodec : uint8_t {
    NONE,  // no sound, or sound the player does not decode (it plays the picture alone)
    MP1,   // MPEG-1 or MPEG-2 audio, Layer I
    MP2,   // MPEG-1 or MPEG-2 audio, Layer II
    MP3,   // MPEG-1 or MPEG-2 audio, Layer III
};

[[nodiscard]] const char *DescribeAudioCodec(AudioCodec codec);

// The picture's coding.
enum class VideoCodec : uint8_t {
    MPEG1,  // ISO/IEC 11172-2
    MPEG2,  // ISO/IEC 13818-2 (ITU-T H.262)
};

[[nodiscard]] const char *DescribeVideoCodec(VideoCodec codec);

struct Information {
    uint32_t width;           // the picture's size in pixels
    uint32_t height;
    double framesPerSecond;
    double pixelAspectRatio;  // a pixel's width over its height (1 for square pixels); MPEG-2's from its display
                              // aspect ratio and the display size of its sequence display extension when it has one
    double durationSeconds;   // from the first picture's time to the last's; 0 when the file does not say
    AudioCodec audioCodec;
    uint32_t sampleRate;      // the sound's samples a second (0 without sound)
    uint32_t audioChannels;   // 1 or 2 (0 without sound)
    VideoCodec videoCodec;
    bool interlaced;          // MPEG-2 that may have interlaced frames (progressive_sequence 0), shown woven
};

// A video opened by Open: its file, its decoders and the GPU memory its pictures are drawn from.
struct Video;

// Opens the video file at path (a path the C library opens, such as "D:\\videos\\intro.mpg") and reads its headers.
// The file is read in pieces while it plays, so its size does not matter. On success video points to the new video,
// which Close frees; otherwise it is left null.
[[nodiscard]] OpenResult Open(const char *path, Video **video);

// Frees what Open allocated and closes the file. Null does nothing.
void Close(Video *video);

[[nodiscard]] Information GetInformation(const Video &video);

// --- Playing a video full screen

// How the picture fills the screen.
enum class Fit : uint8_t {
    LETTERBOX,  // the whole picture, as large as the screen allows, with black bars where it does not fill the screen
    CROP,       // the whole screen, the picture's sides (or top and bottom) cut off where it is wider (or taller)
    STRETCH,    // the whole picture on the whole screen
};

// Called about every millisecond while Play waits, and at least once a frame; true stops the video. It may read the
// controllers.
using StopCallback = bool (*)(void *context);

// Where a playing video is: the time of the picture on the screen (seconds from the first picture) and the video's
// duration (0 when the file does not say).
struct PlayPosition {
    double seconds;
    double durationSeconds;
};

// What a ControlCallback asks of Play.
enum class PlayAction : uint8_t {
    CONTINUE,
    STOP,
    SEEK_TO,  // to seconds from the first picture
    SEEK_BY,  // by seconds from the picture on the screen (negative goes back)
};

struct PlayCommand {
    PlayAction action = PlayAction::CONTINUE;
    double seconds = 0.0;
};

// Called as often as StopCallback, with where the video is; its command stops the video, seeks it (to a time clamped
// to the video's start and duration; past the end, the video ends), or lets it go on. It may read the controllers.
using ControlCallback = PlayCommand (*)(const PlayPosition &position, void *context);

struct PlayOptions {
    Fit fit = Fit::LETTERBOX;
    // The first picture and the sound wait this long after the screen turned black (or, with keepPicture, after Play
    // started), so a TV or an HDMI adapter that takes a moment to lock onto the picture misses nothing.
    uint32_t leadInMilliseconds = 0;
    StopCallback shouldStop = nullptr;
    ControlCallback control = nullptr;
    void *context = nullptr;  // given to shouldStop and control
    bool sound = true;
    float volume = 1.0f;  // 0 (silent) to 1 (full)
    // Prints the speed lines (decode, upload and present times, frames per second, frames skipped, the picture's drift
    // from the sound) to the debug output every 5 seconds and at the end.
    bool logStatistics = true;
    // Leaves the picture on screen (a splash the title drew) there until the first frame of the video shows, instead of
    // black from the start.
    bool keepPicture = false;
};

enum class PlayResult : uint8_t {
    ENDED,          // played to its end
    STOPPED,        // shouldStop or control asked for it
    NO_DISPLAY,     // the GPU could not be started (a video mode is set first when none is)
    OUT_OF_MEMORY,  // no GPU memory for the pictures
};

[[nodiscard]] const char *DescribePlayResult(PlayResult result);

// How a Play went, for logs and for deciding where the time goes. Times are in milliseconds.
struct PlayStatistics {
    uint32_t framesDecoded = 0;
    uint32_t framesShown = 0;
    uint32_t framesSkipped = 0;          // decoded too late to be shown
    double averageDecodeMilliseconds = 0.0;  // decoding a picture (the processor), with writing it into GPU memory
    double longestDecodeMilliseconds = 0.0;
    double averageUploadMilliseconds = 0.0;  // making it the picture to draw (a copy only when it is not in GPU memory)
    double averagePresentMilliseconds = 0.0; // the draw and the queueing of the frame, waiting for a free back buffer included
    double averageSoundMilliseconds = 0.0;   // decoding and queueing sound, per picture
    double averageReadMilliseconds = 0.0;    // reading the file and splitting its streams, per picture
    double framesPerSecond = 0.0;            // pictures shown a second of playing
    double playedSeconds = 0.0;
    // The picture's lateness against the sound when it was queued: positive when late. A picture is queued half a
    // refresh before its time, so a perfect run averages about -half a refresh.
    double averageDriftMilliseconds = 0.0;
    double longestDriftMilliseconds = 0.0;      // the largest lateness of a shown picture
    double earliestDriftMilliseconds = 0.0;     // the most negative (earliest) one
    double firstMinuteDriftMilliseconds = 0.0;  // the average over the first and the last minute (or the first and
    double lastMinuteDriftMilliseconds = 0.0;   // last third of a shorter video): their difference is the drift over time
    bool soundPlayed = false;
    uint32_t soundGaps = 0;                     // times the sound ran dry and silence was played
    double soundClockRate = 0.0;                // the sound clock's seconds per second of the processor's clock
    uint32_t seeks = 0;                         // seeks control asked for
    double longestSeekMilliseconds = 0.0;       // from the command to the first picture there being ready to show
};

// Plays the video from its start, full screen with its sound. Sets the 640 x 480 video mode when no mode is set, starts
// the GPU (or shares it, gpu::Acquire, or uses the title's own from gpu::Initialize) and draws into its back buffers, so
// whatever was on the screen is replaced; the screen is left black. The 3D engine's state is changed (gpu::ClaimState
// says so to the other clients). statistics, when not null, says how it went.
[[nodiscard]] PlayResult Play(Video &video, const PlayOptions &options, PlayStatistics *statistics = nullptr);

// --- Frame by frame

// One plane of a picture: rows of width bytes, pitch bytes apart.
struct Plane {
    const uint8_t *data;
    uint32_t width;
    uint32_t height;
    uint32_t pitch;
};

// A decoded picture: Y (luma) at the picture's size, Cb and Cr (blue and red difference) at half its width and height,
// in the ranges of ITU-R BT.601 (Y 16 to 235, Cb and Cr 16 to 240). The planes may be larger than the picture (whole
// macroblocks of 16 x 16 pixels).
struct Frame {
    double time;      // seconds from the first picture
    uint32_t width;   // the picture's size
    uint32_t height;
    Plane luma;
    Plane blueDifference;
    Plane redDifference;
};

// Decodes the next picture into frame (valid until the next call, Play, Rewind or Close); false at the end of the video
// or on data it cannot decode. The sound is not played. An interlaced frame's two fields are woven into the planes'
// rows (the top field in the even rows).
[[nodiscard]] bool NextFrame(Video &video, Frame *frame);

// Goes back to the start of the video (and of its sound, when StartSound started it).
void Rewind(Video &video);

// Moves to about seconds from the first picture (clamped to 0 and the duration; 0 rewinds): NextFrame then gives the
// first picture of the group of pictures there, its time within about a group of pictures of seconds, and the sound
// (when StartSound started it) starts again at that picture. False when the file cannot be read there (the video is
// then at its start).
[[nodiscard]] bool Seek(Video &video, double seconds);

// A rectangle of the screen in pixels.
struct Rectangle {
    int x;
    int y;
    int width;
    int height;
};

// Draws frame (from NextFrame or the title's own planes) into the GPU's current render target at target, converting
// it to RGB with BT.601's matrix on the GPU. Its planes are copied into the video's GPU memory first, so they may be
// changed or freed once DrawFrame returns. The 3D engine's state is changed (as Play); draw after the title's
// clear and before gpu::FinishFrame. False when there is no GPU memory for the copy.
[[nodiscard]] bool DrawFrame(Video &video, const Frame &frame, const Rectangle &target);

// Draws frame (as DrawFrame) into level 0 of the OpenGL texture texture of the current context, converted to RGB on
// the GPU as DrawFrame does, the picture stretched over the whole level, its top row the texture's first (t = 0). The
// texture is the title's: a GL_TEXTURE_2D or GL_TEXTURE_RECTANGLE_ARB whose level 0 is an RGB or RGBA image a
// framebuffer object could draw into (given with GL_BGRA, it needs no conversion the first time it is drawn into). XODK's
// OpenGL keeps a 2D texture of power-of-two sides swizzled and any other size linear (not mipmapped, clamped), so a
// texture of the picture's own size (glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_BGRA,
// GL_UNSIGNED_BYTE, nullptr)) takes it texel for texel at any size the decoder gives. Draw with the texture after it; a
// mipmapped texture's other levels are left as they are. OpenGL's state is as the title left it (the bound framebuffer,
// the viewport, the combiners, the texture stages). False without a current context, when the texture has no such
// level 0, or when there is no GPU memory for the copy. Only titles that call it link OpenGL for it. The C API is
// xodk_media_draw_frame_to_texture.
[[nodiscard]] bool DrawFrameToTexture(Video &video, const Frame &frame, unsigned int texture);

// --- Sound, frame by frame

// The sound of a video decoded frame by frame, played by the player itself on an APU voice of its own and kept written
// ahead by NextFrame and GetSoundSeconds (call one of them at least every half second; each frame is usual). Its clock
// is GetSoundSeconds: show a picture once the clock reaches its time.
//
//     if (video::StartSound(*clip, 1.0f) != video::SoundResult::STARTED) ...
//     for (;;) {
//         double now = video::GetSoundSeconds(*clip);
//         while (haveNext && next.time <= now) { draw next; haveNext = video::NextFrame(*clip, &next); }
//         if (!haveNext && now >= lastTime + 1.0 / framesPerSecond) { video::Rewind(*clip); haveNext = ...; }  // loop
//     }

enum class SoundResult : uint8_t {
    STARTED,
    NO_SOUND,  // the video has no sound, or none the player decodes
    NO_VOICE,  // the APU, a free voice or the memory for the sound is not there
};

[[nodiscard]] const char *DescribeSoundResult(SoundResult result);

// Starts the video over from its start (as Rewind) with its sound at volume (0 to 1), and the clock at the start. Play
// stops it (Play plays the sound itself); so do StopSound and Close.
[[nodiscard]] SoundResult StartSound(Video &video, float volume);

// Stops the sound and gives its voice back. Does nothing without sound.
void StopSound(Video &video);

// Pauses the sound and its clock where they are, or lets them go on. Rewind and Seek keep a paused sound paused.
void PauseSound(Video &video, bool paused);

// The clock: the time of the sound playing now, in seconds from the first picture (a Frame's time is on the same
// scale), the silence played while the decoding was behind left out. Once the sound has played out (at the end of the
// video), the processor's clock goes on from it, so the last pictures still come due. After Rewind it starts again at
// 0; after Seek it says the time asked for until NextFrame decodes the first picture there, then goes on from that
// picture's time. 0 without sound.
[[nodiscard]] double GetSoundSeconds(Video &video);

}  // namespace xodk::media::video
