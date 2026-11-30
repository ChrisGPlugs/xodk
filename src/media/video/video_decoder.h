// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The video decoders behind one interface: XODK's MPEG video decoder (mpeg_video_decoder.cpp), MPEG-1 and MPEG-2.
// A decoder reads its stream's bytes from the program
// stream and gives pictures in display order, an interlaced frame's two fields woven into one picture.
//
// A decoder can write each picture straight into memory the GPU draws from (PictureStorageProvider), a row of
// macroblocks at a time while they are still in the processor's caches, so the picture needs no copy afterwards. Its
// reference pictures stay in its own cached memory, which motion compensation reads.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <xodk/media/video.hpp>

namespace xodk::media::video {

class ProgramStream;

// --- Writing pictures into GPU memory

// Memory a picture is written to as it is decoded: its Y, Cb and Cr planes (rows of pitches bytes, rows of them).
struct PictureStorage {
    std::array<uint8_t *, 3> planes{};
    std::array<uint32_t, 3> pitches{};
    std::array<uint32_t, 3> rows{};
    int identifier = -1;  // the provider's name for this storage
};

class PictureStorageProvider {
public:
    // Storage for the picture the decoder starts now (in decode order), its planes lumaWidth x lumaRows and half that
    // (whole macroblocks), other than heldIdentifier's (a picture the decoder has not given out yet; -1 for none);
    // false for none (the picture is then decoded into the decoder's memory only). Storage the decoder gave a picture
    // out in may be provided again once the provider is done with that picture.
    [[nodiscard]] virtual bool ProvideStorage(uint32_t lumaWidth, uint32_t lumaRows, int heldIdentifier, PictureStorage *storage) = 0;

protected:
    ~PictureStorageProvider() = default;
};

// --- Measuring

// Where decoding spent its time, in processor cycles (the time stamp counter), for a benchmark.
struct DecodeMeasurements {
    // The stages: finding the picture in the stream's bytes and copying it out, motion compensation, the inverse
    // transform with its output, writing finished rows out (to the decoder's memory and the GPU's), and reading the
    // file (the program stream's reading and splitting of packets, when the decoder asks for more bytes); the rest of
    // a picture's time is reading its codes (bits, variable-length codes, dequantisation).
    static constexpr size_t INPUT = 0;
    static constexpr size_t PREDICTION = 1;
    static constexpr size_t TRANSFORM = 2;
    static constexpr size_t OUTPUT = 3;
    static constexpr size_t READ = 4;
    static constexpr size_t STAGES = 5;
    // By picture type: intra, predicted, bidirectionally predicted.
    static constexpr size_t INTRA = 0;
    static constexpr size_t PREDICTIVE = 1;
    static constexpr size_t BIDIRECTIONAL = 2;
    static constexpr size_t TYPES = 3;

    std::array<uint32_t, TYPES> pictures{};
    std::array<uint64_t, TYPES> totalCycles{};
    std::array<std::array<uint64_t, STAGES>, TYPES> stageCycles{};
    // Blocks transformed and blocks with only a DC coefficient, macroblocks skipped, coded and intra.
    uint32_t transformedBlocks = 0;
    uint32_t constantBlocks = 0;
    uint32_t skippedMacroblocks = 0;
    uint32_t codedMacroblocks = 0;
    uint32_t intraMacroblocks = 0;
    // MPEG-2: field pictures, coded macroblocks predicted by each motion type (frame, field, 16 x 8, dual prime),
    // macroblocks with field DCT, intra macroblocks with concealment vectors, and intra macroblocks coded with Table B-15.
    static constexpr size_t MOTION_TYPES = 4;
    uint32_t fieldPictures = 0;
    std::array<uint32_t, MOTION_TYPES> predictedMacroblocks{};
    uint32_t fieldTransformMacroblocks = 0;
    uint32_t concealmentMacroblocks = 0;
    uint32_t tableOneMacroblocks = 0;
};

// --- The decoder

class VideoDecoder {
public:
    virtual ~VideoDecoder() = default;

    // Decodes the next picture in display order into frame (its planes are the decoder's, valid until the next call or
    // Rewind; or the storage's, when storageIdentifier is set to one); false at the end of the stream or on data it
    // cannot decode. storageIdentifier, when not null, is set to the storage the picture was written to, or -1.
    [[nodiscard]] virtual bool Decode(Frame *frame, int *storageIdentifier) = 0;

    // Back to the stream's start (after the program stream's own Rewind).
    virtual void Rewind() = 0;
    // Starts again where the program stream was moved to (after its SeekToTime): the reference pictures are forgotten,
    // pictures are skipped up to the first intra picture, and so are the bidirectional pictures after it that predict
    // from before it (an open group's); the first picture given out has the time of its time stamp, or
    // fallbackSeconds without one, and the pictures after it count on from there.
    virtual void Resynchronize(double fallbackSeconds) = 0;

    // Where pictures are written besides the decoder's own memory, from the next picture on; null for nowhere.
    virtual void SetStorageProvider(PictureStorageProvider *provider) = 0;

    // Starts or stops measuring (measuring costs a few percent); the measurements so far, and clearing them.
    virtual void SetMeasuring(bool measuring) = 0;
    [[nodiscard]] virtual const DecodeMeasurements &GetMeasurements() const = 0;
    virtual void ClearMeasurements() = 0;

    // The sequence header's picture size, frame rate and pixel aspect ratio (with MPEG-2's extensions).
    [[nodiscard]] virtual uint32_t GetWidth() const = 0;
    [[nodiscard]] virtual uint32_t GetHeight() const = 0;
    [[nodiscard]] virtual double GetFramesPerSecond() const = 0;
    [[nodiscard]] virtual double GetPixelAspectRatio() const = 0;

    // MPEG-1 or MPEG-2, and whether its frames may be interlaced (MPEG-2's progressive_sequence 0).
    [[nodiscard]] virtual VideoCodec GetCodec() const = 0;
    [[nodiscard]] virtual bool IsInterlaced() const = 0;
};

// The MPEG video decoder on stream's video bytes, its sequence header read; null when the stream has no sequence header
// the decoder can read (or no memory for its pictures).
[[nodiscard]] std::unique_ptr<VideoDecoder> CreateMPEGVideoDecoder(ProgramStream &stream);

// The decoder of a video Open opened (for tests and benchmarks).
[[nodiscard]] VideoDecoder &GetDecoder(Video &video);

}  // namespace xodk::media::video
