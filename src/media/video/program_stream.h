// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The MPEG program stream of a video file, MPEG-1 (ISO/IEC 11172-1) or MPEG-2 (ISO/IEC 13818-1, ITU-T H.222.0), read in
// pieces by XODK's own demultiplexer: the video stream's bytes go into a queue the video decoder reads, the sound's
// bytes into one the audio decoder reads. Packets are read from the file only when a decoder runs out of bytes; reading
// the sound ahead reads the video packets between its own into the video's queue, and the other way round.

#pragma once

#include <chrono>
#include <cstddef>
#include <deque>
#include <cstdint>
#include <cstdio>
#include <vector>
#include <xodk/media/video.hpp>

namespace xodk::media::video {

// What the sound's first frame header says.
struct AudioFormat {
    AudioCodec codec = AudioCodec::NONE;
    bool mpeg1 = false;  // MPEG-1 audio (32, 44.1 or 48 kHz); MPEG-2 and 2.5 have lower rates
    uint32_t sampleRate = 0;
    uint32_t channels = 0;
};

class ProgramStream {
public:
    ProgramStream() = default;
    ProgramStream(const ProgramStream &) = delete;
    ProgramStream &operator=(const ProgramStream &) = delete;
    ~ProgramStream();

    // Opens the file at path and reads its headers, the first video and audio time stamps, the video's kind and the
    // sound's format. MPEG2_NOT_SUPPORTED says the file uses what the player does not decode (GetUnsupportedReason
    // says what).
    [[nodiscard]] OpenResult Open(const char *path);

    // The video stream's bytes not taken yet: at least wanted of them unless the stream ends first (fewer are then
    // available), reading packets as needed; valid until the next call. available says how many there are.
    [[nodiscard]] const uint8_t *PeekVideo(size_t wanted, size_t *available);

    // Takes bytes of the video (after PeekVideo said they are there).
    void ConsumeVideo(size_t bytes);

    // Whether the sound's packets are kept (by default they are not, so a video played without sound or frame by
    // frame does not gather its sound in memory).
    void SetAudioKept(bool kept);

    // The sound's bytes not taken yet: at least wanted of them unless the stream ends first (fewer are then available),
    // reading packets as needed. available says how many there are.
    [[nodiscard]] const uint8_t *PeekAudio(size_t wanted, size_t *available);

    // Takes bytes of the sound (after PeekAudio said they are there).
    void ConsumeAudio(size_t bytes);

    // Whether the file has ended and every sound byte was taken.
    [[nodiscard]] bool HasAudioEnded() const;

    // How long reading packets from the file has taken since the stream was opened (the player tells it apart from
    // decoding).
    [[nodiscard]] std::chrono::steady_clock::duration GetReadingTime() const;

    // Back to the start of the file: both streams start again, the sound's queue is emptied.
    void Rewind();

    // Moves to about seconds from the first picture (0 to the duration; 0 or less rewinds): to the start of a pack whose
    // first video time stamp is at or a little before it, found by a few steps of interpolation and bisection over the
    // file's time stamps (a program stream has no index). Both queues are emptied; the sound's restarts at the first
    // frame of the first sound packet with a time stamp. landedSeconds is set to that pack's video time (seconds from
    // the first picture). False when the file cannot be read there (the stream is then at its start).
    [[nodiscard]] bool SeekToTime(double seconds, double *landedSeconds);
    // The video bytes taken since the last Rewind or seek: the position in the video stream of the next byte PeekVideo
    // gives.
    [[nodiscard]] uint64_t GetVideoPosition() const;
    // The time (seconds from the first picture) of the picture whose start code begins at video position position: the
    // time stamp of the packet it begins in, when that packet has one no earlier picture took (ISO/IEC 13818-1
    // §2.4.3.7: a time stamp is the first picture's that begins in its packet); negative otherwise.
    [[nodiscard]] double TakePictureTime(uint64_t position);
    // The time (seconds from the first picture; negative when the sound starts before the picture) of the first sound
    // byte in the sound's queue since the last Rewind or seek, reading packets until there is sound; false when none came.
    [[nodiscard]] bool FindSoundResumeTime(double *seconds);

    [[nodiscard]] bool HasAudio() const;
    [[nodiscard]] const AudioFormat &GetAudioFormat() const;

    // The video's kind, from its first sequence header (MPEG-2 has a sequence extension after it).
    [[nodiscard]] VideoCodec GetVideoCodec() const;

    // The first picture's and the first sound sample's time stamps in seconds (the sound's equals the video's when
    // there is no sound), and the video's duration (0 when the file does not say).
    [[nodiscard]] double GetVideoStartTime() const;
    [[nodiscard]] double GetAudioStartTime() const;
    [[nodiscard]] double GetDurationSeconds() const;

    // Why Open said MPEG2_NOT_SUPPORTED, for logs and screens ("" otherwise).
    [[nodiscard]] const char *GetUnsupportedReason() const;

private:
    // A stream's bytes: those from read on are not taken yet. Taken bytes are dropped once they are as many as the
    // ones left (and at least COMPACT_BYTES), so each byte is moved at most once on average.
    struct ByteQueue {
        std::vector<uint8_t> bytes;
        size_t read = 0;
        uint64_t dropped = 0;  // the bytes taken and dropped from the front since the last Clear

        void Append(const uint8_t *data, size_t length);
        void Consume(size_t length);
        void Clear();
        [[nodiscard]] size_t GetAvailable() const;
    };

    // One packet of the file's elementary streams, as ReadPacket finds it: its stream (the start code's last byte),
    // its payload in the file buffer, and its presentation time stamp in seconds (negative when it has none).
    struct Packet {
        int stream = -1;
        const uint8_t *payload = nullptr;
        size_t length = 0;
        double presentationTime = -1.0;
    };

    // The file buffer: makes at least count bytes from bufferStart on available (fewer at the end of the file).
    [[nodiscard]] size_t FillBuffer(size_t count);
    // The next packet of an elementary stream (packs, system headers and other packets are stepped over); false at the
    // end of the file.
    [[nodiscard]] bool ReadPacket(Packet *packet);
    // A video packet's time stamp and where its payload is in the video stream (from start to end).
    struct PacketTime {
        uint64_t start = 0;
        uint64_t end = 0;
        double time = 0.0;
        bool taken = false;
    };

    // The packets after the file's start position of offset bytes from its end, to its end: the largest video time
    // stamp among them, or a negative number for none.
    [[nodiscard]] double FindLastVideoTime(long offset);
    // Moves the file to offset, its buffer emptied (the queues are left as they are); false when it cannot.
    [[nodiscard]] bool MoveFileTo(off_t offset);
    // The first pack header from offset on and the time (seconds from the first picture) of the first video time stamp
    // after it, both within SEEK_SCAN_BYTES; false when there are none there.
    [[nodiscard]] bool FindVideoTimeAt(off_t offset, off_t *packOffset, double *time);
    // A time stamp in seconds as seconds from the first picture (a stamp that wrapped past 2^33 counted on).
    [[nodiscard]] double FromFirstPicture(double stamp) const;
    // Adds a sound packet's payload to its queue: after a seek, from the first frame header of the first packet with a
    // time stamp on.
    void AppendSound(const Packet &packet);

    // Reads packets until one of stream wantedStream (or the end of the file), each into its queue.
    void ReadPackets(int wantedStream);

    // Reads the first packets for the time stamps, the streams and the formats.
    [[nodiscard]] OpenResult Probe();

    std::FILE *file = nullptr;
    off_t fileSize = 0;
    std::vector<uint8_t> buffer;
    off_t bufferPosition = 0;  // the file offset of buffer[0]
    size_t bufferStart = 0;  // the first byte not parsed yet
    size_t bufferEnd = 0;    // the end of the bytes read from the file
    bool fileEnded = false;
    // The streams played: the first video stream (0xE0 to 0xEF) and the first MPEG audio stream (0xC0 to 0xDF).
    int videoStream = -1;
    int audioStream = -1;
    ByteQueue video;
    ByteQueue audio;
    bool audioKept = false;
    // The video packets in the video's queue with a time stamp; whether the sound waits for a packet with a time stamp
    // (after a seek), and the time of its first byte in the queue.
    std::deque<PacketTime> videoTimes;
    bool soundWaitsForStamp = false;
    double soundResumeTime = -1.0;
    std::chrono::steady_clock::duration readingTime{};
    bool ended = false;
    AudioFormat audioFormat;
    VideoCodec videoCodec = VideoCodec::MPEG1;
    const char *unsupportedReason = "";
    double videoStartTime = 0.0;
    double audioStartTime = 0.0;
    double durationSeconds = 0.0;
};

}  // namespace xodk::media::video
