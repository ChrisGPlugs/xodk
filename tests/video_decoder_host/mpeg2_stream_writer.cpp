// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The MPEG-2 test streams (mpeg2_stream_writer.h), written as ISO/IEC 13818-2 §6.2 lays out the syntax. Each macroblock
// is chosen at random among what its picture allows (13818-2 §6.3.16, §7.6.3.5, §7.6.6), and so are its vectors,
// within the range of their f_code and so that every prediction reads inside the reference (§7.6.3.8); the motion
// vector and DC predictors are kept as a decoder keeps them, so each vector and DC is written as the difference a
// decoder adds back. Coefficients are written with their variable-length codes where Tables B-14 and B-15 have one and
// as escapes otherwise. The code tables are the decoder's (video_code_tables.h), read backwards.

#include "mpeg2_stream_writer.h"

#include "media/video/video_code_tables.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace tests::mpeg2_writer {

namespace video = xodk::media::video;

namespace {

// Picture types, picture structures and start codes (13818-2 Tables 6-1, 6-12, 6-14).
constexpr int INTRA = 1;
constexpr int PREDICTIVE = 2;
constexpr int BIDIRECTIONAL = 3;
constexpr int TOP_FIELD = 1;
constexpr int BOTTOM_FIELD = 2;
constexpr int FRAME_PICTURE = 3;
constexpr uint8_t PICTURE_START_CODE = 0x00;
constexpr uint8_t SEQUENCE_HEADER_CODE = 0xB3;
constexpr uint8_t EXTENSION_START_CODE = 0xB5;
constexpr uint8_t SEQUENCE_END_CODE = 0xB7;
constexpr uint8_t GROUP_START_CODE = 0xB8;

// The motion types as the decoder names them.
enum class Motion : uint8_t {
    FRAME,
    FIELD,
    SIXTEEN_BY_EIGHT,
    DUAL_PRIME,
};

// --- Writing bits

class BitWriter {
public:
    void Put(uint32_t value, int bits)
    {
        for (int bit = bits - 1; bit >= 0; bit--) {
            current = static_cast<uint8_t>(current << 1 | ((value >> bit) & 1));
            if (++filled == 8) {
                bytes.push_back(current);
                current = 0;
                filled = 0;
            }
        }
    }

    void PutText(const char *bits)
    {
        for (const char *bit = bits; *bit != '\0'; bit++)
            Put(*bit == '1' ? 1 : 0, 1);
    }

    void StartCode(uint8_t code)
    {
        if (filled > 0)
            Put(0, 8 - filled);
        Put(0x000001, 24);
        Put(code, 8);
    }

    std::vector<uint8_t> bytes;

private:
    uint8_t current = 0;
    int filled = 0;
};

// --- The codes, from the decoder's tables

struct VariableCode {
    uint32_t bits = 0;
    int length = 0;
};

// Every leaf of tree below node (bits and length lead to it), by its value.
void CollectLeaves(const video::CodeTreeEntry *tree, int node, uint32_t bits, int length, std::map<int, VariableCode> &codes)
{
    for (uint32_t bit = 0; bit < 2; bit++) {
        const video::CodeTreeEntry &entry = tree[node + static_cast<int>(bit)];
        if (entry.next > 0)
            CollectLeaves(tree, entry.next, bits << 1 | bit, length + 1, codes);
        else if (entry.next == 0 && codes.find(entry.value) == codes.end())
            codes[entry.value] = VariableCode{bits << 1 | bit, length + 1};
    }
}

std::map<int, VariableCode> CodesOf(const video::CodeTreeEntry *tree)
{
    std::map<int, VariableCode> codes;
    CollectLeaves(tree, 0, 0, 0, codes);
    return codes;
}

struct Codes {
    std::map<int, VariableCode> addressIncrement = CodesOf(video::MACROBLOCK_ADDRESS_INCREMENT_TREE);
    std::map<int, VariableCode> intraType = CodesOf(video::MACROBLOCK_TYPE_INTRA_TREE);
    std::map<int, VariableCode> predictiveType = CodesOf(video::MACROBLOCK_TYPE_PREDICTIVE_TREE);
    std::map<int, VariableCode> bidirectionalType = CodesOf(video::MACROBLOCK_TYPE_BIDIRECTIONAL_TREE);
    std::map<int, VariableCode> pattern = CodesOf(video::CODED_BLOCK_PATTERN_TREE);
    std::map<int, VariableCode> motion = CodesOf(video::MOTION_CODE_TREE);
    std::map<int, VariableCode> coefficient = CodesOf(video::COEFFICIENT_TREE);
};

const Codes &GetCodes()
{
    static const Codes codes;
    return codes;
}

void PutCode(BitWriter &writer, const std::map<int, VariableCode> &codes, int value)
{
    const auto found = codes.find(value);
    if (found == codes.end()) {
        std::fprintf(stderr, "mpeg2_stream_writer: no code for %d\n", value);
        std::abort();
    }
    writer.Put(found->second.bits, found->second.length);
}

// --- What a stream is made of

struct SequenceSettings {
    const char *name;
    uint32_t width;
    uint32_t height;
    bool progressive;
    int frameRateCode;
    int frameRateNumerator;  // frame_rate_extension_n
    int frameRateDenominator;
    int aspect;
    bool displayExtension;
    uint32_t seed;
    int frames;
    bool bidirectional;   // B frames between the references (two)
    bool dualPrime;       // dual-prime prediction in P pictures (only without B frames, §7.6.1)
    int fieldPairShare;   // of 4 frames, how many are two field pictures (0 to 4)
    bool repeatFields;    // repeat_first_field in a progressive sequence
};

// A planned macroblock: its flags, motion, DCT type, quantiser, vectors and field selects, and dual prime's differences.
struct MacroblockPlan {
    bool intra = false;
    bool forward = false;
    bool backward = false;
    bool coded = false;
    bool quantiser = false;
    Motion motion = Motion::FRAME;
    bool fieldTransform = false;
    int quantiserCode = 1;
    std::array<std::array<std::array<int, 2>, 2>, 2> vectors{};  // [r][s][t]
    std::array<std::array<int, 2>, 2> selects{};                 // [r][s]
    std::array<int, 2> dualDifference{};
    int pattern = 0;
};

class StreamWriter {
public:
    explicit StreamWriter(const SequenceSettings &settings) : settings(settings), random(settings.seed) {}

    std::vector<uint8_t> Write();

private:
    // The picture being written.
    struct Picture {
        int type = INTRA;
        int structure = FRAME_PICTURE;
        int temporalReference = 0;
        bool secondField = false;         // the second field of its frame
        bool secondAfterIntra = false;    // a P field after an I field of the same frame (§7.6.3.5's restrictions)
        std::array<std::array<int, 2>, 2> fCodes{};
        int dcPrecision = 0;
        bool topFieldFirst = false;
        bool framePredictionFrameTransform = true;
        bool concealment = false;
        int quantiserScaleType = 0;
        bool intraTableOne = false;
        bool alternateScan = false;
        bool repeatFirstField = false;
        bool progressiveFrame = false;
        bool quantMatrixExtension = false;
    };

    int Uniform(int low, int high)
    {
        return std::uniform_int_distribution<int>(low, high)(random);
    }

    bool Chance(int percent)
    {
        return Uniform(0, 99) < percent;
    }

    void WriteSequenceHeader();
    void WriteGroupHeader();
    void WriteFrame(int type, int temporalReference);
    void WritePicture(Picture &picture);
    void WriteSlice(const Picture &picture, int row, int firstColumn, int lastColumn);
    [[nodiscard]] MacroblockPlan PlanMacroblock(const Picture &picture, int row, int column);
    [[nodiscard]] bool ChooseVectors(const Picture &picture, int row, int column, MacroblockPlan &plan);
    [[nodiscard]] bool InsideReference(int referenceField, int referenceRow, int lumaRows, int column, int horizontal, int vertical) const;
    void WriteMacroblock(const Picture &picture, const MacroblockPlan &plan);
    void WriteVectors(const Picture &picture, const MacroblockPlan &plan, int direction);
    void WriteVectorComponent(int fCode, int prediction, int vector);
    void WriteBlock(const Picture &picture, bool intra, int block);
    void WriteCoefficient(const Picture &picture, bool intra, bool first, int run, int level);

    const SequenceSettings &settings;
    std::mt19937 random;
    BitWriter writer;
    int macroblockColumns = 0;
    int macroblockRows = 0;  // the frame's
    // The decoder's predictors, as the macroblocks written so far leave them.
    std::array<std::array<std::array<int, 2>, 2>, 2> predictors{};
    std::array<int, 3> dcPredictors{};
    bool lastForward = false;
    bool lastBackward = false;
};

// --- Headers

void StreamWriter::WriteSequenceHeader()
{
    writer.StartCode(SEQUENCE_HEADER_CODE);
    writer.Put(settings.width & 0xFFF, 12);
    writer.Put(settings.height & 0xFFF, 12);
    writer.Put(static_cast<uint32_t>(settings.aspect), 4);
    writer.Put(static_cast<uint32_t>(settings.frameRateCode), 4);
    writer.Put(0x3FFFF, 18);  // bit_rate_value (with its extension: the most there is)
    writer.Put(1, 1);
    writer.Put(112, 10);  // vbv_buffer_size_value
    writer.Put(0, 1);     // constrained_parameters_flag
    // A non-intra matrix in the sequence header now and then; the defaults otherwise.
    writer.Put(0, 1);
    const bool nonIntra = Chance(30);
    writer.Put(nonIntra ? 1 : 0, 1);
    for (int index = 0; nonIntra && index < 64; index++)
        writer.Put(static_cast<uint32_t>(Uniform(8, 40)), 8);

    // The sequence extension (§6.2.2.3): main profile at main level (0x48; a larger picture says high level, 0x44,
    // which it exceeds too), 4:2:0, the sizes' top bits, low_delay without B pictures, the frame rate extension.
    writer.StartCode(EXTENSION_START_CODE);
    writer.Put(1, 4);
    writer.Put(settings.width > 1920 ? 0x44 : 0x48, 8);
    writer.Put(settings.progressive ? 1 : 0, 1);
    writer.Put(1, 2);
    writer.Put(settings.width >> 12, 2);
    writer.Put(settings.height >> 12, 2);
    writer.Put(0, 12);
    writer.Put(1, 1);
    writer.Put(0, 8);
    writer.Put(settings.bidirectional ? 0 : 1, 1);
    writer.Put(static_cast<uint32_t>(settings.frameRateNumerator), 2);
    writer.Put(static_cast<uint32_t>(settings.frameRateDenominator), 5);

    if (settings.displayExtension) {
        // The sequence display extension (§6.2.2.4): NTSC, a colour description, a display size of 7/8 the width.
        writer.StartCode(EXTENSION_START_CODE);
        writer.Put(2, 4);
        writer.Put(2, 3);
        writer.Put(1, 1);
        writer.Put(6, 8);
        writer.Put(6, 8);
        writer.Put(6, 8);
        writer.Put(settings.width * 7 / 8, 14);
        writer.Put(1, 1);
        writer.Put(settings.height, 14);
    }
}

void StreamWriter::WriteGroupHeader()
{
    writer.StartCode(GROUP_START_CODE);
    // time_code (drop_frame, hours, minutes, a marker bit, seconds, pictures), closed_gop, broken_link.
    writer.Put(0, 1);
    writer.Put(0, 5);
    writer.Put(0, 6);
    writer.Put(1, 1);
    writer.Put(0, 6);
    writer.Put(0, 6);
    writer.Put(1, 1);
    writer.Put(0, 1);
}

// --- Pictures

// A frame: one frame picture, or (in an interlaced sequence) two field pictures, the first of either parity; an I
// frame's second field is a P field now and then.
void StreamWriter::WriteFrame(int type, int temporalReference)
{
    const bool fields = !settings.progressive && Uniform(0, 3) < settings.fieldPairShare;
    Picture picture;
    picture.type = type;
    picture.temporalReference = temporalReference;
    if (!fields) {
        picture.structure = FRAME_PICTURE;
        WritePicture(picture);
        return;
    }
    const bool bottomFirst = Chance(30);
    picture.structure = bottomFirst ? BOTTOM_FIELD : TOP_FIELD;
    WritePicture(picture);
    Picture second;
    second.type = type == INTRA && Chance(60) ? PREDICTIVE : type;
    second.temporalReference = temporalReference;
    second.structure = bottomFirst ? TOP_FIELD : BOTTOM_FIELD;
    second.secondField = true;
    second.secondAfterIntra = type == INTRA && second.type == PREDICTIVE;
    WritePicture(second);
}

void StreamWriter::WritePicture(Picture &picture)
{
    // The picture coding extension's choices.
    const bool framePicture = picture.structure == FRAME_PICTURE;
    picture.dcPrecision = Uniform(0, 3);
    picture.concealment = Chance(30);
    picture.quantiserScaleType = Uniform(0, 1);
    picture.intraTableOne = Chance(50);
    picture.alternateScan = Chance(50);
    picture.quantMatrixExtension = Chance(15);
    picture.progressiveFrame = settings.progressive;
    picture.framePredictionFrameTransform = settings.progressive || !framePicture ? framePicture : Chance(20);
    if (framePicture && settings.progressive && settings.repeatFields) {
        picture.repeatFirstField = Chance(50);
        picture.topFieldFirst = picture.repeatFirstField && Chance(50);
    } else if (framePicture && !settings.progressive) {
        picture.topFieldFirst = Chance(50);
    }
    for (auto &direction : picture.fCodes)
        direction = {15, 15};
    if (picture.type != INTRA || picture.concealment)
        picture.fCodes[0] = {Uniform(1, 4), Uniform(1, 4)};
    if (picture.type == BIDIRECTIONAL)
        picture.fCodes[1] = {Uniform(1, 4), Uniform(1, 4)};

    // The picture header (§6.2.3): MPEG-2's unused vector fields are 0 and 7.
    writer.StartCode(PICTURE_START_CODE);
    writer.Put(static_cast<uint32_t>(picture.temporalReference), 10);
    writer.Put(static_cast<uint32_t>(picture.type), 3);
    writer.Put(0xFFFF, 16);
    if (picture.type == PREDICTIVE || picture.type == BIDIRECTIONAL)
        writer.Put(0x7, 4);
    if (picture.type == BIDIRECTIONAL)
        writer.Put(0x7, 4);
    writer.Put(0, 1);

    // The picture coding extension (§6.2.3.1).
    writer.StartCode(EXTENSION_START_CODE);
    writer.Put(8, 4);
    for (const auto &direction : picture.fCodes) {
        for (int code : direction)
            writer.Put(static_cast<uint32_t>(code), 4);
    }
    writer.Put(static_cast<uint32_t>(picture.dcPrecision), 2);
    writer.Put(static_cast<uint32_t>(picture.structure), 2);
    writer.Put(picture.topFieldFirst ? 1 : 0, 1);
    writer.Put(picture.framePredictionFrameTransform ? 1 : 0, 1);
    writer.Put(picture.concealment ? 1 : 0, 1);
    writer.Put(static_cast<uint32_t>(picture.quantiserScaleType), 1);
    writer.Put(picture.intraTableOne ? 1 : 0, 1);
    writer.Put(picture.alternateScan ? 1 : 0, 1);
    writer.Put(picture.repeatFirstField ? 1 : 0, 1);
    writer.Put(picture.progressiveFrame ? 1 : 0, 1);  // chroma_420_type
    writer.Put(picture.progressiveFrame ? 1 : 0, 1);
    writer.Put(0, 1);

    if (picture.quantMatrixExtension) {
        // The quant matrix extension (§6.2.3.2): a new intra matrix, non-intra matrix or both; no chroma ones (4:2:0
        // has none).
        writer.StartCode(EXTENSION_START_CODE);
        writer.Put(3, 4);
        const int loaded = Uniform(1, 3);
        for (int matrix = 0; matrix < 2; matrix++) {
            const bool load = (loaded & (1 << matrix)) != 0;
            writer.Put(load ? 1 : 0, 1);
            for (int index = 0; load && index < 64; index++)
                writer.Put(static_cast<uint32_t>(index == 0 && matrix == 0 ? 8 : Uniform(6, 40)), 8);
        }
        writer.Put(0, 1);
        writer.Put(0, 1);
    }

    // The slices: one or two a macroblock row.
    const int rows = framePicture ? macroblockRows : macroblockRows / 2;
    for (int row = 0; row < rows; row++) {
        if (macroblockColumns > 2 && Chance(30)) {
            const int split = Uniform(1, macroblockColumns - 1);
            WriteSlice(picture, row, 0, split - 1);
            WriteSlice(picture, row, split, macroblockColumns - 1);
        } else {
            WriteSlice(picture, row, 0, macroblockColumns - 1);
        }
    }
}

// --- Slices and macroblocks

void StreamWriter::WriteSlice(const Picture &picture, int row, int firstColumn, int lastColumn)
{
    const bool extended = settings.height > 2800;
    writer.StartCode(static_cast<uint8_t>(extended ? (row & 127) + 1 : row + 1));
    if (extended)
        writer.Put(static_cast<uint32_t>(row >> 7), 3);
    writer.Put(static_cast<uint32_t>(Uniform(1, 8)), 5);
    // intra_slice_flag and the rest now and then; no extra information.
    if (Chance(30)) {
        writer.Put(1, 1);
        writer.Put(0, 1);
        writer.Put(0, 7);
    }
    writer.Put(0, 1);
    predictors = {};
    const int dcReset = 128 << picture.dcPrecision;
    dcPredictors = {dcReset, dcReset, dcReset};
    lastForward = false;
    lastBackward = false;

    int skipped = 0;
    bool previousIntra = false;
    for (int column = firstColumn; column <= lastColumn; column++) {
        // A skipped macroblock (§6.3.16, §7.6.6): never a slice's first or last, never in an I picture, after an intra
        // macroblock in a B picture or in a P field after an I field.
        const bool mayBeSkipped = column != firstColumn && column != lastColumn && picture.type != INTRA && !picture.secondAfterIntra
                                  && !(picture.type == BIDIRECTIONAL && previousIntra);
        if (mayBeSkipped && Chance(20)) {
            // A B picture's skipped macroblock predicts with the predictors' vectors: it must read inside the
            // references too.
            const bool framePicture = picture.structure == FRAME_PICTURE;
            const int parity = picture.structure == BOTTOM_FIELD ? 1 : 0;
            bool inside = true;
            for (int direction = 0; direction < 2 && picture.type == BIDIRECTIONAL; direction++) {
                if ((direction == 0 && !lastForward) || (direction == 1 && !lastBackward))
                    continue;
                const auto &vector = predictors[0][static_cast<size_t>(direction)];
                inside = inside && InsideReference(framePicture ? -1 : parity, row * 16, 16, column, vector[0], vector[1]);
            }
            if (inside) {
                skipped++;
                const int dcReset = 128 << picture.dcPrecision;
                dcPredictors = {dcReset, dcReset, dcReset};
                if (picture.type == PREDICTIVE)
                    predictors = {};
                continue;
            }
        }
        MacroblockPlan plan = PlanMacroblock(picture, row, column);
        // macroblock_address_increment: escapes of 33, then the rest.
        int increment = column == firstColumn ? firstColumn + 1 : skipped + 1;
        for (; increment > 33; increment -= 33)
            PutCode(writer, GetCodes().addressIncrement, video::MACROBLOCK_ESCAPE);
        PutCode(writer, GetCodes().addressIncrement, increment);
        skipped = 0;
        WriteMacroblock(picture, plan);
        previousIntra = plan.intra;
    }
}

// The decoder's prediction geometry (src/media/video/mpeg2_macroblocks.cpp, PredictPart): whether a prediction of
// lumaRows rows from referenceRow of the frame (referenceField -1) or a field, at the vector, reads inside it.
bool StreamWriter::InsideReference(int referenceField, int referenceRow, int lumaRows, int column, int horizontal, int vertical) const
{
    for (int plane = 0; plane < 2; plane++) {
        const bool luma = plane == 0;
        const int width = macroblockColumns * (luma ? 16 : 8);
        const int frameRows = macroblockRows * (luma ? 16 : 8);
        const int size = luma ? 16 : 8;
        const int rows = luma ? lumaRows : lumaRows / 2;
        const int motionHorizontal = luma ? horizontal : horizontal / 2;
        const int motionVertical = luma ? vertical : vertical / 2;
        const int referenceRows = referenceField >= 0 ? frameRows / 2 : frameRows;
        const int top = (luma ? referenceRow : referenceRow / 2) + (motionVertical >> 1);
        const int left = column * size + (motionHorizontal >> 1);
        if (top < 0 || top + rows + (motionVertical & 1) > referenceRows || left < 0 || left + size + (motionHorizontal & 1) > width)
            return false;
    }
    return true;
}

// Chooses the macroblock's vectors (and field selects, and dual prime's differences) for its motion type, within
// their f_codes' range (a frame picture's field vectors in half of it vertically) and reading inside the references;
// false when none was found in a few tries.
bool StreamWriter::ChooseVectors(const Picture &picture, int row, int column, MacroblockPlan &plan)
{
    const bool framePicture = picture.structure == FRAME_PICTURE;
    const int parity = picture.structure == BOTTOM_FIELD ? 1 : 0;
    auto component = [&](int fCode, bool halfRange) {
        const int scale = 1 << (fCode - 1);
        const int low = halfRange ? -8 * scale : -16 * scale;
        const int high = halfRange ? 8 * scale - 1 : 16 * scale - 1;
        const int reach = Chance(70) ? 6 : 40;
        return std::clamp(Uniform(-reach, reach), low, high);
    };
    for (int attempt = 0; attempt < 40; attempt++) {
        bool inside = true;
        for (int direction = 0; direction < 2; direction++) {
            if ((direction == 0 && !plan.forward && !(plan.intra && picture.concealment)) || (direction == 1 && !plan.backward))
                continue;
            const auto s = static_cast<size_t>(direction);
            const auto &codes = picture.fCodes[s];
            // Concealment vectors are not predicted from; any in range will do.
            const bool predicts = !plan.intra;
            switch (plan.motion) {
            case Motion::FRAME: {
                plan.vectors[0][s] = {component(codes[0], false), component(codes[1], false)};
                inside = inside && (!predicts || InsideReference(-1, row * 16, 16, column, plan.vectors[0][s][0], plan.vectors[0][s][1]));
                break;
            }
            case Motion::FIELD: {
                const int count = framePicture ? 2 : 1;
                for (int r = 0; r < count; r++) {
                    const auto vector = static_cast<size_t>(r);
                    // A P field after an I field predicts from that I field only: the other parity.
                    plan.selects[vector][s] = picture.secondAfterIntra ? 1 - parity : Uniform(0, 1);
                    plan.vectors[vector][s] = {component(codes[0], false), component(codes[1], framePicture)};
                    const int referenceRow = framePicture ? row * 8 : row * 16;
                    inside = inside && (!predicts || InsideReference(plan.selects[vector][s], referenceRow, framePicture ? 8 : 16, column,
                                                                     plan.vectors[vector][s][0], plan.vectors[vector][s][1]));
                }
                break;
            }
            case Motion::SIXTEEN_BY_EIGHT: {
                for (int half = 0; half < 2; half++) {
                    const auto vector = static_cast<size_t>(half);
                    plan.selects[vector][s] = picture.secondAfterIntra ? 1 - parity : Uniform(0, 1);
                    plan.vectors[vector][s] = {component(codes[0], false), component(codes[1], false)};
                    inside = inside && InsideReference(plan.selects[vector][s], row * 16 + half * 8, 8, column, plan.vectors[vector][s][0],
                                                       plan.vectors[vector][s][1]);
                }
                break;
            }
            case Motion::DUAL_PRIME: {
                // The same-parity vector, the differences, and the derived opposite-parity vectors (§7.6.3.6).
                plan.vectors[0][0] = {component(codes[0], false), component(codes[1], framePicture)};
                plan.dualDifference = {Uniform(-1, 1), Uniform(-1, 1)};
                auto scaled = [](int value, int distance) {
                    const int product = value * distance;
                    return (product + (product > 0 ? 1 : 0)) >> 1;
                };
                const int horizontal = plan.vectors[0][0][0];
                const int vertical = plan.vectors[0][0][1];
                if (framePicture) {
                    for (int field = 0; field < 2; field++) {
                        const int distance = (field == 0) == picture.topFieldFirst ? 1 : 3;
                        const int derivedHorizontal = scaled(horizontal, distance) + plan.dualDifference[0];
                        const int derivedVertical = scaled(vertical, distance) + (field == 0 ? -1 : 1) + plan.dualDifference[1];
                        inside = inside && InsideReference(field, row * 8, 8, column, horizontal, vertical)
                                 && InsideReference(1 - field, row * 8, 8, column, derivedHorizontal, derivedVertical);
                    }
                } else {
                    const int derivedHorizontal = scaled(horizontal, 1) + plan.dualDifference[0];
                    const int derivedVertical = scaled(vertical, 1) + (parity == 0 ? -1 : 1) + plan.dualDifference[1];
                    inside = inside && InsideReference(parity, row * 16, 16, column, horizontal, vertical)
                             && InsideReference(1 - parity, row * 16, 16, column, derivedHorizontal, derivedVertical);
                }
                break;
            }
            }
        }
        if (inside)
            return true;
    }
    return false;
}

MacroblockPlan StreamWriter::PlanMacroblock(const Picture &picture, int row, int column)
{
    const bool framePicture = picture.structure == FRAME_PICTURE;
    for (;;) {
        MacroblockPlan plan;
        const int kind = Uniform(0, 99);
        if (picture.type == INTRA) {
            plan.intra = true;
        } else if (picture.type == PREDICTIVE) {
            plan.intra = kind < 10;
            plan.forward = kind >= 25 || picture.secondAfterIntra;
            plan.coded = !plan.forward || Chance(70);
        } else {
            plan.intra = kind < 5;
            plan.forward = kind >= 5 && kind < 75;
            plan.backward = kind >= 40;
            plan.coded = Chance(70);
        }
        if (plan.intra) {
            plan.forward = false;
            plan.backward = false;
            plan.coded = false;
        }
        plan.quantiser = (plan.intra || plan.coded) && Chance(20);
        plan.quantiserCode = Uniform(1, 8);
        // The motion type: frame pictures without frame_pred_frame_dct choose frame, field or dual prime; field
        // pictures field, 16 x 8 or dual prime. Dual prime only in P pictures of a stream that allows it, never
        // in a P field after an I field.
        plan.motion = framePicture ? Motion::FRAME : Motion::FIELD;
        if (plan.forward || plan.backward) {
            const bool dualAllowed = settings.dualPrime && picture.type == PREDICTIVE && !picture.secondAfterIntra;
            const int choice = Uniform(0, dualAllowed ? 2 : 1);
            if (framePicture && !picture.framePredictionFrameTransform)
                plan.motion = choice == 0 ? Motion::FRAME : (choice == 1 ? Motion::FIELD : Motion::DUAL_PRIME);
            else if (!framePicture)
                plan.motion = choice == 0 ? Motion::FIELD : (choice == 1 ? Motion::SIXTEEN_BY_EIGHT : Motion::DUAL_PRIME);
        }
        plan.fieldTransform = framePicture && !picture.framePredictionFrameTransform && (plan.intra || plan.coded) && Chance(50);
        plan.pattern = plan.coded ? Uniform(1, 63) : (plan.intra ? 0x3F : 0);
        if (!plan.forward && !plan.backward && !(plan.intra && picture.concealment)) {
            // A P macroblock without a vector predicts from the zero vector (from the same parity): inside always.
            return plan;
        }
        if (ChooseVectors(picture, row, column, plan))
            return plan;
    }
}

void StreamWriter::WriteMacroblock(const Picture &picture, const MacroblockPlan &plan)
{
    const bool framePicture = picture.structure == FRAME_PICTURE;
    const int type = (plan.intra ? video::MACROBLOCK_INTRA : 0) | (plan.coded ? video::MACROBLOCK_PATTERN : 0)
                     | (plan.backward ? video::MACROBLOCK_MOTION_BACKWARD : 0) | (plan.forward ? video::MACROBLOCK_MOTION_FORWARD : 0)
                     | (plan.quantiser ? video::MACROBLOCK_QUANTISER : 0);
    const Codes &codes = GetCodes();
    PutCode(writer, picture.type == INTRA ? codes.intraType : (picture.type == PREDICTIVE ? codes.predictiveType : codes.bidirectionalType), type);
    if (plan.forward || plan.backward) {
        if (framePicture && !picture.framePredictionFrameTransform)
            writer.Put(plan.motion == Motion::FIELD ? 1 : (plan.motion == Motion::DUAL_PRIME ? 3 : 2), 2);
        else if (!framePicture)
            writer.Put(plan.motion == Motion::FIELD ? 1 : (plan.motion == Motion::SIXTEEN_BY_EIGHT ? 2 : 3), 2);
    }
    if (framePicture && !picture.framePredictionFrameTransform && (plan.intra || plan.coded))
        writer.Put(plan.fieldTransform ? 1 : 0, 1);
    if (plan.quantiser)
        writer.Put(static_cast<uint32_t>(plan.quantiserCode), 5);
    if (plan.forward || (plan.intra && picture.concealment))
        WriteVectors(picture, plan, 0);
    if (plan.backward)
        WriteVectors(picture, plan, 1);
    if (plan.intra && picture.concealment)
        writer.Put(1, 1);

    // The predictors as the decoder leaves them (§7.6.3.4), and the DC predictors (§7.2.1).
    if (plan.intra && !picture.concealment)
        predictors = {};
    if (!plan.intra) {
        const int dcReset = 128 << picture.dcPrecision;
        dcPredictors = {dcReset, dcReset, dcReset};
        if (picture.type == PREDICTIVE && !plan.forward)
            predictors = {};
        lastForward = plan.forward;
        lastBackward = plan.backward;
    }

    if (plan.coded)
        PutCode(writer, codes.pattern, plan.pattern);
    for (int block = 0, mask = 0x20; block < 6; block++, mask >>= 1) {
        if ((plan.pattern & mask) != 0)
            WriteBlock(picture, plan.intra, block);
    }
}

// --- Motion vectors

void StreamWriter::WriteVectors(const Picture &picture, const MacroblockPlan &plan, int direction)
{
    const auto s = static_cast<size_t>(direction);
    const bool framePicture = picture.structure == FRAME_PICTURE;
    const Motion motion = plan.intra ? (framePicture ? Motion::FRAME : Motion::FIELD) : plan.motion;
    const bool dualPrime = motion == Motion::DUAL_PRIME;
    const bool two = (framePicture && motion == Motion::FIELD) || motion == Motion::SIXTEEN_BY_EIGHT;
    const bool fieldVectors = !framePicture || motion != Motion::FRAME;
    const int count = two ? 2 : 1;
    for (int r = 0; r < count; r++) {
        const auto vector = static_cast<size_t>(r);
        if (two || (fieldVectors && !dualPrime))
            writer.Put(static_cast<uint32_t>(plan.selects[vector][s]), 1);
        auto &predictor = predictors[vector][s];
        const auto &value = plan.vectors[vector][s];
        WriteVectorComponent(picture.fCodes[s][0], predictor[0], value[0]);
        predictor[0] = value[0];
        if (dualPrime)
            writer.PutText(plan.dualDifference[0] == 0 ? "0" : (plan.dualDifference[0] > 0 ? "10" : "11"));
        const bool halved = fieldVectors && framePicture;
        WriteVectorComponent(picture.fCodes[s][1], halved ? predictor[1] >> 1 : predictor[1], value[1]);
        predictor[1] = halved ? value[1] * 2 : value[1];
        if (dualPrime)
            writer.PutText(plan.dualDifference[1] == 0 ? "0" : (plan.dualDifference[1] > 0 ? "10" : "11"));
    }
    if (!two)
        predictors[1][s] = predictors[0][s];
}

// The difference from prediction to vector, wrapped into the f_code's range, as a motion code and residual (§7.6.3.1
// backwards).
void StreamWriter::WriteVectorComponent(int fCode, int prediction, int vector)
{
    const int rangeBits = fCode - 1;
    const int scale = 1 << rangeBits;
    int difference = vector - prediction;
    if (difference < -16 * scale)
        difference += 32 * scale;
    if (difference > 16 * scale - 1)
        difference -= 32 * scale;
    if (difference == 0) {
        PutCode(writer, GetCodes().motion, 0);
        return;
    }
    const int magnitude = std::abs(difference) - 1;
    const int code = (magnitude >> rangeBits) + 1;
    PutCode(writer, GetCodes().motion, difference < 0 ? -code : code);
    if (rangeBits > 0)
        writer.Put(static_cast<uint32_t>(magnitude & (scale - 1)), rangeBits);
}

// --- Blocks

// One coefficient: Table B-15's or B-14's code with its sign when it has one (now and then an escape anyway), an
// escape (a 6-bit run, a 12-bit level) otherwise.
void StreamWriter::WriteCoefficient(const Picture &picture, bool intra, bool first, int run, int level)
{
    const int magnitude = std::abs(level);
    const uint32_t sign = level < 0 ? 1 : 0;
    if (!Chance(15)) {
        if (intra && picture.intraTableOne) {
            for (const video::CodeText &text : video::INTRA_COEFFICIENT_ONE_CODES) {
                if (text.run == run && text.value == magnitude) {
                    writer.PutText(text.bits);
                    writer.Put(sign, 1);
                    return;
                }
            }
        } else if (run == 0 && magnitude == 1) {
            // Table B-14's '1s' for a non-intra block's first coefficient, '11s' for the others.
            writer.PutText(first && !intra ? "1" : "11");
            writer.Put(sign, 1);
            return;
        } else {
            const auto found = GetCodes().coefficient.find(run << 8 | magnitude);
            if (found != GetCodes().coefficient.end() && magnitude < 256) {
                writer.Put(found->second.bits, found->second.length);
                writer.Put(sign, 1);
                return;
            }
        }
    }
    writer.PutText("000001");
    writer.Put(static_cast<uint32_t>(run), 6);
    writer.Put(static_cast<uint32_t>(level) & 0xFFF, 12);
}

void StreamWriter::WriteBlock(const Picture &picture, bool intra, int block)
{
    int position = 0;
    if (intra) {
        // The DC: near the predictor mostly, anywhere in its precision's range now and then (§7.2.1).
        const size_t plane = block > 3 ? static_cast<size_t>(block - 3) : 0;
        const int highest = (1 << (8 + picture.dcPrecision)) - 1;
        const int predictor = dcPredictors[plane];
        const int value = Chance(10) ? Uniform(0, highest) : std::clamp(predictor + Uniform(-24, 24) * (1 << picture.dcPrecision), 0, highest);
        const int difference = value - predictor;
        int size = 0;
        while ((std::abs(difference) >> size) != 0)
            size++;
        const auto &sizes = plane == 0 ? video::DC_SIZE_LUMINANCE_MPEG2_CODES : video::DC_SIZE_CHROMINANCE_MPEG2_CODES;
        writer.PutText(sizes[size].bits);
        if (size > 0)
            writer.Put(static_cast<uint32_t>(difference > 0 ? difference : difference + (1 << size) - 1), size);
        dcPredictors[plane] = value;
        position = 1;
    }
    // A few coefficients, mostly small and early in the scan; at least one in a non-intra block. Their levels and the
    // quantiser scales are kept to what pictures of real pixels give: far beyond them a block reconstructs to values
    // well outside 0 to 255, which the standard saturates (§7.4.3, §7.5) and ffmpeg's 16-bit transform does not model.
    const int count = Uniform(intra ? 0 : 1, Chance(20) ? 20 : 4);
    bool first = true;
    for (int index = 0; index < count && position < 64; index++) {
        const int run = std::min(Chance(60) ? Uniform(0, 2) : Uniform(0, 20), 63 - position);
        int level = Chance(95) ? Uniform(1, 3) : Uniform(4, 6);
        if (Chance(50))
            level = -level;
        WriteCoefficient(picture, intra, first, run, level);
        first = false;
        position += run + 1;
    }
    // The end of the block: Table B-15's '0110', B-14's '10'.
    writer.PutText(intra && picture.intraTableOne ? "0110" : "10");
}

// --- The stream

std::vector<uint8_t> StreamWriter::Write()
{
    macroblockColumns = static_cast<int>((settings.width + 15) / 16);
    macroblockRows = settings.progressive ? static_cast<int>((settings.height + 15) / 16) : 2 * static_cast<int>((settings.height + 31) / 32);
    // Frames in decode order: with B frames, I P B B P B B ... (temporal references in display order).
    int written = 0;
    while (written < settings.frames) {
        WriteSequenceHeader();
        WriteGroupHeader();
        WriteFrame(INTRA, 0);
        written++;
        int displayed = 1;
        while (written < settings.frames && displayed < 7) {
            const int between = settings.bidirectional ? 2 : 0;
            WriteFrame(PREDICTIVE, displayed + between);
            written++;
            for (int b = 0; b < between && written < settings.frames; b++) {
                WriteFrame(BIDIRECTIONAL, displayed + b);
                written++;
            }
            displayed += between + 1;
        }
    }
    writer.StartCode(SEQUENCE_END_CODE);
    return std::move(writer.bytes);
}

}  // namespace

bool WriteTestStreams(const char *folder)
{
    // The streams: name, size, progressive, frame rate code and extension, aspect, display extension, seed, frames, B
    // frames, dual prime, field pairs (of 4 frames), repeated fields.
    const SequenceSettings streams[] = {
        {"writer_fields_720x496", 720, 496, false, 4, 0, 0, 2, true, 1, 22, true, false, 3, false},
        {"writer_dual_prime_352x288", 352, 288, false, 3, 0, 0, 2, false, 2, 22, false, true, 2, false},
        {"writer_frames_352x240", 352, 240, false, 4, 0, 0, 3, false, 3, 22, true, false, 0, false},
        {"writer_repeats_320x240", 320, 240, true, 1, 0, 0, 1, false, 4, 22, true, false, 0, true},
        {"writer_large_4112x2832", 4112, 2832, true, 2, 1, 0, 1, true, 5, 3, false, false, 0, false},
    };
    for (const SequenceSettings &settings : streams) {
        StreamWriter writer(settings);
        const std::vector<uint8_t> bytes = writer.Write();
        const std::string path = std::string(folder) + "/" + settings.name + ".m2v";
        std::FILE *file = std::fopen(path.c_str(), "wb");
        if (file == nullptr)
            return false;
        const bool complete = std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size();
        if (std::fclose(file) != 0 || !complete)
            return false;
    }
    return true;
}

}  // namespace tests::mpeg2_writer
