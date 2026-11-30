// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// MPEG-2's slices, macroblocks and blocks (mpeg_video_decoder.h), as ISO/IEC 13818-2 (ITU-T H.262) decodes them for the
// main profile in 4:2:0: §6.2.4 to §6.2.6 for the syntax, §7.2 to §7.4 for the coefficients (Tables B-14 and B-15, the
// zig-zag and alternate scans, the linear and non-linear quantiser, saturation and mismatch control), §7.6 for motion
// compensation. On the machinery MPEG-1 uses (the cached bit reader, the code tables, the strip, picture_operations.h's
// MMX and SSE predictions and block writes), with the IEEE 1180-accurate inverse transform.
//
//   - Frame pictures predict a macroblock from frames (16 x 16), from fields (two 16 x 8 halves of field rows, one per
//     field of the macroblock) or by dual prime (each field the average of a same-parity and an opposite-parity
//     prediction); their blocks are frame or field ordered (dct_type).
//   - Field pictures hold one field's rows: the strip keeps them a frame row apart, so a block, a prediction and the
//     reference field they are read from all have twice the frame's pitch. A field picture predicts from fields: the
//     whole macroblock, its upper and lower 16 x 8 halves, or by dual prime. The second field of a predicted frame may
//     predict from its first.
//   - Motion vectors are decoded against the four predictors (PMV) and wrapped into their f_code's range; a frame
//     picture's field vectors are half its frame vectors vertically. A chroma vector is half the luma one, rounded
//     towards zero; every prediction rounds its half pixels up, and averages (bidirectional, dual prime) round up.
//   - A block's mismatch control (§7.4.4) toggles the last coefficient's low bit when the sum of the coefficients is
//     even. A block with only its DC coefficient is written as a constant unless the toggle could change one of its
//     pixels' rounding: the last coefficient's pattern is at most 0.241 a pixel, so only a DC whose eighth's fraction
//     is 3/8 to 5/8 needs the transform.

#include "media/video/mpeg_video_decoder.h"

#include "media/video/accurate_inverse_transform.h"
#include "media/video/video_code_tables.h"

#include <algorithm>
#include <cstdlib>

namespace xodk::media::video {

namespace {

// Pictures taller than this have a slice_vertical_position_extension (13818-2 §6.2.4).
constexpr uint32_t SLICE_POSITION_EXTENSION_HEIGHT = 2800;

// A derived dual-prime vector component (13818-2 §7.6.3.6): value times the field distance, halved and rounded away
// from zero.
int ScaleForDualPrime(int value, int distance)
{
    const int scaled = value * distance;
    return (scaled + (scaled > 0 ? 1 : 0)) >> 1;
}

}  // namespace

// --- Slices

void MPEGVideoDecoder::DecodeSliceMPEG2(int slice)
{
    int row = slice - 1;
    if (height > SLICE_POSITION_EXTENSION_HEIGHT)
        row += static_cast<int>(reader.Read(3)) << 7;
    quantizerScale = QUANTISER_SCALES[static_cast<size_t>(quantiserScaleType)][reader.Read(5)];
    // intra_slice_flag, then intra_slice and 7 reserved bits; extra information: a flag bit before each byte.
    while (reader.ReadBit())
        reader.Skip(8);
    if (row >= pictureMacroblockRows)
        return;
    sliceBegin = true;
    macroblockAddress = row * macroblockColumns - 1;
    ResetPredictors();
    dcPredictor = {dcReset, dcReset, dcReset};
    lastForward = false;
    lastBackward = false;
    do {
        DecodeMacroblockMPEG2();
    } while (macroblockAddress < pictureMacroblockCount - 1 && reader.PeekNonZero(23));
}

// --- Macroblocks

void MPEGVideoDecoder::ResetPredictors()
{
    predictors = {};
}

void MPEGVideoDecoder::DecodeMacroblockMPEG2()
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

    // The first increment of a slice counts from the end of the row before it; skipped macroblocks are predicted
    // (§7.6.6), and reset the DC predictors and, in a P picture, the motion vector predictors.
    if (sliceBegin) {
        sliceBegin = false;
        macroblockAddress += increment;
    } else {
        if (macroblockAddress + increment >= pictureMacroblockCount)
            return;
        if (increment > 1) {
            dcPredictor = {dcReset, dcReset, dcReset};
            if (pictureType == PICTURE_TYPE_PREDICTIVE)
                ResetPredictors();
        }
        for (; increment > 1; increment--) {
            macroblockAddress++;
            macroblockRow = macroblockAddress / macroblockColumns;
            macroblockColumn = macroblockAddress % macroblockColumns;
            UseMacroblockRow(macroblockRow);
            PredictSkippedMPEG2();
            if (measuring)
                measurements.skippedMacroblocks++;
        }
        macroblockAddress++;
    }
    macroblockRow = macroblockAddress / macroblockColumns;
    macroblockColumn = macroblockAddress % macroblockColumns;
    if (macroblockRow >= pictureMacroblockRows || macroblockAddress < 0)
        return;
    UseMacroblockRow(macroblockRow);

    // macroblock_modes (§6.2.5.1): the type, the motion type, the DCT type.
    if (pictureType == PICTURE_TYPE_INTRA)
        macroblockType = ReadCode(reader, MACROBLOCK_TYPE_INTRA_TABLE).value;
    else if (pictureType == PICTURE_TYPE_PREDICTIVE)
        macroblockType = ReadCode(reader, MACROBLOCK_TYPE_PREDICTIVE_TABLE).value;
    else
        macroblockType = ReadCode(reader, MACROBLOCK_TYPE_BIDIRECTIONAL_TABLE).value;
    macroblockIntra = (macroblockType & MACROBLOCK_INTRA) != 0;
    const bool fromForward = (macroblockType & MACROBLOCK_MOTION_FORWARD) != 0;
    const bool fromBackward = (macroblockType & MACROBLOCK_MOTION_BACKWARD) != 0;
    const bool coded = (macroblockType & MACROBLOCK_PATTERN) != 0;
    const bool framePicture = pictureStructure == FRAME_PICTURE;
    motionType = framePicture ? MotionType::FRAME : MotionType::FIELD;
    if (fromForward || fromBackward) {
        if (framePicture && !framePredictionFrameTransform) {
            const uint32_t type = reader.Read(2);
            motionType = type == 1 ? MotionType::FIELD : (type == 3 ? MotionType::DUAL_PRIME : MotionType::FRAME);
        } else if (!framePicture) {
            const uint32_t type = reader.Read(2);
            motionType = type == 2 ? MotionType::SIXTEEN_BY_EIGHT : (type == 3 ? MotionType::DUAL_PRIME : MotionType::FIELD);
        }
    }
    fieldTransform = framePicture && !framePredictionFrameTransform && (macroblockIntra || coded) && reader.ReadBit();
    if ((macroblockType & MACROBLOCK_QUANTISER) != 0)
        quantizerScale = QUANTISER_SCALES[static_cast<size_t>(quantiserScaleType)][reader.Read(5)];
    if (measuring) {
        measurements.codedMacroblocks++;
        measurements.intraMacroblocks += macroblockIntra ? 1 : 0;
        measurements.fieldTransformMacroblocks += fieldTransform ? 1 : 0;
        measurements.concealmentMacroblocks += macroblockIntra && concealmentMotionVectors ? 1 : 0;
        measurements.tableOneMacroblocks += macroblockIntra && intraTableOne ? 1 : 0;
        if (!macroblockIntra)
            measurements.predictedMacroblocks[static_cast<size_t>(motionType)]++;
    }

    // The motion vectors: an intra macroblock's concealment vectors (with a marker bit after them) only update the
    // predictors.
    if (macroblockIntra && concealmentMotionVectors) {
        ReadMotionVectorsMPEG2(0);
        reader.Skip(1);
    } else {
        if (fromForward)
            ReadMotionVectorsMPEG2(0);
        if (fromBackward)
            ReadMotionVectorsMPEG2(1);
    }
    if (macroblockIntra) {
        if (!concealmentMotionVectors)
            ResetPredictors();
    } else {
        dcPredictor = {dcReset, dcReset, dcReset};
        if (pictureType == PICTURE_TYPE_PREDICTIVE && !fromForward) {
            // No vector in a P picture (§7.6.3.5): a zero one, from the field of the same parity in a field picture.
            ResetPredictors();
            motionType = framePicture ? MotionType::FRAME : MotionType::FIELD;
            vectors[0][0] = {0, 0};
            fieldSelects[0][0] = pictureStructure == BOTTOM_FIELD ? 1 : 0;
            PredictMacroblockMPEG2(true, false);
        } else {
            PredictMacroblockMPEG2(fromForward, fromBackward);
        }
        lastForward = fromForward;
        lastBackward = fromBackward;
    }

    int pattern = 0;
    if (coded)
        pattern = ReadCode(reader, CODED_BLOCK_PATTERN_TABLE).value;
    else if (macroblockIntra)
        pattern = 0x3F;
    if (pattern == 0)
        return;
    ScaleMatrix(macroblockIntra);
    // Blocks 0 to 3 are the luma's quarters, or with field DCT its fields' halves (0 and 1 the top field's rows, 2 and 3
    // the bottom's); 4 is the Cb block, 5 the Cr block, always frame ordered in 4:2:0.
    for (int block = 0, mask = 0x20; block < 6; block++, mask >>= 1) {
        if ((pattern & mask) == 0)
            continue;
        uint8_t *to = nullptr;
        ptrdiff_t pitch = 0;
        if (block < 4) {
            const ptrdiff_t stripPitch = stripPitches[0];
            to = strip.planes[0] + macroblockColumn * 16 + ((block & 1) != 0 ? 8 : 0);
            if (fieldTransform) {
                to += (block >> 1) * stripPitch;
                pitch = stripPitch * 2;
            } else {
                to += (block >> 1) * 8 * stripPitch;
                pitch = stripPitch;
            }
        } else {
            to = strip.planes[static_cast<size_t>(block - 3)] + macroblockColumn * 8;
            pitch = stripPitches[static_cast<size_t>(block - 3)];
        }
        if (!macroblockIntra)
            DecodeBlockMPEG2<false, false>(block, to, pitch);
        else if (intraTableOne)
            DecodeBlockMPEG2<true, true>(block, to, pitch);
        else
            DecodeBlockMPEG2<true, false>(block, to, pitch);
    }
}

// --- Motion vectors (§6.2.5.2, §7.6.3)

// One direction's vectors: one or two (a frame picture's field prediction, 16 x 8), each after its field select when it
// is a field vector (not for dual prime), and dual prime's derived vectors. One vector is also the second predictor.
void MPEGVideoDecoder::ReadMotionVectorsMPEG2(int direction)
{
    const auto s = static_cast<size_t>(direction);
    const bool framePicture = pictureStructure == FRAME_PICTURE;
    const bool dualPrime = motionType == MotionType::DUAL_PRIME;
    const bool two = (framePicture && motionType == MotionType::FIELD) || motionType == MotionType::SIXTEEN_BY_EIGHT;
    const bool fieldVectors = !framePicture || motionType != MotionType::FRAME;
    if (!two) {
        if (fieldVectors && !dualPrime)
            fieldSelects[0][s] = reader.ReadBit() ? 1 : 0;
        ReadMotionVectorMPEG2(0, direction, fieldVectors, dualPrime);
        predictors[1][s] = predictors[0][s];
    } else {
        fieldSelects[0][s] = reader.ReadBit() ? 1 : 0;
        ReadMotionVectorMPEG2(0, direction, true, false);
        fieldSelects[1][s] = reader.ReadBit() ? 1 : 0;
        ReadMotionVectorMPEG2(1, direction, true, false);
    }
    if (!dualPrime)
        return;

    // The opposite parity's vectors (Tables 7-12 and 7-13): a frame picture's top field from the bottom field, its
    // bottom field from the top one, each field distance by which field comes first; a field picture's other field.
    const int horizontal = vectors[0][0][0];
    const int vertical = vectors[0][0][1];
    if (framePicture) {
        const int topDistance = topFieldFirst ? 1 : 3;
        const int bottomDistance = topFieldFirst ? 3 : 1;
        vectors[2][0] = {ScaleForDualPrime(horizontal, topDistance) + dualPrimeDifference[0],
                         ScaleForDualPrime(vertical, topDistance) - 1 + dualPrimeDifference[1]};
        vectors[3][0] = {ScaleForDualPrime(horizontal, bottomDistance) + dualPrimeDifference[0],
                         ScaleForDualPrime(vertical, bottomDistance) + 1 + dualPrimeDifference[1]};
    } else {
        const int adjustment = pictureStructure == TOP_FIELD ? -1 : 1;
        vectors[2][0] = {ScaleForDualPrime(horizontal, 1) + dualPrimeDifference[0], ScaleForDualPrime(vertical, 1) + adjustment + dualPrimeDifference[1]};
    }
}

// motion_vector(r, s): the horizontal component, then the vertical one (of a frame picture's field vector, against
// half the predictor, which keeps it in frame units), each followed by dual prime's differential.
void MPEGVideoDecoder::ReadMotionVectorMPEG2(int vector, int direction, bool fieldVector, bool dualPrime)
{
    auto &predictor = predictors[static_cast<size_t>(vector)][static_cast<size_t>(direction)];
    auto &decoded = vectors[static_cast<size_t>(vector)][static_cast<size_t>(direction)];
    const auto &codes = fCodes[static_cast<size_t>(direction)];
    decoded[0] = ReadVectorComponent(codes[0], predictor[0]);
    predictor[0] = decoded[0];
    if (dualPrime)
        dualPrimeDifference[0] = ReadDualPrimeDifference();
    const bool halved = fieldVector && pictureStructure == FRAME_PICTURE;
    decoded[1] = ReadVectorComponent(codes[1], halved ? predictor[1] >> 1 : predictor[1]);
    predictor[1] = halved ? decoded[1] * 2 : decoded[1];
    if (dualPrime)
        dualPrimeDifference[1] = ReadDualPrimeDifference();
}

// A vector component (§7.6.3.1): the motion code and its residual of f_code - 1 bits added to prediction, wrapped into
// the range f_code allows.
int MPEGVideoDecoder::ReadVectorComponent(int fCode, int prediction)
{
    const int rangeBits = std::clamp(fCode - 1, 0, 8);
    const int scale = 1 << rangeBits;
    const int code = ReadCode(reader, MOTION_CODE_TABLE).value;
    int difference = code;
    if (scale != 1 && code != 0) {
        const int residual = static_cast<int>(reader.Read(static_cast<uint32_t>(rangeBits)));
        difference = ((std::abs(code) - 1) << rangeBits) + residual + 1;
        if (code < 0)
            difference = -difference;
    }
    int vector = prediction + difference;
    if (vector < -16 * scale)
        vector += 32 * scale;
    if (vector > 16 * scale - 1)
        vector -= 32 * scale;
    return vector;
}

// dmvector (Table B-11): '0' is 0, '10' is 1, '11' is -1.
int MPEGVideoDecoder::ReadDualPrimeDifference()
{
    if (!reader.ReadBit())
        return 0;
    return reader.ReadBit() ? -1 : 1;
}

// --- Predictions (§7.6.4 to §7.6.7)

// The reference frame a field prediction reads field of: the second field of a P frame predicts its other field from
// the frame's own first field; every other prediction from the forward or backward reference frame.
const PictureMemory *MPEGVideoDecoder::FieldReference(int field, bool forwardDirection) const
{
    if (!forwardDirection)
        return backwardReference;
    const int parity = pictureStructure == BOTTOM_FIELD ? 1 : 0;
    if (secondField && pictureType == PICTURE_TYPE_PREDICTIVE && field != parity)
        return frameMemory;
    return forwardReference;
}

void MPEGVideoDecoder::PredictMacroblockMPEG2(bool fromForward, bool fromBackward)
{
    const uint64_t started = measuring ? ReadCycles() : 0;
    const bool framePicture = pictureStructure == FRAME_PICTURE;
    const int parity = pictureStructure == BOTTOM_FIELD ? 1 : 0;
    for (int direction = 0; direction < 2; direction++) {
        if ((direction == 0 && !fromForward) || (direction == 1 && !fromBackward))
            continue;
        const auto s = static_cast<size_t>(direction);
        const bool average = direction == 1 && fromForward;
        const PictureMemory *frame = direction == 0 ? forwardReference : backwardReference;
        if (motionType == MotionType::DUAL_PRIME) {
            if (framePicture) {
                for (int field = 0; field < 2; field++) {
                    PredictPart(frame, field, field, 0, macroblockRow * 8, 8, vectors[0][0][0], vectors[0][0][1], false);
                    PredictPart(frame, 1 - field, field, 0, macroblockRow * 8, 8, vectors[2 + static_cast<size_t>(field)][0][0],
                                vectors[2 + static_cast<size_t>(field)][0][1], true);
                }
            } else {
                PredictPart(FieldReference(parity, true), parity, -1, 0, macroblockRow * 16, 16, vectors[0][0][0], vectors[0][0][1], false);
                PredictPart(FieldReference(1 - parity, true), 1 - parity, -1, 0, macroblockRow * 16, 16, vectors[2][0][0], vectors[2][0][1], true);
            }
            continue;
        }
        if (framePicture && motionType == MotionType::FRAME) {
            PredictPart(frame, -1, -1, 0, macroblockRow * 16, 16, vectors[0][s][0], vectors[0][s][1], average);
        } else if (framePicture) {
            for (int field = 0; field < 2; field++) {
                const auto r = static_cast<size_t>(field);
                PredictPart(frame, fieldSelects[r][s], field, 0, macroblockRow * 8, 8, vectors[r][s][0], vectors[r][s][1], average);
            }
        } else if (motionType == MotionType::SIXTEEN_BY_EIGHT) {
            for (int half = 0; half < 2; half++) {
                const auto r = static_cast<size_t>(half);
                PredictPart(FieldReference(fieldSelects[r][s], direction == 0), fieldSelects[r][s], -1, half * 8, macroblockRow * 16 + half * 8, 8,
                            vectors[r][s][0], vectors[r][s][1], average);
            }
        } else {
            PredictPart(FieldReference(fieldSelects[0][s], direction == 0), fieldSelects[0][s], -1, 0, macroblockRow * 16, 16, vectors[0][s][0],
                        vectors[0][s][1], average);
        }
    }
    if (measuring)
        measurements.stageCycles[measuredType][DecodeMeasurements::PREDICTION] += ReadCycles() - started;
}

// A skipped macroblock (§7.6.6): in a P picture a zero vector (a field picture's from the same parity); in a B picture
// the last coded macroblock's directions with the predictors' vectors, as a frame prediction (a field picture's from
// the same parity).
void MPEGVideoDecoder::PredictSkippedMPEG2()
{
    const bool framePicture = pictureStructure == FRAME_PICTURE;
    const int parity = pictureStructure == BOTTOM_FIELD ? 1 : 0;
    motionType = framePicture ? MotionType::FRAME : MotionType::FIELD;
    if (pictureType == PICTURE_TYPE_PREDICTIVE) {
        vectors[0][0] = {0, 0};
        fieldSelects[0][0] = parity;
        PredictMacroblockMPEG2(true, false);
        return;
    }
    for (size_t direction = 0; direction < 2; direction++) {
        vectors[0][direction] = predictors[0][direction];
        fieldSelects[0][direction] = parity;
    }
    PredictMacroblockMPEG2(lastForward, lastBackward);
}

// Predicts part of the macroblock into the strip, or averages it into what is there: lumaRows luma rows (half as many
// of chroma) from reference, its frame (referenceField -1) or one field, from row referenceRow (in the frame's or the
// field's rows) at the vector (horizontal, vertical) in half pixels; into the strip's rows from destinationRow, or
// into one field's rows of a frame picture's macroblock (destinationField 0 or 1). The strip's rows the prediction
// writes are always the reference's pitch apart. A prediction that would read outside the reference (a damaged stream)
// is not made.
void MPEGVideoDecoder::PredictPart(const PictureMemory *reference, int referenceField, int destinationField, int destinationRow, int referenceRow,
                                   int lumaRows, int horizontal, int vertical, bool average)
{
    if (reference == nullptr)
        return;
    for (int plane = 0; plane < PLANES; plane++) {
        const bool luma = plane == 0;
        const int planeWidth = static_cast<int>(luma ? lumaWidth : chromaWidth);
        const int frameRows = static_cast<int>(luma ? lumaHeight : lumaHeight / 2);
        const int size = luma ? 16 : 8;
        const int rows = luma ? lumaRows : lumaRows / 2;
        const int motionHorizontal = luma ? horizontal : horizontal / 2;
        const int motionVertical = luma ? vertical : vertical / 2;
        const int halfRight = motionHorizontal & 1;
        const int halfDown = motionVertical & 1;
        const bool field = referenceField >= 0;
        const ptrdiff_t pitch = field ? 2 * planeWidth : planeWidth;
        const int referenceRows = field ? frameRows / 2 : frameRows;
        const int row = (luma ? referenceRow : referenceRow / 2) + (motionVertical >> 1);
        const int column = macroblockColumn * size + (motionHorizontal >> 1);
        if (row < 0 || row + rows + halfDown > referenceRows || column < 0 || column + size + halfRight > planeWidth)
            continue;
        const uint8_t *from = reference->planes[static_cast<size_t>(plane)] + (field ? referenceField * planeWidth : 0) + row * pitch + column;
        uint8_t *to = strip.planes[static_cast<size_t>(plane)] + macroblockColumn * size;
        if (destinationField >= 0)
            to += destinationField * planeWidth;
        else
            to += (luma ? destinationRow : destinationRow / 2) * static_cast<ptrdiff_t>(stripPitches[static_cast<size_t>(plane)]);
        const auto &predictions = luma ? operations->predictLuma : operations->predictChroma;
        predictions[static_cast<size_t>((average ? 4 : 0) | (halfRight << 1) | halfDown)](to, from, pitch, rows);
    }
}

// --- Blocks (§7.2 to §7.5)

template <bool Intra, bool TableOne>
void MPEGVideoDecoder::DecodeBlockMPEG2(int block, uint8_t *to, ptrdiff_t pitch)
{
    // The reader in a local: the loop below keeps it in registers.
    BitReader bits = reader;
    int position = 0;
    uint32_t setCount = 0;
    uint32_t columns = 0;
    uint32_t rows = 0;
    int parity = 0;
    int magnitudes = 0;
    const int32_t *matrix = scaledMatrices[Intra ? 0 : 1].data();
    const uint8_t *order = scan;

    // An intra block's DC coefficient (§7.2.1, §7.4.1): a size, then that many bits of difference from the plane's
    // predictor, times 8, 4, 2 or 1 by its precision.
    if constexpr (Intra) {
        const size_t plane = block > 3 ? static_cast<size_t>(block - 3) : 0;
        const int predictor = dcPredictor[plane];
        const int dcSize = plane == 0 ? ReadCode(bits, DC_SIZE_LUMINANCE_MPEG2_TABLE).value : ReadCode(bits, DC_SIZE_CHROMINANCE_MPEG2_TABLE).value;
        int dc = predictor;
        if (dcSize > 0) {
            const int difference = static_cast<int>(bits.Read(static_cast<uint32_t>(dcSize)));
            if ((difference & (1 << (dcSize - 1))) != 0)
                dc = predictor + difference;
            else
                dc = predictor + difference + 1 - (1 << dcSize);
        }
        dcPredictor[plane] = dc;
        const int value = dc << (3 - intraDcPrecision);
        shortCoefficients[0] = static_cast<int16_t>(value);
        parity = value;
        magnitudes = value < 0 ? -value : value;
        setPositions[setCount++] = 0;
        columns = 1;
        rows = 1;
        position = 1;
    }

    // The other coefficients: run and level codes (Table B-15 for an intra block with intra_vlc_format, B-14 otherwise)
    // up to the end of the block, an escape's run in 6 bits and its level in 12; each dequantised (§7.4.2.3, rounded
    // towards zero), saturated, and its low bit added to the sum's parity.
    const auto *table = Intra ? &NEXT_COEFFICIENT_TABLE : &FIRST_COEFFICIENT_TABLE;
    bool valid = true;
    for (;;) {
        CodeEntry entry;
        if constexpr (TableOne) {
            entry = ReadCode(bits, INTRA_COEFFICIENT_TABLE_ONE);
        } else {
            entry = ReadCode(bits, *table);
            table = &NEXT_COEFFICIENT_TABLE;
        }
        int run = entry.run;
        int level = entry.value;
        if (run >= RUN_END_OF_BLOCK) {
            if (run != RUN_ESCAPE) {
                valid = run == RUN_END_OF_BLOCK;
                break;
            }
            run = static_cast<int>(bits.Read(6));
            level = static_cast<int>(bits.Read(12));
            if (level >= 2048)
                level -= 4096;
        }
        position += run;
        if (position >= 64) {
            valid = false;
            break;
        }
        const int index = order[position];
        position++;

        const int magnitude = std::abs(level);
        int value = Intra ? (magnitude * matrix[index]) >> 4 : ((2 * magnitude + 1) * matrix[index]) >> 5;
        value = level < 0 ? -std::min(value, 2048) : std::min(value, 2047);
        magnitudes += value < 0 ? -value : value;
        parity ^= value;
        shortCoefficients[static_cast<size_t>(index)] = static_cast<int16_t>(value);
        setPositions[setCount++] = static_cast<uint8_t>(index);
        columns |= 1u << (index & 7);
        rows |= 1u << (index >> 3);
    }
    reader = bits;

    if (valid) {
        const uint64_t started = measuring ? ReadCycles() : 0;
        bool constant = setCount == 1 && setPositions[0] == 0;
        // Mismatch control (§7.4.4), unless it cannot change a constant block's pixels (the file comment).
        if ((parity & 1) == 0) {
            const int fraction = shortCoefficients[0] & 7;
            if (!constant || (fraction >= 3 && fraction <= 5)) {
                shortCoefficients[63] ^= 1;
                setPositions[setCount++] = 63;
                magnitudes++;
                constant = false;
            }
        }
        if (constant) {
            const int value = (shortCoefficients[0] + 4) >> 3;
            if constexpr (Intra)
                operations->putConstant(value, to, pitch);
            else
                operations->addConstant(value, to, pitch);
            if (measuring)
                measurements.constantBlocks++;
        } else {
            // No row's magnitudes can add up to more than WIDE_ROW_SUM when all of them do not.
            const bool wide = magnitudes > WIDE_ROW_SUM && IsWide(shortCoefficients.data());
            if constexpr (Intra)
                PutAccurateInverseTransform(*operations, shortCoefficients.data(), columns, rows, wide, to, pitch);
            else
                AddAccurateInverseTransform(*operations, shortCoefficients.data(), columns, rows, wide, to, pitch);
            if (measuring)
                measurements.transformedBlocks++;
        }
        if (measuring)
            measurements.stageCycles[measuredType][DecodeMeasurements::TRANSFORM] += ReadCycles() - started;
    }
    for (uint32_t index = 0; index < setCount; index++)
        shortCoefficients[setPositions[index]] = 0;
}

}  // namespace xodk::media::video
