// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The MPEG program stream (program_stream.h): XODK's demultiplexer over the file, with each stream's bytes in a queue
// the video decoder and either audio decoder read. The pack and packet headers are as ISO/IEC 11172-1 §2.4.3 (MPEG-1
// systems) and ISO/IEC 13818-1 §2.5.3 and §2.4.3.6 (MPEG-2 program streams, ITU-T H.222.0) give them; a file may mix
// the two (ffmpeg's "mpeg" format puts MPEG-2 video into MPEG-1 packs). The sequence headers the probe reads are ISO/IEC
// 11172-2 §2.4.2.3 and 13818-2 §6.2.2; the audio frame header is ISO/IEC 11172-3 §2.4.1.3.
//
//   - A pack header is stepped over: MPEG-1's (its first bits '0010') is 12 bytes, MPEG-2's ('01') 14 bytes and the
//     stuffing its last 3 bits count.
//   - Every other system start code from 0xBB on begins a packet of 16-bit length: the system header, the program stream
//     map, padding, private streams and the elementary streams. Only the first video stream (0xE0 to 0xEF) and the
//     first MPEG audio stream (0xC0 to 0xDF) are read; private stream 1 (0xBD: AC-3, DTS, LPCM, subpictures) is looked
//     at only to say what is not played.
//   - An elementary stream's packet header is MPEG-2's when its first bits are '10' (flags, then the header data length,
//     the PTS in it), MPEG-1's otherwise (stuffing bytes, the buffer size, then a PTS, a PTS and a DTS, or 0x0F).

#include "media/video/program_stream.h"

#include <algorithm>
#include <array>
#include <cstdio>

namespace xodk::media::video {

namespace {

// System start codes (ISO/IEC 13818-1 Table 2-18): the pack header, the end code, and the streams from the system
// header (0xBB) on.
constexpr uint8_t PACK_START_CODE = 0xBA;
constexpr uint8_t PROGRAM_END_CODE = 0xB9;
constexpr uint8_t FIRST_PACKET_STREAM = 0xBB;
constexpr uint8_t PRIVATE_STREAM_1 = 0xBD;
constexpr uint8_t FIRST_AUDIO_STREAM = 0xC0;
constexpr uint8_t LAST_AUDIO_STREAM = 0xDF;
constexpr uint8_t FIRST_VIDEO_STREAM = 0xE0;
constexpr uint8_t LAST_VIDEO_STREAM = 0xEF;

// The video stream's start codes the probe looks for: a sequence header, an extension and a picture.
constexpr uint8_t SEQUENCE_HEADER_CODE = 0xB3;
constexpr uint8_t EXTENSION_START_CODE = 0xB5;
constexpr uint8_t PICTURE_START_CODE = 0x00;

// Extensions (ISO/IEC 13818-2 Table 6-2): the sequence extension and the sequence scalable extension.
constexpr uint8_t SEQUENCE_EXTENSION_IDENTIFIER = 1;
constexpr uint8_t SEQUENCE_SCALABLE_EXTENSION_IDENTIFIER = 5;
// chroma_format (Table 6-5): 4:2:0, the only one decoded.
constexpr uint8_t CHROMA_420 = 1;

// A pack header's first bits after the start code: '0010' for MPEG-1 systems, '01' for MPEG-2.
constexpr uint8_t MPEG1_PACK_MASK = 0xF0;
constexpr uint8_t MPEG1_PACK_BITS = 0x20;
constexpr uint8_t MPEG2_PACK_MASK = 0xC0;
constexpr uint8_t MPEG2_PACK_BITS = 0x40;
// The pack headers' sizes from the start code on (MPEG-2's before its stuffing).
constexpr size_t MPEG1_PACK_BYTES = 12;
constexpr size_t MPEG2_PACK_BYTES = 14;

// An elementary stream packet's header: MPEG-2's starts with '10'; its flags say a PTS follows. MPEG-1's has up to 16
// stuffing bytes, then perhaps '01' and the buffer size (2 bytes), then '0010' and a PTS, '0011' and a PTS and a DTS,
// or 0x0F for neither.
constexpr uint8_t MPEG2_PACKET_MASK = 0xC0;
constexpr uint8_t MPEG2_PACKET_BITS = 0x80;
constexpr uint8_t MPEG2_PTS_FLAG = 0x80;
constexpr size_t MPEG1_MOST_STUFFING = 16;

// Private stream 1's substreams (the first payload byte, as DVDs number them): AC-3 and DTS from 0x80, LPCM from 0xA0.
constexpr uint8_t FIRST_COMPRESSED_SUBSTREAM = 0x80;
constexpr uint8_t FIRST_LPCM_SUBSTREAM = 0xA0;
constexpr uint8_t LAST_LPCM_SUBSTREAM = 0xAF;

// Time stamps count a 90 kHz clock.
constexpr double TIME_STAMP_RATE = 90000.0;

// The file is read this much at a time; the buffer holds the largest packet (6 + 65535 bytes) and a read.
constexpr size_t READ_BYTES = 64 * 1024;
constexpr size_t LARGEST_PACKET = 6 + 65535;

// How far the probe reads: packets, and the bytes of each stream it keeps to look at.
constexpr int PROBE_PACKETS = 4096;
constexpr size_t PROBE_BYTES = 16 * 1024;

// The duration is found among the packets of the file's end: this much of it first, more while none has a time stamp.
constexpr long DURATION_FIRST_BYTES = 256 * 1024;
constexpr long DURATION_MOST_BYTES = 8 * 1024 * 1024;

// Seeking: the bytes looked through from a guessed offset for a pack and a video time stamp, the most guesses, the span
// of the file below which guessing stops, how far before the time asked for the guess aims, and how close below it a
// pack's time must be to end the search.
constexpr off_t SEEK_SCAN_BYTES = 1024 * 1024;
constexpr int SEEK_MOST_GUESSES = 10;
constexpr off_t SEEK_SMALLEST_SPAN = 64 * 1024;
constexpr double SEEK_AIM_BEFORE_SECONDS = 0.25;
constexpr double SEEK_CLOSE_SECONDS = 0.6;

// The time stamps' range: they count 33 bits of the 90 kHz clock, then wrap.
constexpr double TIME_STAMP_WRAP_SECONDS = 8589934592.0 / TIME_STAMP_RATE;

// A queue is moved down once this much of it was taken.
constexpr size_t COMPACT_BYTES = 64 * 1024;

// The sample rates of MPEG audio by version (MPEG-1, MPEG-2, MPEG-2.5) and rate index.
constexpr std::array<std::array<uint32_t, 3>, 3> SAMPLE_RATES = {{{44100, 48000, 32000}, {22050, 24000, 16000}, {11025, 12000, 8000}}};

bool IsVideoStream(int stream)
{
    return stream >= FIRST_VIDEO_STREAM && stream <= LAST_VIDEO_STREAM;
}

bool IsAudioStream(int stream)
{
    return stream >= FIRST_AUDIO_STREAM && stream <= LAST_AUDIO_STREAM;
}

// A 33-bit time stamp in its 5 bytes (the 4 bits before it, then 3, 15 and 15 bits with marker bits between), in
// seconds.
double ReadTimeStamp(const uint8_t *bytes)
{
    const uint64_t stamp = (static_cast<uint64_t>((bytes[0] >> 1) & 7) << 30) | (static_cast<uint64_t>(bytes[1]) << 22)
                           | (static_cast<uint64_t>(bytes[2] >> 1) << 15) | (static_cast<uint64_t>(bytes[3]) << 7) | (bytes[4] >> 1);
    return static_cast<double>(stamp) / TIME_STAMP_RATE;
}

// The position of the start code 00 00 01 code in bytes from start on, or bytes.size() when there is none.
size_t FindStartCode(const std::vector<uint8_t> &bytes, size_t start, uint8_t code)
{
    for (size_t index = start; index + 4 <= bytes.size(); index++) {
        if (bytes[index] == 0 && bytes[index + 1] == 0 && bytes[index + 2] == 1 && bytes[index + 3] == code)
            return index;
    }
    return bytes.size();
}

// Whether the 4 bytes at header are a valid MPEG audio frame header: an 11-bit sync word, then version, layer, bit rate
// and sample rate fields that are not reserved.
bool IsAudioFrameHeader(const uint8_t *header)
{
    if (header[0] != 0xFF || (header[1] & 0xE0) != 0xE0)
        return false;
    const uint32_t version = (header[1] >> 3) & 3;
    const uint32_t layer = (header[1] >> 1) & 3;
    const uint32_t bitRateIndex = header[2] >> 4;
    const uint32_t rateIndex = (header[2] >> 2) & 3;
    return version != 1 && layer != 0 && bitRateIndex != 15 && rateIndex != 3;
}

// The format in the first valid MPEG audio frame header among bytes, or NONE.
AudioFormat FindAudioFormat(const std::vector<uint8_t> &bytes)
{
    for (size_t index = 0; index + 4 <= bytes.size(); index++) {
        if (!IsAudioFrameHeader(&bytes[index]))
            continue;
        uint32_t version = (bytes[index + 1] >> 3) & 3;  // 3 MPEG-1, 2 MPEG-2, 0 MPEG-2.5
        uint32_t layer = (bytes[index + 1] >> 1) & 3;    // 3 Layer I, 2 Layer II, 1 Layer III
        uint32_t rateIndex = (bytes[index + 2] >> 2) & 3;
        uint32_t mode = bytes[index + 3] >> 6;  // 3 is one channel
        AudioFormat format;
        format.codec = layer == 3 ? AudioCodec::MP1 : (layer == 2 ? AudioCodec::MP2 : AudioCodec::MP3);
        format.mpeg1 = version == 3;
        format.sampleRate = SAMPLE_RATES[version == 3 ? 0 : (version == 2 ? 1 : 2)][rateIndex];
        format.channels = mode == 3 ? 1 : 2;
        return format;
    }
    return AudioFormat{};
}

}  // namespace

// --- Opening and closing

ProgramStream::~ProgramStream()
{
    if (file != nullptr)
        std::fclose(file);
}

OpenResult ProgramStream::Open(const char *path)
{
    file = std::fopen(path, "rb");
    if (file == nullptr)
        return OpenResult::CANNOT_OPEN;
    // The file must start with a pack header, of either systems layer.
    std::array<uint8_t, 5> start{};
    const bool packHeader = std::fread(start.data(), 1, start.size(), file) == start.size() && start[0] == 0 && start[1] == 0 && start[2] == 1
                            && start[3] == PACK_START_CODE
                            && ((start[4] & MPEG1_PACK_MASK) == MPEG1_PACK_BITS || (start[4] & MPEG2_PACK_MASK) == MPEG2_PACK_BITS);
    if (!packHeader || fseeko(file, 0, SEEK_END) != 0)
        return OpenResult::NOT_A_PROGRAM_STREAM;
    fileSize = ftello(file);
    if (fileSize < 0 || fseeko(file, 0, SEEK_SET) != 0)
        return OpenResult::NOT_A_PROGRAM_STREAM;
    buffer.resize(LARGEST_PACKET + READ_BYTES);

    OpenResult probed = Probe();
    if (probed != OpenResult::SUCCESS)
        return probed;
    // The duration is from the first video time stamp to the largest among the file's last packets.
    for (long offset = DURATION_FIRST_BYTES; offset <= DURATION_MOST_BYTES; offset *= 4) {
        const double last = FindLastVideoTime(offset);
        if (last >= 0.0) {
            durationSeconds = std::max(0.0, last - videoStartTime);
            break;
        }
    }
    Rewind();
    return OpenResult::SUCCESS;
}

OpenResult ProgramStream::Probe()
{
    std::vector<uint8_t> videoStart;
    std::vector<uint8_t> audioStart;
    bool videoTimeFound = false;
    bool audioTimeFound = false;
    bool privateSound = false;
    bool privateLPCM = false;
    Packet packet;
    for (int packetCount = 0; packetCount < PROBE_PACKETS && ReadPacket(&packet); packetCount++) {
        if (videoStream < 0 && IsVideoStream(packet.stream))
            videoStream = packet.stream;
        if (audioStream < 0 && IsAudioStream(packet.stream))
            audioStream = packet.stream;
        if (packet.stream == videoStream) {
            if (!videoTimeFound && packet.presentationTime >= 0.0) {
                videoStartTime = packet.presentationTime;
                videoTimeFound = true;
            }
            if (videoStart.size() < PROBE_BYTES)
                videoStart.insert(videoStart.end(), packet.payload, packet.payload + packet.length);
        } else if (packet.stream == audioStream) {
            if (!audioTimeFound && packet.presentationTime >= 0.0) {
                audioStartTime = packet.presentationTime;
                audioTimeFound = true;
            }
            if (audioStart.size() < PROBE_BYTES)
                audioStart.insert(audioStart.end(), packet.payload, packet.payload + packet.length);
        } else if (packet.stream == PRIVATE_STREAM_1 && packet.length > 0 && packet.payload[0] >= FIRST_COMPRESSED_SUBSTREAM) {
            privateSound = true;
            privateLPCM = privateLPCM || (packet.payload[0] >= FIRST_LPCM_SUBSTREAM && packet.payload[0] <= LAST_LPCM_SUBSTREAM);
        }
        if (videoTimeFound && audioTimeFound && videoStart.size() >= PROBE_BYTES && audioStart.size() >= PROBE_BYTES)
            break;
    }

    // MPEG-1 video has a sequence header and no extension before its first picture; MPEG-2 has its sequence extension
    // there, and perhaps others: a scalable extension says the stream is a layer of a scalable hierarchy.
    const size_t sequence = FindStartCode(videoStart, 0, SEQUENCE_HEADER_CODE);
    if (sequence == videoStart.size())
        return OpenResult::NO_VIDEO;
    const size_t picture = FindStartCode(videoStart, sequence, PICTURE_START_CODE);
    for (size_t extension = FindStartCode(videoStart, sequence, EXTENSION_START_CODE); extension + 6 <= picture;
         extension = FindStartCode(videoStart, extension + 4, EXTENSION_START_CODE)) {
        const uint8_t identifier = videoStart[extension + 4] >> 4;
        if (identifier == SEQUENCE_EXTENSION_IDENTIFIER) {
            videoCodec = VideoCodec::MPEG2;
            if (((videoStart[extension + 5] >> 1) & 3) != CHROMA_420) {
                unsupportedReason = "MPEG-2 video in 4:2:2 or 4:4:4 chroma (only 4:2:0 is decoded)";
                return OpenResult::MPEG2_NOT_SUPPORTED;
            }
        } else if (identifier == SEQUENCE_SCALABLE_EXTENSION_IDENTIFIER) {
            unsupportedReason = "scalable MPEG-2 video (only the main profile's single layer is decoded)";
            return OpenResult::MPEG2_NOT_SUPPORTED;
        }
    }

    audioFormat = FindAudioFormat(audioStart);
    if (audioFormat.codec == AudioCodec::NONE && privateSound) {
        unsupportedReason = privateLPCM ? "LPCM sound (only MPEG audio, MP1, MP2 and MP3, is played)"
                                        : "AC-3 or DTS sound (only MPEG audio, MP1, MP2 and MP3, is played)";
        return OpenResult::MPEG2_NOT_SUPPORTED;
    }
    if (audioFormat.codec == AudioCodec::NONE || !audioTimeFound)
        audioStartTime = videoStartTime;
    return OpenResult::SUCCESS;
}

// --- Reading packets

size_t ProgramStream::FillBuffer(size_t count)
{
    if (bufferEnd - bufferStart >= count || fileEnded)
        return bufferEnd - bufferStart;
    std::copy(buffer.begin() + static_cast<std::ptrdiff_t>(bufferStart), buffer.begin() + static_cast<std::ptrdiff_t>(bufferEnd), buffer.begin());
    bufferPosition += static_cast<off_t>(bufferStart);
    bufferEnd -= bufferStart;
    bufferStart = 0;
    while (bufferEnd < count && !fileEnded) {
        const size_t room = std::min(READ_BYTES, buffer.size() - bufferEnd);
        const size_t read = std::fread(buffer.data() + bufferEnd, 1, room, file);
        bufferEnd += read;
        if (read < room)
            fileEnded = true;
    }
    return bufferEnd - bufferStart;
}

bool ProgramStream::ReadPacket(Packet *packet)
{
    for (;;) {
        // The next start code: 00 00 01 and a system start code.
        if (FillBuffer(4) < 4)
            return false;
        const uint8_t *bytes = buffer.data() + bufferStart;
        if (bytes[0] != 0 || bytes[1] != 0 || bytes[2] != 1 || bytes[3] < PROGRAM_END_CODE) {
            bufferStart++;
            continue;
        }
        const uint8_t code = bytes[3];
        if (code == PROGRAM_END_CODE) {
            bufferStart += 4;
            continue;
        }
        if (code == PACK_START_CODE) {
            const size_t available = FillBuffer(MPEG2_PACK_BYTES);
            bytes = buffer.data() + bufferStart;
            if (available < 5)
                return false;
            if ((bytes[4] & MPEG2_PACK_MASK) == MPEG2_PACK_BITS) {
                if (available < MPEG2_PACK_BYTES)
                    return false;
                bufferStart += MPEG2_PACK_BYTES + (bytes[13] & 7);
            } else {
                bufferStart += MPEG1_PACK_BYTES;
            }
            continue;
        }
        if (code < FIRST_PACKET_STREAM) {
            bufferStart++;
            continue;
        }

        // A packet: its length, then (for an elementary stream) its header and payload. A packet the file ends inside
        // is cut at the end.
        if (FillBuffer(6) < 6)
            return false;
        bytes = buffer.data() + bufferStart;
        const size_t length = static_cast<size_t>(bytes[4]) << 8 | bytes[5];
        const size_t available = std::min(FillBuffer(6 + length) - 6, length);
        bytes = buffer.data() + bufferStart + 6;
        bufferStart += 6 + available;
        if (!IsVideoStream(code) && !IsAudioStream(code) && code != PRIVATE_STREAM_1)
            continue;
        size_t header = 0;
        double presentationTime = -1.0;
        if (available >= 3 && (bytes[0] & MPEG2_PACKET_MASK) == MPEG2_PACKET_BITS) {
            header = 3 + static_cast<size_t>(bytes[2]);
            if ((bytes[1] & MPEG2_PTS_FLAG) != 0 && available >= 8)
                presentationTime = ReadTimeStamp(bytes + 3);
        } else {
            while (header < available && header < MPEG1_MOST_STUFFING && bytes[header] == 0xFF)
                header++;
            if (header < available && (bytes[header] & 0xC0) == 0x40)
                header += 2;
            if (header + 5 <= available && ((bytes[header] & 0xF0) == 0x20 || (bytes[header] & 0xF0) == 0x30)) {
                presentationTime = ReadTimeStamp(bytes + header);
                header += (bytes[header] & 0xF0) == 0x30 ? 10 : 5;
            } else if (header < available && bytes[header] == 0x0F) {
                header++;
            } else {
                // Not a packet header either systems layer has.
                continue;
            }
        }
        if (header > available)
            continue;
        packet->stream = code;
        packet->payload = bytes + header;
        packet->length = available - header;
        packet->presentationTime = presentationTime;
        return true;
    }
}

double ProgramStream::FindLastVideoTime(long offset)
{
    // fseeko and ftello take 64-bit offsets, so files over 2 GB find their end (long is 32 bits).
    if (fseeko(file, 0, SEEK_END) != 0)
        return -1.0;
    const off_t size = ftello(file);
    if (size < 0 || !MoveFileTo(std::max<off_t>(0, size - offset)))
        return -1.0;
    // From the first pack header on, so that packets are read from their starts.
    for (;;) {
        if (FillBuffer(4) < 4)
            return -1.0;
        const uint8_t *bytes = buffer.data() + bufferStart;
        if (bytes[0] == 0 && bytes[1] == 0 && bytes[2] == 1 && bytes[3] == PACK_START_CODE)
            break;
        bufferStart++;
    }
    double last = -1.0;
    Packet packet;
    while (ReadPacket(&packet)) {
        if (packet.stream == videoStream && packet.presentationTime > last)
            last = packet.presentationTime;
    }
    return last;
}

void ProgramStream::ReadPackets(int wantedStream)
{
    auto started = std::chrono::steady_clock::now();
    Packet packet;
    bool found = false;
    while (!found && ReadPacket(&packet)) {
        if (packet.stream == videoStream) {
            const uint64_t end = video.dropped + video.bytes.size();
            if (packet.presentationTime >= 0.0)
                videoTimes.push_back(PacketTime{end, end + packet.length, FromFirstPicture(packet.presentationTime), false});
            video.Append(packet.payload, packet.length);
        } else if (packet.stream == audioStream && audioKept) {
            AppendSound(packet);
        }
        found = packet.stream == wantedStream;
    }
    if (!found)
        ended = true;
    readingTime += std::chrono::steady_clock::now() - started;
}

// --- The queues

void ProgramStream::ByteQueue::Append(const uint8_t *data, size_t length)
{
    bytes.insert(bytes.end(), data, data + length);
}

void ProgramStream::ByteQueue::Consume(size_t length)
{
    read = std::min(read + length, bytes.size());
    if (read >= COMPACT_BYTES && read * 2 >= bytes.size()) {
        bytes.erase(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(read));
        dropped += read;
        read = 0;
    }
}

void ProgramStream::ByteQueue::Clear()
{
    bytes.clear();
    read = 0;
    dropped = 0;
}

size_t ProgramStream::ByteQueue::GetAvailable() const
{
    return bytes.size() - read;
}

// --- Reading the streams

const uint8_t *ProgramStream::PeekVideo(size_t wanted, size_t *available)
{
    while (video.GetAvailable() < wanted && !ended)
        ReadPackets(videoStream);
    *available = video.GetAvailable();
    return video.bytes.data() + video.read;
}

void ProgramStream::ConsumeVideo(size_t bytes)
{
    video.Consume(bytes);
    const uint64_t position = GetVideoPosition();
    while (!videoTimes.empty() && videoTimes.front().end <= position)
        videoTimes.pop_front();
}

void ProgramStream::SetAudioKept(bool kept)
{
    audioKept = kept;
    if (!kept)
        audio.Clear();
}

const uint8_t *ProgramStream::PeekAudio(size_t wanted, size_t *available)
{
    while (audioKept && HasAudio() && audio.GetAvailable() < wanted && !ended)
        ReadPackets(audioStream);
    *available = audio.GetAvailable();
    return audio.bytes.data() + audio.read;
}

void ProgramStream::ConsumeAudio(size_t bytes)
{
    audio.Consume(bytes);
}

bool ProgramStream::HasAudioEnded() const
{
    return ended && audio.GetAvailable() == 0;
}

std::chrono::steady_clock::duration ProgramStream::GetReadingTime() const
{
    return readingTime;
}

void ProgramStream::Rewind()
{
    static_cast<void>(MoveFileTo(0));
    video.Clear();
    audio.Clear();
    videoTimes.clear();
    ended = false;
    soundWaitsForStamp = false;
    soundResumeTime = FromFirstPicture(audioStartTime);
}

// --- Seeking

bool ProgramStream::MoveFileTo(off_t offset)
{
    bufferStart = 0;
    bufferEnd = 0;
    bufferPosition = offset;
    fileEnded = false;
    return fseeko(file, offset, SEEK_SET) == 0;
}

double ProgramStream::FromFirstPicture(double stamp) const
{
    const double seconds = stamp - videoStartTime;
    return seconds < -TIME_STAMP_WRAP_SECONDS / 2.0 ? seconds + TIME_STAMP_WRAP_SECONDS : seconds;
}

bool ProgramStream::FindVideoTimeAt(off_t offset, off_t *packOffset, double *time)
{
    if (!MoveFileTo(offset))
        return false;
    for (;;) {
        if (FillBuffer(4) < 4 || bufferPosition + static_cast<off_t>(bufferStart) - offset > SEEK_SCAN_BYTES)
            return false;
        const uint8_t *bytes = buffer.data() + bufferStart;
        if (bytes[0] == 0 && bytes[1] == 0 && bytes[2] == 1 && bytes[3] == PACK_START_CODE)
            break;
        bufferStart++;
    }
    *packOffset = bufferPosition + static_cast<off_t>(bufferStart);
    Packet packet;
    while (ReadPacket(&packet)) {
        if (packet.stream == videoStream && packet.presentationTime >= 0.0) {
            *time = FromFirstPicture(packet.presentationTime);
            return true;
        }
        if (bufferPosition + static_cast<off_t>(bufferStart) - *packOffset > SEEK_SCAN_BYTES)
            return false;
    }
    return false;
}

bool ProgramStream::SeekToTime(double seconds, double *landedSeconds)
{
    *landedSeconds = 0.0;
    if (seconds <= 0.0 || durationSeconds <= 0.0 || fileSize <= 0) {
        Rewind();
        return true;
    }
    seconds = std::min(seconds, durationSeconds);
    // The search keeps a pack at or before the time (low) and one after it (high, at first the file's end); each guess
    // is where the time would be if the bytes between them were spread evenly over their times.
    off_t low = 0;
    double lowTime = 0.0;
    off_t high = fileSize;
    double highTime = durationSeconds;
    off_t chosen = 0;
    double chosenTime = 0.0;
    for (int guess = 0; guess < SEEK_MOST_GUESSES && high - low > SEEK_SMALLEST_SPAN; guess++) {
        const double span = highTime - lowTime;
        const double fraction = span > 0.0 ? std::clamp((seconds - SEEK_AIM_BEFORE_SECONDS - lowTime) / span, 0.0, 1.0) : 0.5;
        const off_t offset = std::min(low + static_cast<off_t>(static_cast<double>(high - low) * fraction), high - SEEK_SMALLEST_SPAN / 2);
        off_t pack = 0;
        double time = 0.0;
        if (!FindVideoTimeAt(offset, &pack, &time) || pack >= high) {
            // No video time stamp between the guess and high: the time is before the guess.
            high = offset;
            continue;
        }
        if (time > seconds) {
            high = pack;
            highTime = time;
            continue;
        }
        if (pack <= low && guess > 0)
            break;
        low = pack;
        lowTime = time;
        chosen = pack;
        chosenTime = time;
        if (seconds - time <= SEEK_CLOSE_SECONDS)
            break;
    }
    if (!MoveFileTo(chosen)) {
        Rewind();
        return false;
    }
    video.Clear();
    audio.Clear();
    videoTimes.clear();
    ended = false;
    soundWaitsForStamp = true;
    soundResumeTime = -1.0;
    *landedSeconds = chosenTime;
    return true;
}

uint64_t ProgramStream::GetVideoPosition() const
{
    return video.dropped + video.read;
}

double ProgramStream::TakePictureTime(uint64_t position)
{
    for (PacketTime &packet : videoTimes) {
        if (packet.start > position)
            break;
        if (position < packet.end) {
            if (packet.taken)
                return -1.0;
            packet.taken = true;
            return packet.time;
        }
    }
    return -1.0;
}

void ProgramStream::AppendSound(const Packet &packet)
{
    if (!soundWaitsForStamp) {
        audio.Append(packet.payload, packet.length);
        return;
    }
    if (packet.presentationTime < 0.0)
        return;
    // The time stamp is the first frame's that begins in the packet: the bytes before it are the end of a frame whose
    // start is gone.
    for (size_t index = 0; index + 4 <= packet.length; index++) {
        if (!IsAudioFrameHeader(packet.payload + index))
            continue;
        soundWaitsForStamp = false;
        soundResumeTime = FromFirstPicture(packet.presentationTime);
        audio.Append(packet.payload + index, packet.length - index);
        return;
    }
}

bool ProgramStream::FindSoundResumeTime(double *seconds)
{
    size_t available = 0;
    static_cast<void>(PeekAudio(1, &available));
    *seconds = soundResumeTime;
    return available > 0;
}

// --- What the probe found

bool ProgramStream::HasAudio() const
{
    return audioFormat.codec != AudioCodec::NONE;
}

const AudioFormat &ProgramStream::GetAudioFormat() const
{
    return audioFormat;
}

VideoCodec ProgramStream::GetVideoCodec() const
{
    return videoCodec;
}

double ProgramStream::GetVideoStartTime() const
{
    return videoStartTime;
}

double ProgramStream::GetAudioStartTime() const
{
    return audioStartTime;
}

double ProgramStream::GetDurationSeconds() const
{
    return durationSeconds;
}

const char *ProgramStream::GetUnsupportedReason() const
{
    return unsupportedReason;
}

}  // namespace xodk::media::video
