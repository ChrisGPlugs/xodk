// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: Dominic Szablewski (https://phoboslab.org)
// SPDX-FileCopyrightText: 2026 XODK contributors

// XODK's MPEG video decoder (video_decoder.h, mpeg_video_decoder.h): MPEG-1 video (ISO/IEC 11172-2) and MPEG-2 video
// (ISO/IEC 13818-2, ITU-T H.262: main profile, 4:2:0, frame and field pictures). This file holds the input, the headers,
// the pictures and the strip they are rebuilt in, and MPEG-1's slices, macroblocks and blocks; MPEG-2's are in
// mpeg2_macroblocks.cpp. The MPEG-1 parsing and reconstruction are pl_mpeg's video decoder (third_party/pl_mpeg, MIT,
// LICENSES/MIT.txt; its author's copyright above), restructured for speed: every MPEG-1 picture it gives is pl_mpeg's,
// byte for byte (tests/video_decoder_host checks it on every clip), invalid codes in damaged streams aside.
//
//   - Input: a picture's bytes (up to the next picture, group or sequence start code) are copied out of the program
//     stream's queue with zero bytes after them, and read through BitReader (a 32-bit window loaded per read, no
//     bounds checks), its codes looked up in tables (video_code_tables.h) instead of walked bit by bit.
//   - Macroblocks are rebuilt in a strip of one macroblock row (16 luma rows, 8 of each chroma plane; a field picture's
//     rows a frame row apart) that stays in the processor's caches; each finished row is streamed out (non-temporal
//     stores) to the reference picture it will be predicted from (cached memory) and to the GPU storage it is drawn
//     from (write-combined). A bidirectionally predicted picture, never a reference, goes to the GPU storage only when
//     there is one.
//   - Coefficients are dequantised as they are read, into a block kept zero between blocks (the coefficients set are
//     cleared after use); the inverse transform skips the columns and rows that are zero. Prediction, the transform's
//     output and the copies are picture_operations.h's (MMX and SSE on the Pentium III).
//
// The reference pictures are the two most recent intra or predicted frames; a new one replaces the older. An MPEG-2
// frame may come as two field pictures, decoded into the same frame's rows (the second may predict from the first).
// Frames come out in display order: a bidirectional one as soon as it is decoded, a reference one when the next
// reference one is (or at the end of the stream).

#include "media/video/mpeg_video_decoder.h"

#include "media/video/video_code_tables.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <new>

namespace xodk::media::video {

namespace {

// Start codes (§2.4.4, 13818-2 Table 6-1).
constexpr int PICTURE_START_CODE = 0x00;
constexpr int SLICE_START_CODE_FIRST = 0x01;
constexpr int SLICE_START_CODE_LAST = 0xAF;
constexpr int USER_DATA_START_CODE = 0xB2;
constexpr int SEQUENCE_HEADER_CODE = 0xB3;
constexpr int GROUP_START_CODE = 0xB8;
constexpr int EXTENSION_START_CODE = 0xB5;

// MPEG-2's extensions (13818-2 Table 6-2).
constexpr int SEQUENCE_EXTENSION = 1;
constexpr int SEQUENCE_DISPLAY_EXTENSION = 2;
constexpr int QUANT_MATRIX_EXTENSION = 3;
constexpr int PICTURE_CODING_EXTENSION = 8;

// The pixel aspect ratios and frame rates of the sequence header's codes (pl_mpeg's tables; MPEG-2's frame rates are
// the same codes').
constexpr std::array<float, 14> PIXEL_ASPECT_RATIOS = {1.0000f, 0.6735f, 0.7031f, 0.7615f, 0.8055f, 0.8437f, 0.8935f,
                                                       0.9157f, 0.9815f, 1.0255f, 1.0695f, 1.0950f, 1.1575f, 1.2051f};
constexpr std::array<double, 16> FRAME_RATES = {0.000, 23.976, 24.000, 25.000, 29.970, 30.000, 50.000, 59.940,
                                                60.000, 0.000,  0.000,  0.000,  0.000,  0.000,  0.000,  0.000};

// MPEG-2's display aspect ratios (width over height) by aspect_ratio_information (13818-2 Table 6-3): 1 is square
// pixels, 2 to 4 are 4:3, 16:9 and 2.21:1.
constexpr std::array<double, 5> DISPLAY_ASPECT_RATIOS = {0.0, 0.0, 4.0 / 3.0, 16.0 / 9.0, 2.21};

// How many bytes the input looks at a time while it scans for a start code.
constexpr size_t SCAN_BYTES = 16 * 1024;

// The DC predictors' value at the start of a slice and after a skipped or non-intra macroblock (1024 / 8).
constexpr int DC_PREDICTOR_RESET = 128;

bool IsSliceStartCode(int code)
{
    return code >= SLICE_START_CODE_FIRST && code <= SLICE_START_CODE_LAST;
}

// A unit of the stream ends at a start code that is none of its own: a slice, user data or an extension.
bool EndsUnit(int code)
{
    return !IsSliceStartCode(code) && code != USER_DATA_START_CODE && code != EXTENSION_START_CODE;
}

}  // namespace

// --- Picture memory

bool PictureMemory::Allocate(uint32_t lumaWidth, uint32_t lumaHeight)
{
    const std::array<size_t, PLANES> sizes = {static_cast<size_t>(lumaWidth) * lumaHeight, static_cast<size_t>(lumaWidth / 2) * (lumaHeight / 2),
                                              static_cast<size_t>(lumaWidth / 2) * (lumaHeight / 2)};
    const std::array<size_t, PLANES> slack = {lumaWidth * 2 + 64u, lumaWidth + 64u, lumaWidth + 64u};
    size_t total = 0;
    for (int plane = 0; plane < PLANES; plane++)
        total += sizes[plane] + slack[plane];
    bytes.reset(new (std::nothrow) uint8_t[total + ALIGNMENT * (PLANES + 1)]);
    if (bytes == nullptr)
        return false;
    auto *next = reinterpret_cast<uint8_t *>((reinterpret_cast<uintptr_t>(bytes.get()) + ALIGNMENT - 1) & ~uintptr_t{ALIGNMENT - 1});
    std::memset(next, 0, total);
    for (int plane = 0; plane < PLANES; plane++) {
        planes[plane] = next;
        next += (sizes[plane] + slack[plane] + ALIGNMENT - 1) / ALIGNMENT * ALIGNMENT;
    }
    return true;
}

// --- Input

// The program stream's video bytes (ProgramStream::PeekVideo), the time it spends reading the file counted.
const uint8_t *MPEGVideoDecoder::PeekStream(size_t wanted, size_t *available)
{
    if (!measuring)
        return stream.PeekVideo(wanted, available);
    const uint64_t started = ReadCycles();
    const uint8_t *bytes = stream.PeekVideo(wanted, available);
    readCycles += ReadCycles() - started;
    return bytes;
}

// Moves past the next start code in the stream (or takes the one GatherUnit stopped at) and returns its code, or -1
// at the end of the stream.
int MPEGVideoDecoder::ReadStartCode()
{
    if (nextStartCode != -2) {
        int code = nextStartCode;
        nextStartCode = -2;
        return code;
    }
    for (;;) {
        size_t available = 0;
        const uint8_t *bytes = PeekStream(SCAN_BYTES, &available);
        if (available < 4) {
            stream.ConsumeVideo(available);
            return -1;
        }
        for (size_t index = 0; index + 3 < available; index++) {
            if (bytes[index] == 0 && bytes[index + 1] == 0 && bytes[index + 2] == 1) {
                int code = bytes[index + 3];
                stream.ConsumeVideo(index + 4);
                return code;
            }
        }
        // A start code may begin in the last three bytes.
        stream.ConsumeVideo(available - 3);
    }
}

// Copies the bytes after the start code just read, up to the next start code that ends the unit (any start code for a
// header, one that is not a slice, user data or an extension for a picture), into unit, and takes that start code too
// (nextStartCode). The cycles it took go to inputCycles.
void MPEGVideoDecoder::GatherUnit(bool picture)
{
    const uint64_t started = measuring ? ReadCycles() : 0;
    size_t scanned = 0;
    size_t end = 0;
    size_t taken = 0;
    const uint8_t *bytes = nullptr;
    for (;;) {
        size_t available = 0;
        bytes = PeekStream(scanned + SCAN_BYTES, &available);
        // A start code at index has 1 at index + 2: when the byte there is above 1, none starts at index, index + 1
        // or index + 2.
        size_t index = scanned;
        bool found = false;
        while (index + 3 < available) {
            const uint8_t third = bytes[index + 2];
            if (third > 1) {
                index += 3;
                continue;
            }
            if (third == 1 && bytes[index] == 0 && bytes[index + 1] == 0 && (!picture || EndsUnit(bytes[index + 3]))) {
                found = true;
                break;
            }
            index++;
        }
        if (found) {
            end = index;
            taken = index + 4;
            nextStartCode = bytes[index + 3];
            break;
        }
        // The stream has ended: the unit is what is left of it.
        if (available < scanned + SCAN_BYTES) {
            end = available;
            taken = available;
            nextStartCode = -1;
            break;
        }
        scanned = index;
    }
    unit.assign(bytes, bytes + end);
    unit.resize(unit.size() + BIT_READER_PADDING, 0);
    reader = BitReader(unit.data(), end);
    stream.ConsumeVideo(taken);
    if (measuring)
        inputCycles += ReadCycles() - started;
}

// --- Headers

// The sequence header (§2.4.2.3, 13818-2 §6.2.2.1) in unit, as pl_mpeg reads it; a later one may change the quantiser
// matrices only (and resets MPEG-2's quant matrix extension's).
bool MPEGVideoDecoder::ReadSequenceHeader(bool first)
{
    const uint32_t headerWidth = reader.Read(12);
    const uint32_t headerHeight = reader.Read(12);
    if (headerWidth == 0 || headerHeight == 0)
        return false;
    const int headerAspect = static_cast<int>(reader.Read(4));
    const int headerRate = static_cast<int>(reader.Read(4));
    // The bit rate, a marker bit, the buffer size and the constrained parameters flag.
    reader.Skip(18 + 1 + 10 + 1);
    if (reader.ReadBit()) {
        for (int index = 0; index < 64; index++)
            intraMatrix[ZIG_ZAG[index]] = static_cast<uint8_t>(reader.Read(8));
    } else {
        intraMatrix = DEFAULT_INTRA_MATRIX;
    }
    if (reader.ReadBit()) {
        for (int index = 0; index < 64; index++)
            nonIntraMatrix[ZIG_ZAG[index]] = static_cast<uint8_t>(reader.Read(8));
    } else {
        nonIntraMatrix = DEFAULT_NON_INTRA_MATRIX;
    }
    scaledFor = {-1, -1};
    if (!first)
        return true;
    width = headerWidth;
    height = headerHeight;
    aspectCode = headerAspect;
    frameRateCode = headerRate;
    return true;
}

// An extension after the sequence header (13818-2 §6.2.2.3 and §6.2.2.4), its start code just read: the sequence
// extension (which makes the stream MPEG-2's) and the sequence display extension. A later sequence's may not change
// the sizes; the others are not used.
void MPEGVideoDecoder::ReadSequenceLevelExtension(bool first)
{
    const int identifier = static_cast<int>(reader.Read(4));
    if (identifier == SEQUENCE_EXTENSION) {
        // profile_and_level_indication, then progressive_sequence and chroma_format (Program stream's probe refused all
        // but 4:2:0).
        reader.Skip(8);
        const bool progressive = reader.ReadBit();
        reader.Skip(2);
        const uint32_t widthExtension = reader.Read(2);
        const uint32_t heightExtension = reader.Read(2);
        // The bit rate's and the buffer size's extensions with a marker bit between, low_delay.
        reader.Skip(12 + 1 + 8 + 1);
        const int numerator = static_cast<int>(reader.Read(2)) + 1;
        const int denominator = static_cast<int>(reader.Read(5)) + 1;
        if (!first)
            return;
        mpeg2 = true;
        progressiveSequence = progressive;
        width |= widthExtension << 12;
        height |= heightExtension << 12;
        frameRateNumerator = numerator;
        frameRateDenominator = denominator;
        return;
    }
    if (identifier == SEQUENCE_DISPLAY_EXTENSION && first) {
        // video_format, then the colour description when its flag says it is there.
        reader.Skip(3);
        if (reader.ReadBit())
            reader.Skip(24);
        displayWidth = reader.Read(14);
        reader.Skip(1);
        displayHeight = reader.Read(14);
    }
}

// The quant matrix extension's (13818-2 §6.2.3.2) count matrices, each after its load flag: the intra and non-intra
// ones are used; the chroma ones (4:2:2 and 4:4:4 only) are read past.
void MPEGVideoDecoder::ReadQuantiserMatrices(int count)
{
    for (int matrix = 0; matrix < count; matrix++) {
        if (!reader.ReadBit())
            continue;
        std::array<uint8_t, 64> *loaded = matrix == 0 ? &intraMatrix : (matrix == 1 ? &nonIntraMatrix : nullptr);
        for (int index = 0; index < 64; index++) {
            const auto value = static_cast<uint8_t>(reader.Read(8));
            if (loaded != nullptr)
                (*loaded)[ZIG_ZAG[index]] = value;
        }
    }
    scaledFor = {-1, -1};
}

// An extension after the picture header (13818-2 §6.2.3.1 and §6.2.3.2), its start code just read: the picture coding
// extension and the quant matrix extension. The display, scalable and other extensions do not change the decoding.
void MPEGVideoDecoder::ReadPictureLevelExtension()
{
    const int identifier = static_cast<int>(reader.Read(4));
    if (identifier == QUANT_MATRIX_EXTENSION) {
        ReadQuantiserMatrices(4);
        return;
    }
    if (identifier != PICTURE_CODING_EXTENSION)
        return;
    for (auto &direction : fCodes) {
        for (int &code : direction)
            code = static_cast<int>(reader.Read(4));
    }
    intraDcPrecision = static_cast<int>(reader.Read(2));
    pictureStructure = static_cast<int>(reader.Read(2));
    // A reserved structure is taken for a frame picture.
    if (pictureStructure == 0)
        pictureStructure = FRAME_PICTURE;
    topFieldFirst = reader.ReadBit();
    framePredictionFrameTransform = reader.ReadBit();
    concealmentMotionVectors = reader.ReadBit();
    quantiserScaleType = reader.ReadBit() ? 1 : 0;
    intraTableOne = reader.ReadBit();
    alternateScan = reader.ReadBit();
    repeatFirstField = reader.ReadBit();
    // chroma_420_type, progressive_frame and the composite display fields do not change the decoding.
}

// The frame rate, the pixel aspect ratio and the sizes in macroblocks, once the first sequence header and its
// extensions are read.
void MPEGVideoDecoder::SetUpSizes()
{
    framesPerSecond = FRAME_RATES[static_cast<size_t>(frameRateCode)] * frameRateNumerator / frameRateDenominator;
    if (!mpeg2) {
        pixelAspectRatio = PIXEL_ASPECT_RATIOS[static_cast<size_t>(std::clamp(aspectCode - 1, 0, static_cast<int>(PIXEL_ASPECT_RATIOS.size()) - 1))];
    } else if (aspectCode >= 2 && aspectCode < static_cast<int>(DISPLAY_ASPECT_RATIOS.size())) {
        // A display aspect ratio: the pixels' shape is the display's over the picture's (or the display size's).
        const double shownWidth = displayWidth > 0 ? displayWidth : width;
        const double shownHeight = displayHeight > 0 ? displayHeight : height;
        pixelAspectRatio = DISPLAY_ASPECT_RATIOS[static_cast<size_t>(aspectCode)] * shownHeight / shownWidth;
    } else {
        pixelAspectRatio = 1.0;
    }
    macroblockColumns = static_cast<int>((width + 15) / 16);
    // An interlaced sequence's frames are whole pairs of field macroblock rows (13818-2 §6.3.3).
    macroblockRows = progressiveSequence ? static_cast<int>((height + 15) / 16) : 2 * static_cast<int>((height + 31) / 32);
    macroblockCount = macroblockColumns * macroblockRows;
    lumaWidth = static_cast<uint32_t>(macroblockColumns) * 16;
    lumaHeight = static_cast<uint32_t>(macroblockRows) * 16;
    chromaWidth = lumaWidth / 2;
}

// The reference pictures, and the strip: 32 rows, so that a field picture's 16 rows fit a frame row apart.
bool MPEGVideoDecoder::AllocatePictures()
{
    return references[0].Allocate(lumaWidth, lumaHeight) && references[1].Allocate(lumaWidth, lumaHeight) && strip.Allocate(lumaWidth, 32);
}

bool MPEGVideoDecoder::Start()
{
    for (;;) {
        int code = ReadStartCode();
        if (code == -1)
            return false;
        if (code != SEQUENCE_HEADER_CODE)
            continue;
        GatherUnit(false);
        if (!ReadSequenceHeader(true))
            return false;
        break;
    }
    // MPEG-2's sequence extension and display extension follow the header, perhaps with user data.
    while (nextStartCode == EXTENSION_START_CODE || nextStartCode == USER_DATA_START_CODE) {
        const int code = ReadStartCode();
        GatherUnit(false);
        if (code == EXTENSION_START_CODE)
            ReadSequenceLevelExtension(true);
    }
    SetUpSizes();
    return framesPerSecond > 0.0 && AllocatePictures();
}

// --- Pictures

void MPEGVideoDecoder::FillFrame(const Output &output, Frame *frame)
{
    if (resynchronizing) {
        resynchronizing = false;
        // A picture without a time stamp of its own (several pictures began in its packet) takes one from a later
        // picture of its group, a frame period for each picture between them in display order (temporal_reference).
        double seconds = fallbackTime;
        if (output.stamp >= 0.0)
            seconds = output.stamp;
        else if (groupStamp >= 0.0)
            seconds = groupStamp - (groupStampReference - output.temporalReference) / framesPerSecond;
        fieldsGiven = static_cast<uint64_t>(std::llround(std::max(0.0, seconds) * 2.0 * framesPerSecond));
    }
    frame->time = static_cast<double>(fieldsGiven) / (2.0 * framesPerSecond);
    frame->width = width;
    frame->height = height;
    const std::array<uint32_t, PLANES> widths = {lumaWidth, chromaWidth, chromaWidth};
    const std::array<uint32_t, PLANES> heights = {lumaHeight, lumaHeight / 2, lumaHeight / 2};
    std::array<Plane, PLANES> planes{};
    for (int plane = 0; plane < PLANES; plane++) {
        if (output.memory != nullptr) {
            planes[plane] = Plane{output.memory->planes[plane], widths[plane], heights[plane], widths[plane]};
        } else {
            planes[plane] = Plane{output.storage.planes[plane], widths[plane], std::min(heights[plane], output.storage.rows[plane]),
                                  output.storage.pitches[plane]};
        }
    }
    frame->luma = planes[0];
    frame->blueDifference = planes[1];
    frame->redDifference = planes[2];
    fieldsGiven += output.fields;
}

bool MPEGVideoDecoder::Decode(Frame *frame, int *storageIdentifier)
{
    for (;;) {
        int code = ReadStartCode();
        if (code == -1) {
            // The last reference picture comes out after the stream's last bidirectional ones.
            if (!referencePending)
                return false;
            referencePending = false;
            FillFrame(pendingReference, frame);
            if (storageIdentifier != nullptr)
                *storageIdentifier = pendingReference.storage.identifier;
            return true;
        }
        if (code == SEQUENCE_HEADER_CODE) {
            GatherUnit(false);
            static_cast<void>(ReadSequenceHeader(false));
            continue;
        }
        if (code == EXTENSION_START_CODE) {
            GatherUnit(false);
            ReadSequenceLevelExtension(false);
            continue;
        }
        if (code == GROUP_START_CODE) {
            // The group of pictures header (13818-2 §6.2.2.6): time_code, then closed_gop.
            GatherUnit(false);
            reader.Skip(25);
            closedGroup = reader.ReadBit();
            groupStamp = -1.0;
            continue;
        }
        if (code != PICTURE_START_CODE)
            continue;
        // Its start code's 4 bytes were just taken.
        pictureStamp = resynchronizing ? stream.TakePictureTime(stream.GetVideoPosition() - 4) : -1.0;
        Output output;
        if (!DecodePicture(&output))
            continue;
        FillFrame(output, frame);
        if (storageIdentifier != nullptr)
            *storageIdentifier = output.storage.identifier;
        return true;
    }
}

// Begins a frame (a frame picture or the first of two field pictures): where it is predicted from and where it goes.
// False when it cannot be decoded (a predicted picture without a reference, or no memory).
bool MPEGVideoDecoder::StartFrame(bool reference)
{
    // Where it is predicted from: a predicted picture from the newest reference, a bidirectional one from the older
    // (forward) and the newest (backward). Without the references a stream that starts with bidirectional pictures
    // lacks, the newest stands in; without any, the picture is not decoded.
    if (newestReference < 0 && pictureType != PICTURE_TYPE_INTRA)
        return false;
    if (!reference && skipOpenBidirectional && referenceCount < 2 && !closedGroup)
        return false;
    const PictureMemory *newest = newestReference >= 0 ? &references[static_cast<size_t>(newestReference)] : nullptr;
    const PictureMemory *older = referenceCount == 2 ? &references[static_cast<size_t>(1 - newestReference)] : newest;
    forwardReference = reference ? newest : older;
    backwardReference = newest;

    // Where it goes: a reference picture into the older reference's memory (the newest stays for the pictures
    // between them); a bidirectional one into the GPU's storage, or into memory of its own without storage.
    storage = PictureStorage{};
    const int held = referencePending ? pendingReference.storage.identifier : -1;
    const bool stored = provider != nullptr && provider->ProvideStorage(lumaWidth, lumaHeight, held, &storage);
    if (!stored)
        storage = PictureStorage{};
    frameMemory = nullptr;
    frameTarget = -1;
    if (reference) {
        frameTarget = newestReference < 0 ? 0 : 1 - newestReference;
        frameMemory = &references[static_cast<size_t>(frameTarget)];
    } else if (!stored) {
        if (!bidirectional.IsAllocated() && !bidirectional.Allocate(lumaWidth, lumaHeight))
            return false;
        frameMemory = &bidirectional;
    }
    return true;
}

// Decodes the picture whose start code was just read; true when a frame comes out (into output), false when it was a
// reference frame that waits for the next one, the first field of a frame, or a picture that is not decoded (a D
// picture, a damaged one).
bool MPEGVideoDecoder::DecodePicture(Output *output)
{
    inputCycles = 0;
    readCycles = 0;
    const uint64_t started = measuring ? ReadCycles() : 0;
    GatherUnit(true);
    operations = &GetPictureOperations();

    // The picture header (§2.4.2.5): the temporal reference, the type, the buffer delay, and the vectors' codes (in
    // MPEG-2 they are unused, 0 and 7, and the picture coding extension has them).
    const int temporalReference = static_cast<int>(reader.Read(10));
    pictureType = static_cast<int>(reader.Read(3));
    if (pictureStamp >= 0.0) {
        groupStamp = pictureStamp;
        groupStampReference = temporalReference;
    }
    reader.Skip(16);
    if (pictureType < PICTURE_TYPE_INTRA || pictureType > PICTURE_TYPE_BIDIRECTIONAL)
        return false;
    if (pictureType == PICTURE_TYPE_PREDICTIVE || pictureType == PICTURE_TYPE_BIDIRECTIONAL) {
        forward.fullPixel = reader.ReadBit();
        int code = static_cast<int>(reader.Read(3));
        if (code == 0)
            return false;
        forward.rangeBits = code - 1;
    }
    if (pictureType == PICTURE_TYPE_BIDIRECTIONAL) {
        backward.fullPixel = reader.ReadBit();
        int code = static_cast<int>(reader.Read(3));
        if (code == 0)
            return false;
        backward.rangeBits = code - 1;
    }
    const bool reference = pictureType != PICTURE_TYPE_BIDIRECTIONAL;
    measuredType = pictureType == PICTURE_TYPE_INTRA ? DecodeMeasurements::INTRA
                   : reference                       ? DecodeMeasurements::PREDICTIVE
                                                     : DecodeMeasurements::BIDIRECTIONAL;
    if (measuring) {
        const uint64_t read = std::min(readCycles, inputCycles);
        measurements.stageCycles[measuredType][DecodeMeasurements::INPUT] += inputCycles - read;
        measurements.stageCycles[measuredType][DecodeMeasurements::READ] += read;
    }

    // The extensions (MPEG-2's picture coding extension first) and user data before the slices (pl_mpeg's order: a
    // picture ends at its last macroblock or at a start code that is not a slice's).
    int code = 0;
    for (code = reader.NextStartCode(); code == EXTENSION_START_CODE || code == USER_DATA_START_CODE; code = reader.NextStartCode()) {
        if (mpeg2 && code == EXTENSION_START_CODE)
            ReadPictureLevelExtension();
    }
    if (!mpeg2)
        pictureStructure = FRAME_PICTURE;

    // A field picture after a first field of the other parity is its frame's second; any other picture begins a frame
    // (a first field without its second is dropped).
    const bool fieldPicture = pictureStructure != FRAME_PICTURE;
    secondField = fieldPicture && firstFieldDecoded && pictureStructure != firstFieldStructure;
    if (!secondField) {
        firstFieldDecoded = false;
        if (!StartFrame(reference))
            return false;
        frameStamp = pictureStamp;
        frameTemporalReference = temporalReference;
    }
    for (int plane = 0; plane < PLANES; plane++)
        destination[plane] = frameMemory != nullptr ? frameMemory->planes[plane] : nullptr;
    const uint32_t rowsApart = fieldPicture ? 2 : 1;
    stripPitches = {lumaWidth * rowsApart, chromaWidth * rowsApart, chromaWidth * rowsApart};
    pictureMacroblockRows = fieldPicture ? macroblockRows / 2 : macroblockRows;
    pictureMacroblockCount = macroblockColumns * pictureMacroblockRows;
    scan = alternateScan ? ALTERNATE_SCAN.data() : ZIG_ZAG.data();
    dcReset = DC_PREDICTOR_RESET << intraDcPrecision;
    stripRow = -1;

    const int lastMacroblock = (mpeg2 ? pictureMacroblockCount : macroblockCount) - 1;
    while (IsSliceStartCode(code)) {
        if (mpeg2)
            DecodeSliceMPEG2(code);
        else
            DecodeSlice(code);
        if (macroblockAddress >= lastMacroblock)
            break;
        code = reader.NextStartCode();
    }
    FlushStrip();
    operations->finishStreaming();
    operations->finishSIMD();

    if (measuring) {
        measurements.fieldPictures += fieldPicture ? 1 : 0;
        measurements.pictures[measuredType]++;
        measurements.totalCycles[measuredType] += ReadCycles() - started;
    }

    // The first field waits for the second.
    if (fieldPicture && !secondField) {
        firstFieldDecoded = true;
        firstFieldStructure = pictureStructure;
        return false;
    }
    firstFieldDecoded = false;

    // How long the frame is shown (13818-2 §6.3.11, repeat_first_field): a progressive sequence's frame one, two or
    // three frame periods, an interlaced sequence's frame picture two fields or three.
    Output decoded;
    decoded.memory = frameMemory;
    decoded.storage = storage;
    decoded.stamp = frameStamp;
    decoded.temporalReference = frameTemporalReference;
    if (mpeg2 && !fieldPicture && repeatFirstField)
        decoded.fields = progressiveSequence ? (topFieldFirst ? 6 : 4) : 3;
    if (frameTarget < 0) {
        *output = decoded;
        return true;
    }
    newestReference = frameTarget;
    referenceCount = std::min(referenceCount + 1, 2);
    const bool previous = referencePending;
    *output = pendingReference;
    pendingReference = decoded;
    referencePending = true;
    return previous;
}

// --- The strip of one macroblock row

// Makes row the strip's row, writing the previous one out first.
void MPEGVideoDecoder::UseMacroblockRow(int row)
{
    if (row == stripRow)
        return;
    FlushStrip();
    stripRow = row;
}

// Streams the strip's row out to the picture's memory and its storage: a frame picture's rows in order, a field
// picture's into every other row of the frame, from its own field's.
void MPEGVideoDecoder::FlushStrip()
{
    if (stripRow < 0)
        return;
    const uint64_t started = measuring ? ReadCycles() : 0;
    const std::array<uint32_t, PLANES> widths = {lumaWidth, chromaWidth, chromaWidth};
    const bool fieldPicture = pictureStructure != FRAME_PICTURE;
    const uint32_t parity = pictureStructure == BOTTOM_FIELD ? 1 : 0;
    const uint32_t rowsApart = fieldPicture ? 2 : 1;
    for (int plane = 0; plane < PLANES; plane++) {
        const uint32_t rows = plane == 0 ? 16 : 8;
        const uint32_t firstRow = static_cast<uint32_t>(stripRow) * rows * rowsApart + (fieldPicture ? parity : 0);
        if (destination[plane] != nullptr) {
            operations->streamRows(destination[plane] + static_cast<size_t>(firstRow) * widths[plane], widths[plane] * rowsApart, strip.planes[plane],
                                   stripPitches[plane], widths[plane], rows);
        }
        if (storage.planes[plane] != nullptr && firstRow < storage.rows[plane]) {
            const uint32_t count = std::min(rows, (storage.rows[plane] - firstRow + rowsApart - 1) / rowsApart);
            operations->streamRows(storage.planes[plane] + static_cast<size_t>(firstRow) * storage.pitches[plane], storage.pitches[plane] * rowsApart,
                                   strip.planes[plane], stripPitches[plane], widths[plane], count);
        }
    }
    operations->finishSIMD();
    stripRow = -1;
    if (measuring)
        measurements.stageCycles[measuredType][DecodeMeasurements::OUTPUT] += ReadCycles() - started;
}

// --- MPEG-1's slices and macroblocks (pl_mpeg's plm_video_decode_slice and plm_video_decode_macroblock)

void MPEGVideoDecoder::DecodeSlice(int slice)
{
    sliceBegin = true;
    macroblockAddress = (slice - 1) * macroblockColumns - 1;
    forward.horizontal = 0;
    forward.vertical = 0;
    backward.horizontal = 0;
    backward.vertical = 0;
    dcPredictor = {DC_PREDICTOR_RESET, DC_PREDICTOR_RESET, DC_PREDICTOR_RESET};
    quantizerScale = static_cast<int>(reader.Read(5));
    // Extra information: a flag bit before each byte.
    while (reader.ReadBit())
        reader.Skip(8);
    do {
        DecodeMacroblock();
    } while (macroblockAddress < macroblockCount - 1 && reader.PeekNonZero(23));
}

void MPEGVideoDecoder::DecodeMacroblock()
{
    int increment = 0;
    int code = ReadCode(reader, MACROBLOCK_ADDRESS_INCREMENT_TABLE).value;
    while (code == MACROBLOCK_STUFFING)
        code = ReadCode(reader, MACROBLOCK_ADDRESS_INCREMENT_TABLE).value;
    while (code == MACROBLOCK_ESCAPE) {
        increment += 33;
        code = ReadCode(reader, MACROBLOCK_ADDRESS_INCREMENT_TABLE).value;
    }
    increment += code;

    // The first increment of a slice counts from the end of the row before it; skipped macroblocks are predicted.
    if (sliceBegin) {
        sliceBegin = false;
        macroblockAddress += increment;
    } else {
        if (macroblockAddress + increment >= macroblockCount)
            return;
        if (increment > 1) {
            dcPredictor = {DC_PREDICTOR_RESET, DC_PREDICTOR_RESET, DC_PREDICTOR_RESET};
            if (pictureType == PICTURE_TYPE_PREDICTIVE) {
                forward.horizontal = 0;
                forward.vertical = 0;
            }
        }
        while (increment > 1) {
            macroblockAddress++;
            macroblockRow = macroblockAddress / macroblockColumns;
            macroblockColumn = macroblockAddress % macroblockColumns;
            UseMacroblockRow(macroblockRow);
            PredictMacroblock();
            if (measuring)
                measurements.skippedMacroblocks++;
            increment--;
        }
        macroblockAddress++;
    }
    macroblockRow = macroblockAddress / macroblockColumns;
    macroblockColumn = macroblockAddress % macroblockColumns;
    if (macroblockColumn >= macroblockColumns || macroblockRow >= macroblockRows || macroblockAddress < 0)
        return;
    UseMacroblockRow(macroblockRow);

    if (pictureType == PICTURE_TYPE_INTRA)
        macroblockType = ReadCode(reader, MACROBLOCK_TYPE_INTRA_TABLE).value;
    else if (pictureType == PICTURE_TYPE_PREDICTIVE)
        macroblockType = ReadCode(reader, MACROBLOCK_TYPE_PREDICTIVE_TABLE).value;
    else
        macroblockType = ReadCode(reader, MACROBLOCK_TYPE_BIDIRECTIONAL_TABLE).value;
    macroblockIntra = (macroblockType & MACROBLOCK_INTRA) != 0;
    forward.isSet = (macroblockType & MACROBLOCK_MOTION_FORWARD) != 0;
    backward.isSet = (macroblockType & MACROBLOCK_MOTION_BACKWARD) != 0;
    if ((macroblockType & MACROBLOCK_QUANTISER) != 0)
        quantizerScale = static_cast<int>(reader.Read(5));
    if (measuring) {
        measurements.codedMacroblocks++;
        measurements.intraMacroblocks += macroblockIntra ? 1 : 0;
    }

    if (macroblockIntra) {
        forward.horizontal = 0;
        forward.vertical = 0;
        backward.horizontal = 0;
        backward.vertical = 0;
    } else {
        dcPredictor = {DC_PREDICTOR_RESET, DC_PREDICTOR_RESET, DC_PREDICTOR_RESET};
        DecodeMotionVectors();
        PredictMacroblock();
    }

    int pattern = 0;
    if ((macroblockType & MACROBLOCK_PATTERN) != 0)
        pattern = ReadCode(reader, CODED_BLOCK_PATTERN_TABLE).value;
    else if (macroblockIntra)
        pattern = 0x3F;
    if (pattern == 0)
        return;
    ScaleMatrix(macroblockIntra);
    for (int block = 0, mask = 0x20; block < 6; block++, mask >>= 1) {
        if ((pattern & mask) == 0)
            continue;
        if (macroblockIntra)
            DecodeBlock<true>(block);
        else
            DecodeBlock<false>(block);
    }
}

void MPEGVideoDecoder::DecodeMotionVectors()
{
    if (forward.isSet) {
        forward.horizontal = DecodeMotionVector(forward.rangeBits, forward.horizontal);
        forward.vertical = DecodeMotionVector(forward.rangeBits, forward.vertical);
    } else if (pictureType == PICTURE_TYPE_PREDICTIVE) {
        // No vector in a predicted picture: zero.
        forward.horizontal = 0;
        forward.vertical = 0;
    }
    if (backward.isSet) {
        backward.horizontal = DecodeMotionVector(backward.rangeBits, backward.horizontal);
        backward.vertical = DecodeMotionVector(backward.rangeBits, backward.vertical);
    }
}

// A vector component (§2.4.4.2): the motion code, the residual's rangeBits bits, added to motion and wrapped into the
// range f_code allows.
int MPEGVideoDecoder::DecodeMotionVector(int rangeBits, int motion)
{
    const int scale = 1 << rangeBits;
    const int code = ReadCode(reader, MOTION_CODE_TABLE).value;
    int difference = code;
    if (code != 0 && scale != 1) {
        const int residual = static_cast<int>(reader.Read(static_cast<uint32_t>(rangeBits)));
        difference = ((std::abs(code) - 1) << rangeBits) + residual + 1;
        if (code < 0)
            difference = -difference;
    }
    motion += difference;
    if (motion > (scale << 4) - 1)
        motion -= scale << 5;
    else if (motion < -(scale << 4))
        motion += scale << 5;
    return motion;
}

// --- MPEG-1's prediction (pl_mpeg's plm_video_predict_macroblock and plm_video_process_macroblock)

void MPEGVideoDecoder::PredictMacroblock()
{
    const uint64_t started = measuring ? ReadCycles() : 0;
    int forwardHorizontal = forward.horizontal;
    int forwardVertical = forward.vertical;
    if (forward.fullPixel) {
        forwardHorizontal <<= 1;
        forwardVertical <<= 1;
    }
    if (pictureType == PICTURE_TYPE_BIDIRECTIONAL) {
        int backwardHorizontal = backward.horizontal;
        int backwardVertical = backward.vertical;
        if (backward.fullPixel) {
            backwardHorizontal <<= 1;
            backwardVertical <<= 1;
        }
        if (forward.isSet) {
            PredictPlanes(*forwardReference, forwardHorizontal, forwardVertical, false);
            if (backward.isSet)
                PredictPlanes(*backwardReference, backwardHorizontal, backwardVertical, true);
        } else {
            PredictPlanes(*backwardReference, backwardHorizontal, backwardVertical, false);
        }
    } else {
        PredictPlanes(*forwardReference, forwardHorizontal, forwardVertical, false);
    }
    if (measuring)
        measurements.stageCycles[measuredType][DecodeMeasurements::PREDICTION] += ReadCycles() - started;
}

// Predicts the macroblock's three blocks into the strip from reference at the vector (horizontal, vertical) in half
// pixels of luma (the chroma vector is half of it, rounded towards zero), or averages it into what is there.
void MPEGVideoDecoder::PredictPlanes(const PictureMemory &reference, int horizontal, int vertical, bool average)
{
    const int distance = static_cast<int>(GetPrefetchDistance());
    const bool prefetch = distance > 0 && macroblockColumn + distance < macroblockColumns;
    for (int plane = 0; plane < PLANES; plane++) {
        const int size = plane == 0 ? 16 : 8;
        const int planeWidth = plane == 0 ? static_cast<int>(lumaWidth) : static_cast<int>(chromaWidth);
        const int motionHorizontal = plane == 0 ? horizontal : horizontal / 2;
        const int motionVertical = plane == 0 ? vertical : vertical / 2;
        const int halfRight = motionHorizontal & 1;
        const int halfDown = motionVertical & 1;
        // pl_mpeg's address check: a vector that points outside the plane's addresses is not predicted (a damaged
        // stream).
        const unsigned source = static_cast<unsigned>(((macroblockRow * size) + (motionVertical >> 1)) * planeWidth + (macroblockColumn * size) +
                                                      (motionHorizontal >> 1));
        const unsigned highest = static_cast<unsigned>(planeWidth * (macroblockRows * size - size + 1) - size);
        if (source > highest)
            continue;
        const uint8_t *from = reference.planes[plane] + source;
        uint8_t *to = strip.planes[plane] + macroblockColumn * size;
        const auto &predictions = plane == 0 ? operations->predictLuma : operations->predictChroma;
        predictions[static_cast<size_t>((average ? 4 : 0) | (halfRight << 1) | halfDown)](to, from, planeWidth, size);
        // The next macroblocks likely have the same vector: their reference rows are read into the caches while this
        // one's blocks are decoded.
        if (prefetch)
            operations->prefetchRows(from + size * distance, planeWidth, static_cast<uint32_t>(size + 1));
    }
}

// --- MPEG-1's blocks (pl_mpeg's plm_video_decode_block)

// The quantiser matrix of intra or non-intra blocks times the quantiser scale, when the scale changed.
void MPEGVideoDecoder::ScaleMatrix(bool intra)
{
    const size_t which = intra ? 0 : 1;
    if (scaledFor[which] == quantizerScale)
        return;
    const std::array<uint8_t, 64> &matrix = intra ? intraMatrix : nonIntraMatrix;
    for (size_t index = 0; index < 64; index++)
        scaledMatrices[which][index] = quantizerScale * matrix[index];
    scaledFor[which] = quantizerScale;
}

template <bool Intra>
void MPEGVideoDecoder::DecodeBlock(int block)
{
    // The reader in a local: the loop below keeps it in registers.
    BitReader bits = reader;
    int position = 0;
    uint32_t setCount = 0;
    uint32_t columns = 0;
    uint32_t rows = 0;
    constexpr bool intra = Intra;
    const int32_t *matrix = scaledMatrices[intra ? 0 : 1].data();

    // An intra block's DC coefficient: a size, then that many bits of difference from the plane's predictor.
    if constexpr (intra) {
        const size_t plane = block > 3 ? static_cast<size_t>(block - 3) : 0;
        const int predictor = dcPredictor[plane];
        const int dcSize = plane == 0 ? ReadCode(bits, DC_SIZE_LUMINANCE_TABLE).value : ReadCode(bits, DC_SIZE_CHROMINANCE_TABLE).value;
        int dc = predictor;
        if (dcSize > 0) {
            const int difference = static_cast<int>(bits.Read(static_cast<uint32_t>(dcSize)));
            if ((difference & (1 << (dcSize - 1))) != 0)
                dc = predictor + difference;
            else
                dc = predictor + (-(1 << dcSize) | (difference + 1));
        }
        dcPredictor[plane] = dc;
        coefficients[0] = dc * 256;
        setPositions[setCount++] = 0;
        columns = 1;
        rows = 1;
        position = 1;
    }

    // The AC coefficients (and a non-intra block's DC): run and level codes up to the end of the block.
    const auto *table = intra ? &NEXT_COEFFICIENT_TABLE : &FIRST_COEFFICIENT_TABLE;
    bool valid = true;
    for (;;) {
        const CodeEntry entry = ReadCode(bits, *table);
        table = &NEXT_COEFFICIENT_TABLE;
        int run = entry.run;
        int level = entry.value;
        if (run >= RUN_END_OF_BLOCK) {
            if (run != RUN_ESCAPE) {
                valid = run == RUN_END_OF_BLOCK;
                break;
            }
            run = static_cast<int>(bits.Read(6));
            level = static_cast<int>(bits.Read(8));
            if (level == 0)
                level = static_cast<int>(bits.Read(8));
            else if (level == 128)
                level = static_cast<int>(bits.Read(8)) - 256;
            else if (level > 128)
                level -= 256;
        }
        position += run;
        if (position >= 64) {
            valid = false;
            break;
        }
        const int index = ZIG_ZAG[static_cast<size_t>(position)];
        position++;

        // Dequantised, made odd and clamped as pl_mpeg does.
        level *= 2;
        if (!intra)
            level += level < 0 ? -1 : 1;
        level = (level * matrix[index]) >> 4;
        if ((level & 1) == 0)
            level -= level > 0 ? 1 : -1;
        level = std::clamp(level, -2048, 2047);
        coefficients[static_cast<size_t>(index)] = level * PREMULTIPLIER[static_cast<size_t>(index)];
        setPositions[setCount++] = static_cast<uint8_t>(index);
        columns |= 1u << (index & 7);
        rows |= 1u << (index >> 3);
    }
    reader = bits;

    // Into the strip: blocks 0 to 3 are the luma's quarters, 4 the Cb block, 5 the Cr block.
    if (valid) {
        const uint64_t started = measuring ? ReadCycles() : 0;
        const int plane = block < 4 ? 0 : block - 3;
        const ptrdiff_t pitch = plane == 0 ? static_cast<ptrdiff_t>(lumaWidth) : static_cast<ptrdiff_t>(chromaWidth);
        uint8_t *to = strip.planes[static_cast<size_t>(plane)];
        if (plane == 0)
            to += macroblockColumn * 16 + ((block & 1) != 0 ? 8 : 0) + ((block & 2) != 0 ? 8 * pitch : 0);
        else
            to += macroblockColumn * 8;
        if (setCount == 1 && setPositions[0] == 0) {
            const int value = (coefficients[0] + 128) >> 8;
            if (intra)
                operations->putConstant(value, to, pitch);
            else
                operations->addConstant(value, to, pitch);
            if (measuring)
                measurements.constantBlocks++;
        } else {
            InverseTransform(coefficients.data(), columns, rows, transformed.data());
            if (intra)
                operations->putBlock(transformed.data(), to, pitch);
            else
                operations->addBlock(transformed.data(), to, pitch);
            if (measuring)
                measurements.transformedBlocks++;
        }
        if (measuring)
            measurements.stageCycles[measuredType][DecodeMeasurements::TRANSFORM] += ReadCycles() - started;
    }
    for (uint32_t index = 0; index < setCount; index++)
        coefficients[setPositions[index]] = 0;
}

// --- The rest of the interface

void MPEGVideoDecoder::Rewind()
{
    nextStartCode = -2;
    newestReference = -1;
    referenceCount = 0;
    referencePending = false;
    pendingReference = Output{};
    fieldsGiven = 0;
    firstFieldDecoded = false;
    resynchronizing = false;
    skipOpenBidirectional = false;
    closedGroup = false;
    groupStamp = -1.0;
}

void MPEGVideoDecoder::Resynchronize(double fallbackSeconds)
{
    Rewind();
    resynchronizing = true;
    skipOpenBidirectional = true;
    fallbackTime = fallbackSeconds;
}

void MPEGVideoDecoder::SetStorageProvider(PictureStorageProvider *newProvider)
{
    provider = newProvider;
}

void MPEGVideoDecoder::SetMeasuring(bool enabled)
{
    measuring = enabled;
}

const DecodeMeasurements &MPEGVideoDecoder::GetMeasurements() const
{
    return measurements;
}

void MPEGVideoDecoder::ClearMeasurements()
{
    measurements = DecodeMeasurements{};
}

uint32_t MPEGVideoDecoder::GetWidth() const
{
    return width;
}

uint32_t MPEGVideoDecoder::GetHeight() const
{
    return height;
}

double MPEGVideoDecoder::GetFramesPerSecond() const
{
    return framesPerSecond;
}

double MPEGVideoDecoder::GetPixelAspectRatio() const
{
    return pixelAspectRatio;
}

VideoCodec MPEGVideoDecoder::GetCodec() const
{
    return mpeg2 ? VideoCodec::MPEG2 : VideoCodec::MPEG1;
}

bool MPEGVideoDecoder::IsInterlaced() const
{
    return mpeg2 && !progressiveSequence;
}

std::unique_ptr<VideoDecoder> CreateMPEGVideoDecoder(ProgramStream &stream)
{
    auto *decoder = new (std::nothrow) MPEGVideoDecoder(stream);
    if (decoder == nullptr)
        return nullptr;
    std::unique_ptr<VideoDecoder> created(decoder);
    if (!decoder->Start())
        return nullptr;
    return created;
}

}  // namespace xodk::media::video
