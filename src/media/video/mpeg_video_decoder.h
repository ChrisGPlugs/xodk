// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: Dominic Szablewski (https://phoboslab.org)
// SPDX-FileCopyrightText: 2026 XODK contributors

// XODK's MPEG video decoder (video_decoder.h), shared by its two files: mpeg_video_decoder.cpp (the input, the headers,
// the pictures and the strip they are rebuilt in, and MPEG-1's slices, macroblocks and blocks) and mpeg2_macroblocks.cpp
// (MPEG-2's slices, macroblocks, motion vectors, predictions and blocks). Its MPEG-1 parts are pl_mpeg's video decoder
// (third_party/pl_mpeg, MIT, LICENSES/MIT.txt; its author's copyright above), restructured for speed; its MPEG-2 parts
// are ISO/IEC 13818-2's decoding process (ITU-T H.262 §7.1 to §7.6), on the same machinery.

#pragma once

#include "media/video/picture_operations.h"
#include "media/video/program_stream.h"
#include "media/video/video_bit_reader.h"
#include "media/video/video_decoder.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace xodk::media::video {

// The planes: Y, Cb, Cr.
inline constexpr int PLANES = 3;

// A picture's planes in the decoder's memory, as pl_mpeg lays them out: whole macroblocks, each plane's pitch its
// width. Each plane has two rows and a line of slack after it, so a motion vector that points past the picture (which
// pl_mpeg's address check lets through by a row) reads memory of the decoder's.
class PictureMemory {
public:
    [[nodiscard]] bool Allocate(uint32_t lumaWidth, uint32_t lumaHeight);

    [[nodiscard]] bool IsAllocated() const
    {
        return bytes != nullptr;
    }

    std::array<uint8_t *, PLANES> planes{};

private:
    static constexpr size_t ALIGNMENT = 64;
    std::unique_ptr<uint8_t[]> bytes;
};

// A direction's motion in MPEG-1 (pl_mpeg's plm_video_motion_t): whether vectors are in whole pixels, f_code - 1,
// whether this macroblock has a vector, and the vector in half pixels.
struct Motion {
    bool fullPixel = false;
    int rangeBits = 0;
    bool isSet = false;
    int horizontal = 0;
    int vertical = 0;
};

// Picture types (11172-2 §2.4.3.4, 13818-2 Table 6-12).
inline constexpr int PICTURE_TYPE_INTRA = 1;
inline constexpr int PICTURE_TYPE_PREDICTIVE = 2;
inline constexpr int PICTURE_TYPE_BIDIRECTIONAL = 3;

// MPEG-2's picture_structure (13818-2 Table 6-14).
inline constexpr int TOP_FIELD = 1;
inline constexpr int BOTTOM_FIELD = 2;
inline constexpr int FRAME_PICTURE = 3;

// MPEG-2's predictions (Tables 6-17 and 6-18): frame, field (two in a frame picture, one in a field picture), 16 x 8
// (field pictures) and dual prime.
enum class MotionType : uint8_t {
    FRAME,
    FIELD,
    SIXTEEN_BY_EIGHT,
    DUAL_PRIME,
};

class MPEGVideoDecoder final : public VideoDecoder {
public:
    explicit MPEGVideoDecoder(ProgramStream &stream) : stream(stream) {}

    // Reads up to and including the first sequence header and its extensions; false without one (or without memory
    // for the pictures).
    [[nodiscard]] bool Start();

    bool Decode(Frame *frame, int *storageIdentifier) override;
    void Rewind() override;
    void Resynchronize(double fallbackSeconds) override;
    void SetStorageProvider(PictureStorageProvider *provider) override;
    void SetMeasuring(bool measuring) override;
    const DecodeMeasurements &GetMeasurements() const override;
    void ClearMeasurements() override;
    uint32_t GetWidth() const override;
    uint32_t GetHeight() const override;
    double GetFramesPerSecond() const override;
    double GetPixelAspectRatio() const override;
    VideoCodec GetCodec() const override;
    bool IsInterlaced() const override;

private:
    // A decoded frame waiting to be given out: its memory (null when it is only in GPU storage), its storage, how long
    // it is shown, in fields (2 a frame period), and its time stamp (seconds from the first picture; negative for none
    // or when it was not looked up).
    struct Output {
        const PictureMemory *memory = nullptr;
        PictureStorage storage;
        uint32_t fields = 2;
        double stamp = -1.0;
        int temporalReference = 0;
    };

    // Input (the stream's bytes).
    [[nodiscard]] const uint8_t *PeekStream(size_t wanted, size_t *available);
    [[nodiscard]] int ReadStartCode();
    void GatherUnit(bool picture);

    // Headers.
    [[nodiscard]] bool ReadSequenceHeader(bool first);
    void ReadSequenceLevelExtension(bool first);
    void ReadPictureLevelExtension();
    void ReadQuantiserMatrices(int count);
    void SetUpSizes();
    [[nodiscard]] bool AllocatePictures();

    // Pictures and what is in them.
    [[nodiscard]] bool DecodePicture(Output *output);
    [[nodiscard]] bool StartFrame(bool reference);
    void DecodeSlice(int slice);
    void DecodeMacroblock();
    void DecodeMotionVectors();
    [[nodiscard]] int DecodeMotionVector(int rangeBits, int motion);
    void PredictMacroblock();
    void PredictPlanes(const PictureMemory &reference, int horizontal, int vertical, bool average);
    // Intra is the macroblock's: a template, so the coefficient loop does not test it for every coefficient.
    template <bool Intra>
    void DecodeBlock(int block);
    void UseMacroblockRow(int row);
    void FlushStrip();
    void ScaleMatrix(bool intra);
    void FillFrame(const Output &output, Frame *frame);

    // MPEG-2's macroblock layer (mpeg2_macroblocks.cpp).
    void DecodeSliceMPEG2(int slice);
    void DecodeMacroblockMPEG2();
    void ReadMotionVectorsMPEG2(int direction);
    void ReadMotionVectorMPEG2(int vector, int direction, bool fieldVector, bool dualPrime);
    [[nodiscard]] int ReadVectorComponent(int fCode, int prediction);
    [[nodiscard]] int ReadDualPrimeDifference();
    void ResetPredictors();
    void PredictMacroblockMPEG2(bool fromForward, bool fromBackward);
    void PredictSkippedMPEG2();
    void PredictPart(const PictureMemory *reference, int referenceField, int destinationField, int destinationRow, int referenceRow, int lumaRows,
                     int horizontal, int vertical, bool average);
    [[nodiscard]] const PictureMemory *FieldReference(int field, bool forwardDirection) const;
    template <bool Intra, bool TableOne>
    void DecodeBlockMPEG2(int block, uint8_t *to, ptrdiff_t pitch);

    ProgramStream &stream;
    PictureStorageProvider *provider = nullptr;
    const PictureOperations *operations = &GetPictureOperations();

    // The unit being read: its bytes with BIT_READER_PADDING zero bytes after them, and the start code after it in
    // the stream when that was read already (-2 when not).
    std::vector<uint8_t> unit;
    BitReader reader;
    int nextStartCode = -2;

    // The sequence header and, for MPEG-2, its extensions: the sizes, frame rate, aspect ratio and matrices.
    bool mpeg2 = false;
    bool progressiveSequence = true;
    uint32_t width = 0;
    uint32_t height = 0;
    int aspectCode = 0;
    int frameRateCode = 0;
    int frameRateNumerator = 1;    // MPEG-2's frame_rate_extension_n + 1
    int frameRateDenominator = 1;  // and frame_rate_extension_d + 1
    uint32_t displayWidth = 0;     // MPEG-2's sequence display extension (0 without one)
    uint32_t displayHeight = 0;
    double framesPerSecond = 0.0;
    double pixelAspectRatio = 1.0;
    int macroblockColumns = 0;
    int macroblockRows = 0;
    int macroblockCount = 0;
    uint32_t lumaWidth = 0;
    uint32_t lumaHeight = 0;
    uint32_t chromaWidth = 0;
    std::array<uint8_t, 64> intraMatrix{};
    std::array<uint8_t, 64> nonIntraMatrix{};

    // The reference pictures and the newest of them (-1 before the first), how many there are; the memory of a
    // bidirectional picture decoded for the processor (allocated when one is first needed); the strip.
    std::array<PictureMemory, 2> references;
    int newestReference = -1;
    int referenceCount = 0;
    PictureMemory bidirectional;
    PictureMemory strip;

    // The reference picture decoded last and not given out yet; the fields given out so far.
    bool referencePending = false;
    Output pendingReference;
    uint64_t fieldsGiven = 0;
    // After Resynchronize: whether the next picture given out sets the time from its stamp (or from fallbackTime), and
    // whether bidirectional pictures are skipped until there are two references (an open group's after the cut).
    // closedGroup is the last group of pictures header's closed_gop; pictureStamp and frameStamp the time stamps of the
    // picture being decoded and of its frame's first field (looked up only while resynchronizing).
    bool resynchronizing = false;
    bool skipOpenBidirectional = false;
    double fallbackTime = 0.0;
    bool closedGroup = false;
    // groupStamp is the last time stamp seen in the group of pictures being read (negative for none) and
    // groupStampReference its picture's temporal_reference; frameTemporalReference is the frame's.
    double pictureStamp = -1.0;
    double frameStamp = -1.0;
    double groupStamp = -1.0;
    int groupStampReference = 0;
    int frameTemporalReference = 0;

    // The picture being decoded: its type, motion, where its rows go, the forward and backward references.
    int pictureType = 0;
    Motion forward;
    Motion backward;
    uint8_t *destination[PLANES] = {};
    PictureStorage storage;
    const PictureMemory *forwardReference = nullptr;
    const PictureMemory *backwardReference = nullptr;
    int stripRow = -1;

    // The frame being decoded (one frame picture, or two field pictures): its memory (null when it goes to GPU storage
    // only), which reference it becomes (-1 for none), whether its first field is decoded and waits for the second
    // (and which field that was), and the pitches of the strip's planes (twice the width for a field picture, whose
    // rows the strip holds a frame row apart).
    PictureMemory *frameMemory = nullptr;
    int frameTarget = -1;
    bool firstFieldDecoded = false;
    int firstFieldStructure = 0;
    bool secondField = false;
    std::array<uint32_t, PLANES> stripPitches{};

    // MPEG-2's picture coding extension (13818-2 §6.3.11): f_code[direction][horizontal, vertical], the intra DC's
    // precision (0 to 3 for 8 to 11 bits), picture_structure, and the flags.
    std::array<std::array<int, 2>, 2> fCodes{};
    int intraDcPrecision = 0;
    int pictureStructure = FRAME_PICTURE;
    bool topFieldFirst = false;
    bool framePredictionFrameTransform = true;
    bool concealmentMotionVectors = false;
    int quantiserScaleType = 0;
    bool intraTableOne = false;
    bool alternateScan = false;
    bool repeatFirstField = false;
    const uint8_t *scan = nullptr;

    // The slice and macroblock being decoded (pl_mpeg's names).
    int quantizerScale = 0;
    bool sliceBegin = false;
    int macroblockAddress = 0;
    int macroblockRow = 0;
    int macroblockColumn = 0;
    int macroblockType = 0;
    bool macroblockIntra = false;
    std::array<int, 3> dcPredictor{};

    // MPEG-2's macroblock: the rows and macroblocks of the picture (a field picture has half the frame's rows), the DC
    // predictors' reset value, the motion vector predictors PMV[vector][direction][horizontal, vertical], this
    // macroblock's vectors (vector'[r][s][t], in half pixels of luma; the third and fourth are dual prime's derived
    // ones), field selects, motion type and DCT type, and the directions of the last coded macroblock (a skipped one
    // in a B picture predicts as it did).
    int pictureMacroblockRows = 0;
    int pictureMacroblockCount = 0;
    int dcReset = 128;
    std::array<std::array<std::array<int, 2>, 2>, 2> predictors{};
    std::array<std::array<std::array<int, 2>, 2>, 4> vectors{};
    std::array<std::array<int, 2>, 2> fieldSelects{};
    MotionType motionType = MotionType::FRAME;
    bool fieldTransform = false;
    std::array<int, 2> dualPrimeDifference{};
    bool lastForward = false;
    bool lastBackward = false;

    // The coefficients of the block being decoded (row order, zero but for the positions in setPositions; MPEG-2's in
    // 16 bits), the quantiser matrices times the scale they were last worked out for, and the inverse transform's
    // output.
    alignas(16) std::array<int32_t, 64> coefficients{};
    alignas(16) std::array<int16_t, 64> shortCoefficients{};
    std::array<uint8_t, 65> setPositions{};
    std::array<std::array<int32_t, 64>, 2> scaledMatrices{};
    std::array<int, 2> scaledFor = {-1, -1};
    alignas(16) std::array<int16_t, 64> transformed{};

    // Measuring: the picture type the stages count for, and the cycles spent in GatherUnit and in the program stream's
    // reading (inside GatherUnit's) since the picture began.
    bool measuring = false;
    DecodeMeasurements measurements;
    size_t measuredType = 0;
    uint64_t inputCycles = 0;
    uint64_t readCycles = 0;
};

// The time stamp counter: processor cycles.
inline uint64_t ReadCycles()
{
    return __builtin_ia32_rdtsc();
}

}  // namespace xodk::media::video
