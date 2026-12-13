// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The shader assemblers' tests (src/graphics/shader/shader.hpp), on the build machine: vertex programs against the
// microcode vp20compiler (Mesa's encoder) made of the same NV_vertex_program text (reference_programs.h) and against words encoded
// by hand from the instruction's field table (src/graphics/shader/vertex_program_encoder.cpp), every opcode, swizzles,
// masks, relative addressing, pairing, the viewport transform, the macros, the limits and the error messages; pixel
// setups from ps.1.1 text against the combiner and texture shader words they must give. Each check prints
// "shader_host: PASS name" or "shader_host: FAIL name: why"; the exit status is the number of failures.

#include "arb_vertex_programs.h"
#include "reference_programs.h"

#include <cstdio>
#include <cstring>
#include <xodk/graphics/shader.hpp>
#include <string>
#include <vector>

using namespace xodk::graphics;
using shader::AssembleResult;

namespace {

int failures = 0;
int passes = 0;

void Check(bool passed, const std::string &name, const std::string &why = "")
{
    if (passed) {
        passes++;
        std::printf("shader_host: PASS %s\n", name.c_str());
    } else {
        failures++;
        std::printf("shader_host: FAIL %s: %s\n", name.c_str(), why.c_str());
    }
}

std::string Hex(uint32_t value)
{
    char text[16];
    std::snprintf(text, sizeof(text), "0x%08X", value);
    return text;
}

// --- Decoding an instruction (the field table, written out again independently of the encoder)

uint32_t Bits(const gpu::ProgramInstruction &instruction, int word, int shift, int bits)
{
    return (instruction.words[word] >> shift) & ((1u << bits) - 1);
}

struct Input {
    uint32_t multiplexer;
    uint32_t temporary;
    uint32_t negate;
    uint32_t swizzle;
};

Input InputOf(const gpu::ProgramInstruction &instruction, int input)
{
    switch (input) {
    case 0:
        return {Bits(instruction, 2, 26, 2), Bits(instruction, 2, 28, 4), Bits(instruction, 1, 8, 1), Bits(instruction, 1, 0, 8)};
    case 1:
        return {Bits(instruction, 2, 11, 2), Bits(instruction, 2, 13, 4), Bits(instruction, 2, 25, 1), Bits(instruction, 2, 17, 8)};
    default:
        return {Bits(instruction, 3, 28, 2), (Bits(instruction, 2, 0, 2) << 2) | Bits(instruction, 3, 30, 2), Bits(instruction, 2, 10, 1),
                Bits(instruction, 2, 2, 8)};
    }
}

// The inputs (A 1, B 2, C 4) a MAC operation reads.
uint32_t MacInputs(uint32_t operation)
{
    switch (operation) {
    case 0:
        return 0;
    case 1:
    case 13:
        return 1;
    case 3:
        return 5;
    case 4:
        return 7;
    default:
        return 3;
    }
}

// What differs, in the fields the hardware uses, between two instructions (empty: nothing). A scalar ILU operation
// (all but LIT) reads its input's x swizzle field only.
std::string Difference(const gpu::ProgramInstruction &ours, const gpu::ProgramInstruction &theirs)
{
    std::string differences;
    auto compare = [&](const char *name, uint32_t a, uint32_t b) {
        if (a != b)
            differences += std::string(name) + " " + std::to_string(a) + " vs " + std::to_string(b) + "; ";
    };
    uint32_t mac = Bits(ours, 1, 21, 4);
    uint32_t ilu = Bits(ours, 1, 25, 3);
    compare("MAC", mac, Bits(theirs, 1, 21, 4));
    compare("ILU", ilu, Bits(theirs, 1, 25, 3));
    uint32_t used = MacInputs(mac) | (ilu != 0 ? 4u : 0u);
    bool constant = false;
    bool attribute = false;
    for (int input = 0; input < 3; input++) {
        if ((used & (1u << input)) == 0)
            continue;
        Input a = InputOf(ours, input);
        Input b = InputOf(theirs, input);
        std::string prefix = std::string(1, static_cast<char>('A' + input));
        compare((prefix + " mux").c_str(), a.multiplexer, b.multiplexer);
        compare((prefix + " negate").c_str(), a.negate, b.negate);
        bool scalarOnly = input == 2 && ilu != 0 && ilu != 7 && (MacInputs(mac) & 4) == 0;
        if (scalarOnly)
            compare((prefix + " swizzle x").c_str(), a.swizzle >> 6, b.swizzle >> 6);
        else
            compare((prefix + " swizzle").c_str(), a.swizzle, b.swizzle);
        if (a.multiplexer == 1)
            compare((prefix + " temporary").c_str(), a.temporary, b.temporary);
        constant = constant || a.multiplexer == 3;
        attribute = attribute || a.multiplexer == 2;
    }
    if (constant) {
        compare("constant", Bits(ours, 1, 13, 8), Bits(theirs, 1, 13, 8));
        compare("relative", Bits(ours, 3, 1, 1), Bits(theirs, 3, 1, 1));
    }
    if (attribute)
        compare("attribute", Bits(ours, 1, 9, 4), Bits(theirs, 1, 9, 4));
    uint32_t macMask = Bits(ours, 3, 24, 4);
    uint32_t iluMask = Bits(ours, 3, 16, 4);
    uint32_t outputMask = Bits(ours, 3, 12, 4);
    compare("MAC mask", macMask, Bits(theirs, 3, 24, 4));
    compare("ILU mask", iluMask, Bits(theirs, 3, 16, 4));
    compare("output mask", outputMask, Bits(theirs, 3, 12, 4));
    if (macMask != 0 || (iluMask != 0 && mac == 0))
        compare("temporary", Bits(ours, 3, 20, 4), Bits(theirs, 3, 20, 4));
    if (outputMask != 0) {
        compare("output register", Bits(ours, 3, 11, 1), Bits(theirs, 3, 11, 1));
        compare("output address", Bits(ours, 3, 3, 8), Bits(theirs, 3, 3, 8));
        compare("output from ILU", Bits(ours, 3, 2, 1), Bits(theirs, 3, 2, 1));
    }
    compare("final", Bits(ours, 3, 0, 1), Bits(theirs, 3, 0, 1));
    return differences;
}

constexpr shader::VertexProgramOptions PLAIN = {false, false};
constexpr shader::VertexProgramOptions PAIRED = {false, true};

// Assembles text and expects result (and, when given, the diagnostic's line and the start of its message).
void ExpectResult(const char *name, const char *text, AssembleResult expected, const shader::VertexProgramOptions &options = PLAIN, uint32_t line = 0,
                  const char *message = nullptr)
{
    shader::VertexProgram program;
    AssembleResult result = program.Assemble(text, options);
    const shader::Diagnostic &diagnostic = program.GetDiagnostic();
    bool passed = result == expected && (line == 0 || diagnostic.line == line) && (message == nullptr || std::strstr(diagnostic.message, message) != nullptr);
    Check(passed, name, std::string(shader::DescribeAssembleResult(result)) + ": " + diagnostic.message);
}

// Assembles text and expects exactly the words.
void ExpectWords(const char *name, const char *text, std::initializer_list<uint32_t> words, const shader::VertexProgramOptions &options = PLAIN)
{
    shader::VertexProgram program;
    AssembleResult result = program.Assemble(text, options);
    if (result != AssembleResult::SUCCESS) {
        Check(false, name, program.GetDiagnostic().message);
        return;
    }
    std::vector<uint32_t> expected(words);
    std::string why;
    if (program.GetSlotCount() * 4 != expected.size())
        why = "slots " + std::to_string(program.GetSlotCount()) + ", expected " + std::to_string(expected.size() / 4);
    for (uint32_t index = 0; why.empty() && index < expected.size(); index++) {
        uint32_t word = program.GetInstructions()[index / 4].words[index % 4];
        if (word != expected[index])
            why = "word " + std::to_string(index) + " is " + Hex(word) + ", expected " + Hex(expected[index]);
    }
    Check(why.empty(), name, why);
}

shader::VertexProgram Assembled(const char *text, const shader::VertexProgramOptions &options = PLAIN)
{
    shader::VertexProgram program;
    if (program.Assemble(text, options) != AssembleResult::SUCCESS)
        std::printf("shader_host: (assembling failed: %s)\n", program.GetDiagnostic().message);
    return program;
}

// --- Vertex programs against vp20compiler

void TestReferencePrograms()
{
    for (const ReferenceProgram &reference : REFERENCE_PROGRAMS) {
        shader::VertexProgram program;
        AssembleResult result = program.Assemble(reference.text, PLAIN);
        std::string why;
        if (result != AssembleResult::SUCCESS)
            why = program.GetDiagnostic().message;
        else if (program.GetSlotCount() != reference.slots)
            why = "slots " + std::to_string(program.GetSlotCount()) + ", vp20compiler " + std::to_string(reference.slots);
        for (uint32_t slot = 0; why.empty() && slot < reference.slots; slot++) {
            gpu::ProgramInstruction theirs;
            memcpy(theirs.words, reference.words + slot * 4, 16);
            std::string difference = Difference(program.GetInstructions()[slot], theirs);
            if (!difference.empty())
                why = "slot " + std::to_string(slot) + ": " + difference;
        }
        Check(why.empty(), std::string("reference ") + reference.name + " matches vp20compiler", why);
    }
    shader::VertexProgram mesh = Assembled(MESH_TEXT);
    Check(mesh.FindConstant("m_proj") == 8 && mesh.FindConstant("light_ambient") == 15 && !mesh.FindConstant("I.pos").has_value(),
          "cgc #var lines name constants");
    const shader::ConstantSymbols &symbols = mesh.GetSymbols();
    Check(symbols.definedCount == 1 && symbols.defined[0].registerNumber == 16 && symbols.defined[0].value[2] == 64.0f, "cgc #const lines define values");
    shader::VertexProgram paired = Assembled(MESH_TEXT, PAIRED);
    Check(paired.GetSlotCount() > 0 && paired.GetSlotCount() < mesh.GetSlotCount(), "pairing shortens the mesh program",
          std::to_string(paired.GetSlotCount()) + " slots, " + std::to_string(mesh.GetSlotCount()) + " unpaired");
}

// --- Words encoded by hand

void TestHandEncodedWords()
{
    ExpectWords("mov oPos, v0", "vs.1.1\nmov oPos, v0\n", {0x00000000, 0x0020001B, 0x0836106C, 0x2070F801});
    // The viewport transform: mul oPos.xyz, r12, c-38 + rcc r1.x, r12.w; mad oPos.xyz, r12, r1.x, c-37.
    ExpectWords("viewport transform", "vs.1.1\nmov oPos, v0\n",
                {0x00000000, 0x0020001B, 0x0836106C, 0x2070F800, 0x00000000, 0x0647401B, 0xC4361BFF, 0x1078E800, 0x00000000, 0x0087601B, 0xC400286C,
                 0x3070E801},
                shader::VertexProgramOptions{});
    ExpectWords("mul and rcp share a slot", "vs.1.1\nmul r0, v0, c0\nrcp r1.x, v0.w\nmov oPos, r0\n",
                {0x00000000, 0x044C001B, 0x08361BFC, 0x2F0807F8, 0x00000000, 0x0020001B, 0x0436106C, 0x2070F801}, PAIRED);
    ExpectWords("a0.x and c[a0.x + 5]", "vs.1.1\nmov a0.x, v1.x\nmov oPos, c[a0.x + 5]\n",
                {0x00000000, 0x01A00200, 0x0836106C, 0x207007F8, 0x00000000, 0x002CA01B, 0x0C36106C, 0x2070F803});
    ExpectWords("c[5 + a0.x] is c[a0.x + 5]", "vs.1.1\nmov a0.x, v1.x\nmov oPos, c[5 + a0.x]\n",
                {0x00000000, 0x01A00200, 0x0836106C, 0x207007F8, 0x00000000, 0x002CA01B, 0x0C36106C, 0x2070F803});
    ExpectWords("NV A0.x - 2", "!!VP1.0\nARL A0.x, v[1].x;\nMOV o[HPOS], c[A0.x - 2];\nEND\n",
                {0x00000000, 0x01A00200, 0x0836106C, 0x207007F8, 0x00000000, 0x002BC01B, 0x0C36106C, 0x2070F803});
    // Negation and a swizzle: -v0.wzyx is A_NEG and 0xE4; c-96 is slot 0; r12 reads oPos.
    ExpectWords("negate and swizzle", "vs.1.1\nmov oPos, -v0.wzyx\n", {0x00000000, 0x002001E4, 0x0836106C, 0x2070F801});
    ExpectWords("c-96 is slot 0", "vs.1.1\nmov oPos, c-96\n", {0x00000000, 0x0020001B, 0x0C36106C, 0x2070F801});
    ExpectWords("r12 reads oPos", "vs.1.1\nmov oPos, v0\nmov oD0, r12.x\n",
                {0x00000000, 0x0020001B, 0x0836106C, 0x2070F800, 0x00000000, 0x00200000, 0xC436106C, 0x2070F819});
    ExpectWords("ILU writes an output", "vs.1.1\nrcp oT3.w, r1.x\n", {0x00000000, 0x0400001B, 0x08361000, 0x50701865});
}

// Every vs.1.1 instruction against its NV_vertex_program twin, which the reference program checks against vp20compiler.
void TestDirect3DMatchesNv()
{
    struct Twin {
        const char *direct3D;
        const char *nv;
    };
    constexpr Twin TWINS[] = {
        {"mov r0, v0", "MOV R0, v[0];"},           {"add r0, -r1, c3", "ADD R0, -R1, c[3];"},     {"mul r1.xy, r0.yxzw, c5", "MUL R1.xy, R0.yxzw, c[5];"},
        {"mad r3.w, v2.z, c2, r2", "MAD R3.w, v[2].z, c[2], R2;"}, {"rcp r4.x, r3.w", "RCP R4.x, R3.w;"}, {"rsq r4.y, -c7.z", "RSQ R4.y, -c[7].z;"},
        {"dp3 r5.x, r0, v0", "DP3 R5.x, R0, v[0];"},  {"dp4 r5.y, r0, c95", "DP4 R5.y, R0, c[95];"},   {"dst r6, r0, r1", "DST R6, R0, R1;"},
        {"lit r7, r6", "LIT R7, R6;"},               {"min r8.z, r7, c0", "MIN R8.z, R7, c[0];"},    {"max r9, r8, -v3", "MAX R9, R8, -v[3];"},
        {"slt r10, r9, r0.wzyx", "SLT R10, R9, R0.wzyx;"}, {"sge r11, r10, c1.xxyy", "SGE R11, R10, c[1].xxyy;"}, {"expp r0, v4.x", "EXP R0, v[4].x;"},
        {"logp r1, r0.y", "LOG R1, R0.y;"},           {"dph r2.x, r1, c2", "DPH R2.x, R1, c[2];"},    {"rcc r3, r2.x", "RCC R3, R2.x;"},
        {"mov oD1.xz, r2", "MOV o[COL1].xz, R2;"},    {"mov oB0, r1", "MOV o[BFC0], R1;"},          {"mov oB1, r1", "MOV o[BFC1], R1;"},
        {"mov oFog.x, r1.w", "MOV o[FOGC].x, R1.w;"}, {"mov oPts.x, r1", "MOV o[PSIZ].x, R1;"},     {"mov oT0, v9", "MOV o[TEX0], v[8];"},
        {"mov oT3, v12", "MOV o[TEX3], v[11];"},     {"sub r0, r1, c2", "SUB R0, R1, c[2];"},       {"mov r0, v2.w", "MOV R0, v[NRML].w;"},
    };
    for (const Twin &twin : TWINS) {
        std::string direct3D = std::string("vs.1.1\n") + twin.direct3D + "\n";
        std::string nv = std::string("!!VP1.1\n") + twin.nv + "\nEND\n";
        shader::VertexProgram a = Assembled(direct3D.c_str());
        shader::VertexProgram b = Assembled(nv.c_str());
        bool same = a.GetSlotCount() == 1 && b.GetSlotCount() == 1 && memcmp(a.GetInstructions(), b.GetInstructions(), 16) == 0;
        Check(same, std::string("vs.1.1 \"") + twin.direct3D + "\" = NV \"" + twin.nv + "\"",
              a.GetSlotCount() ? Hex(a.GetInstructions()[0].words[1]) + " " + Hex(a.GetInstructions()[0].words[2]) + " " + Hex(a.GetInstructions()[0].words[3])
                               : "did not assemble");
    }
    // SUB is ADD with C negated; ABS is MAX with the source and its negation.
    shader::VertexProgram sub = Assembled("vs.1.1\nsub r0, r1, c2\n");
    const gpu::ProgramInstruction &add = sub.GetInstructions()[0];
    Check(Bits(add, 1, 21, 4) == 3 && InputOf(add, 2).negate == 1 && InputOf(add, 2).multiplexer == 3, "sub is add with -C");
    shader::VertexProgram absolute = Assembled("!!VP1.1\nABS R0, v[0];\nEND\n");
    const gpu::ProgramInstruction &maximum = absolute.GetInstructions()[0];
    Check(Bits(maximum, 1, 21, 4) == 10 && InputOf(maximum, 0).negate == 0 && InputOf(maximum, 1).negate == 1 && InputOf(maximum, 1).multiplexer == 2,
          "ABS is MAX of v and -v");
}

// --- Macros

void TestMacros()
{
    shader::VertexProgram matrix = Assembled("vs.1.1\nm4x4 oPos, v0, c4\n");
    bool rows = matrix.GetSlotCount() == 4;
    for (uint32_t row = 0; rows && row < 4; row++) {
        const gpu::ProgramInstruction &slot = matrix.GetInstructions()[row];
        rows = Bits(slot, 1, 21, 4) == 7 && Bits(slot, 1, 13, 8) == 100 + row && Bits(slot, 3, 12, 4) == (8u >> row);
    }
    Check(rows, "m4x4 is four dp4, one row each");
    shader::VertexProgram threeByTwo = Assembled("vs.1.1\nm3x2 r0.xy, v2, c10\n");
    Check(threeByTwo.GetSlotCount() == 2 && Bits(threeByTwo.GetInstructions()[1], 1, 21, 4) == 5 && Bits(threeByTwo.GetInstructions()[1], 1, 13, 8) == 107,
          "m3x2 is two dp3");
    shader::VertexProgram fourByThree = Assembled("vs.1.1\nm4x3 r0.xyz, v0, c0\n");
    shader::VertexProgram threeByFour = Assembled("vs.1.1\nm3x4 r0, v0, c0\n");
    shader::VertexProgram threeByThree = Assembled("vs.1.1\nm3x3 r0.xyz, v0, c0\n");
    Check(fourByThree.GetSlotCount() == 3 && threeByFour.GetSlotCount() == 4 && threeByThree.GetSlotCount() == 3
              && Bits(threeByFour.GetInstructions()[3], 1, 21, 4) == 5,
          "m4x3, m3x4 and m3x3");
    ExpectResult("m4x4 cannot write its source", "vs.1.1\nm4x4 r0, r0, c0\n", AssembleResult::INVALID_REGISTER, PLAIN, 2, "cannot write a register it reads");
    ExpectResult("m4x3 writes xyz only", "vs.1.1\nm4x3 r0, v0, c0\n", AssembleResult::INVALID_SWIZZLE, PLAIN, 2);
    ExpectResult("m4x4 runs past c95", "vs.1.1\nm4x4 r0, v0, c93\n", AssembleResult::INVALID_REGISTER, PLAIN, 2);

    // frc r0.xy: exp r11.y, v0.x; mov r0.x, r11.y; exp r0.y, v0.y.
    shader::VertexProgram fraction = Assembled("vs.1.1\nfrc r0.xy, v0\n");
    const gpu::ProgramInstruction *slots = fraction.GetInstructions();
    Check(fraction.GetSlotCount() == 3 && Bits(slots[0], 1, 25, 3) == 5 && Bits(slots[0], 3, 20, 4) == 11 && Bits(slots[0], 3, 16, 4) == 4
              && Bits(slots[1], 1, 21, 4) == 1 && Bits(slots[1], 3, 24, 4) == 8 && Bits(slots[2], 1, 25, 3) == 5 && Bits(slots[2], 3, 16, 4) == 4
              && (Bits(slots[2], 2, 2, 8) >> 6) == 1,
          "frc is exp's fraction");
    shader::VertexProgram exponent = Assembled("vs.1.1\nexp r0, v0.x\n");
    Check(exponent.GetSlotCount() == 2 && Bits(exponent.GetInstructions()[0], 1, 25, 3) == 5 && Bits(exponent.GetInstructions()[0], 3, 16, 4) == 2
              && Bits(exponent.GetInstructions()[1], 1, 0, 8) == 0xAA,
          "exp is expp's z in every component");
    shader::VertexProgram logarithm = Assembled("vs.1.1\nlog oFog.x, v0.x\n");
    Check(logarithm.GetSlotCount() == 2 && Bits(logarithm.GetInstructions()[0], 1, 25, 3) == 6 && Bits(logarithm.GetInstructions()[0], 3, 20, 4) == 11
              && Bits(logarithm.GetInstructions()[1], 3, 3, 8) == 5,
          "log into an output goes through a free temporary");
    std::string allTemporaries = "vs.1.1\n";
    for (int index = 0; index < 12; index++)
        allTemporaries += "mov r" + std::to_string(index) + ", v0\n";
    allTemporaries += "frc r0.x, v0\n";
    ExpectResult("frc needs a free temporary", allTemporaries.c_str(), AssembleResult::NO_FREE_TEMPORARY, PLAIN, 14);
    ExpectResult("a macro cannot be paired", "vs.1.1\nrcp r1.x, v0.x\n+m4x4 r0, v0, c0\n", AssembleResult::PAIRING_IMPOSSIBLE, PLAIN, 3);
}

// --- Pairing

void TestPairing()
{
    shader::VertexProgram explicitPair = Assembled("vs.1.1\nmul oPos.xyz, r12, c-38\n+rcc r1.x, r12.w\nmad oPos.xyz, r12, r1.x, c-37\n");
    Check(explicitPair.GetSlotCount() == 2 && Bits(explicitPair.GetInstructions()[0], 1, 25, 3) == 3, "'+' pairs as written (the Xbox viewport idiom)");
    ExpectResult("'+' with two MAC instructions", "vs.1.1\nmul r0, v0, c0\n+mul r2, v0, c0\n", AssembleResult::PAIRING_IMPOSSIBLE, PLAIN, 3,
                 "both are MAC instructions");
    ExpectResult("'+' ILU writing r2", "vs.1.1\nmul r0, v0, c0\n+rcp r2.x, v0.w\n", AssembleResult::PAIRING_IMPOSSIBLE, PLAIN, 3, "can only write r1");
    // A '+' pair reads its sources before either writes, as on the Xbox; without '+' the program's order holds.
    ExpectResult("'+' reads before the pair writes", "vs.1.1\nmul r0, v0, c0\n+rcp r1.x, r0.w\n", AssembleResult::SUCCESS);
    ExpectResult("'+' with two constants", "vs.1.1\nmul r0, v0, c0\n+rcp r1.x, c1.w\n", AssembleResult::PAIRING_IMPOSSIBLE, PLAIN, 3, "different constants");
    ExpectResult("'+' with add", "vs.1.1\nadd r0, v0, c0\n+rcp r1.x, v0.w\n", AssembleResult::PAIRING_IMPOSSIBLE, PLAIN, 3, "needs the input");
    ExpectResult("'+' on the first line", "vs.1.1\n+rcp r1.x, v0.w\n", AssembleResult::PAIRING_IMPOSSIBLE, PLAIN, 2);
    // Automatic pairing leaves dependent and illegal pairs alone.
    shader::VertexProgram dependent = Assembled("vs.1.1\nmul r0, v0, c0\nrcp r1.x, r0.w\nmov oPos, r1\n", PAIRED);
    Check(dependent.GetSlotCount() == 3, "a dependent rcp is not paired");
    shader::VertexProgram output = Assembled("vs.1.1\nmov oD0, v3\nrcp oFog.x, v0.w\nmov oPos, v0\n", PAIRED);
    Check(output.GetSlotCount() == 3, "two output writes are not paired");
    shader::VertexProgram independent = Assembled("vs.1.1\nmov oD0, v3\nrcp r1.x, v3.w\nmov oPos, r1\n", PAIRED);
    Check(independent.GetSlotCount() == 2 && Bits(independent.GetInstructions()[0], 3, 2, 1) == 0,
          "an output write and an r1 write pair, MAC writing the output");
}

// --- Limits and errors

void TestErrors()
{
    ExpectResult("no version", "mov r0, v0\n", AssembleResult::NO_VERSION, PLAIN, 1);
    ExpectResult("vs.2.0 is not supported", "vs.2.0\nmov oPos, v0\n", AssembleResult::UNSUPPORTED);
    ExpectResult("ARB text without result.position", "!!ARBvp1.0\nEND\n", AssembleResult::POSITION_NOT_WRITTEN);
    ExpectResult("comments before the version", "; a comment\n// another\nvs.1.1\nmov oPos, v0\n", AssembleResult::SUCCESS);
    ExpectResult("two constants", "vs.1.1\nmad r0, c0, v0, c1\n", AssembleResult::TOO_MANY_CONSTANTS, PLAIN, 2,
                 "line 2, column 1: mad reads c0 and c1: an instruction reads one constant");
    ExpectResult("the same constant twice", "!!VP1.1\nDP3 R1.y, c[12], c[12];\nEND\n", AssembleResult::SUCCESS);
    ExpectResult("two attributes", "vs.1.1\nadd r0, v0, v1\n", AssembleResult::TOO_MANY_ATTRIBUTES, PLAIN, 2, "reads v0 and v1");
    ExpectResult("a relative and a direct constant", "vs.1.1\nmov a0.x, v0.x\nadd r0, c[a0.x], c0\n", AssembleResult::TOO_MANY_CONSTANTS, PLAIN, 3);
    ExpectResult("r12 is read-only", "vs.1.1\nmov r12, v0\n", AssembleResult::INVALID_REGISTER, PLAIN, 2);
    ExpectResult("r13", "vs.1.1\nmov r0, r13\n", AssembleResult::INVALID_REGISTER, PLAIN, 2);
    ExpectResult("c96", "vs.1.1\nmov r0, c96\n", AssembleResult::INVALID_REGISTER, PLAIN, 2, "c-96 to c95");
    ExpectResult("c-97", "vs.1.1\nmov r0, c-97\n", AssembleResult::INVALID_REGISTER, PLAIN, 2);
    ExpectResult("c[a0.x + 100]", "vs.1.1\nmov a0.x, v0.x\nmov r0, c[a0.x + 100]\n", AssembleResult::INVALID_REGISTER, PLAIN, 3);
    ExpectResult("v16", "vs.1.1\nmov r0, v16\n", AssembleResult::INVALID_REGISTER, PLAIN, 2);
    ExpectResult("oT4", "vs.1.1\nmov oT4, v0\n", AssembleResult::INVALID_REGISTER, PLAIN, 2);
    ExpectResult("o[TEX4]", "!!VP1.0\nMOV o[TEX4], v[0];\nEND\n", AssembleResult::INVALID_REGISTER, PLAIN, 2);
    shader::VertexProgram texture7 = Assembled("!!VP1.0\nMOV o[HPOS], v[15];\nEND\n");
    Check(texture7.GetSlotCount() == 1 && Bits(texture7.GetInstructions()[0], 1, 9, 4) == 8, "v[15] (TEX7) is attribute 8, as generic attribute 15");
    ExpectResult("write mask order", "vs.1.1\nmov r0.yx, v0\n", AssembleResult::INVALID_SWIZZLE, PLAIN, 2);
    ExpectResult("a swizzle letter", "vs.1.1\nmov r0, v0.xq\n", AssembleResult::INVALID_SWIZZLE, PLAIN, 2);
    ExpectResult("rcp needs one component", "vs.1.1\nrcp r0, v0\n", AssembleResult::INVALID_SWIZZLE, PLAIN, 2, "reads one component");
    ExpectResult("RCP with a vector swizzle", "!!VP1.0\nRCP R0, v[0].xyzw;\nEND\n", AssembleResult::INVALID_SWIZZLE, PLAIN, 2);
    ExpectResult("a0.x is written by mov only", "vs.1.1\nadd a0.x, v0, v1\n", AssembleResult::INVALID_REGISTER, PLAIN, 2);
    ExpectResult("A0.y", "!!VP1.0\nARL A0.y, v[0].x;\nEND\n", AssembleResult::INVALID_SWIZZLE, PLAIN, 2);
    ExpectResult("unknown instruction", "vs.1.1\nfoo r0, v0\n", AssembleResult::UNKNOWN_INSTRUCTION, PLAIN, 2, "\"foo\"");
    ExpectResult("DPH needs VP1.1", "!!VP1.0\nDPH R0, v[0], c[0];\nEND\n", AssembleResult::UNKNOWN_INSTRUCTION, PLAIN, 2, "!!VP1.1");
    ExpectResult("no END", "!!VP1.0\nMOV o[HPOS], v[0];\n", AssembleResult::SYNTAX_ERROR, PLAIN, 0, "no END");
    ExpectResult("a missing semicolon", "!!VP1.0\nMOV o[HPOS], v[0]\nEND\n", AssembleResult::SYNTAX_ERROR, PLAIN, 3, "';'");
    ExpectResult("a missing operand", "vs.1.1\nmul r0, v0\n", AssembleResult::SYNTAX_ERROR, PLAIN, 2, "line ends");
    ExpectResult("NV_position_invariant", "!!VP1.1\nOPTION NV_position_invariant;\nEND\n", AssembleResult::UNSUPPORTED, PLAIN, 2);
    ExpectResult("no oPos with the viewport transform", "vs.1.1\nmov oD0, v0\n", AssembleResult::POSITION_NOT_WRITTEN, shader::VertexProgramOptions{});
    ExpectResult("no instructions", "vs.1.1\n", AssembleResult::SYNTAX_ERROR);

    std::string slots134 = "vs.1.1\n";
    for (int index = 0; index < 134; index++)
        slots134 += "mov oPos, v0\n";
    ExpectResult("134 instructions and the transform fill 136 slots", slots134.c_str(), AssembleResult::SUCCESS, shader::VertexProgramOptions{});
    std::string slots135 = slots134 + "mov oPos, v0\n";
    ExpectResult("135 and the transform do not fit", slots135.c_str(), AssembleResult::TOO_MANY_INSTRUCTIONS, shader::VertexProgramOptions{}, 0, "137 slots");
    ExpectResult("136 without the transform fit", (slots135 + "mov oPos, v0\n").c_str(), AssembleResult::SUCCESS);
    ExpectResult("137 do not", (slots135 + "mov oPos, v0\nmov oPos, v0\n").c_str(), AssembleResult::TOO_MANY_INSTRUCTIONS);

    shader::VertexProgram failed;
    static_cast<void>(failed.Assemble("vs.1.1\nmov oPos, v0\n", PLAIN));
    static_cast<void>(failed.Assemble("vs.1.1\nbad\n", PLAIN));
    Check(failed.GetSlotCount() == 0 && !failed.FindConstant("x").has_value(), "a failed assembly leaves the program empty");
}

// --- Constants by name

void TestConstants()
{
    shader::VertexProgram program = Assembled("vs.1.1\n; constant world c4 4\n; constant light c-10\n# constant tint c[8]\ndef c9, 1, -0.5, 2.5e1, 0\n"
                                              "dcl_position v0\nm4x4 oPos, v0, c4\n");
    const shader::ConstantSymbols &symbols = program.GetSymbols();
    Check(program.FindConstant("world") == 4 && program.FindConstant("light") == -10 && program.FindConstant("tint") == 8 && symbols.names[0].count == 4,
          "constant directives name registers");
    Check(symbols.definedCount == 1 && symbols.defined[0].registerNumber == 9 && symbols.defined[0].value[1] == -0.5f && symbols.defined[0].value[2] == 25.0f,
          "def defines a value");
    ExpectResult("a named constant past c95", "vs.1.1\n; constant world c94 4\nmov oPos, v0\n", AssembleResult::INVALID_REGISTER, PLAIN, 2);
    ExpectResult("a name twice", "vs.1.1\n; constant a c0\n; constant a c1\nmov oPos, v0\n", AssembleResult::SYNTAX_ERROR, PLAIN, 3, "twice");
    ExpectResult("a directive's count", "vs.1.1\n; constant world c4 4x\nmov oPos, v0\n", AssembleResult::SYNTAX_ERROR, PLAIN, 2, "count");
    shader::VertexProgram commented = Assembled("vs.1.1\n; constant wave c4  ; frequency, time\n; constant light c5 2 the light's colours\nmov oPos, v0\n");
    Check(commented.FindConstant("wave") == 4 && commented.FindConstant("light") == 5 && commented.GetSymbols().names[1].count == 2,
          "commentary after a directive");
    ExpectResult("prose is not a directive", "vs.1.1\n; constant c4 holds the colour\nmov oPos, v0\n", AssembleResult::SUCCESS);
    ExpectResult("def of a temporary", "vs.1.1\ndef r0, 1, 1, 1, 1\nmov oPos, v0\n", AssembleResult::INVALID_REGISTER, PLAIN, 2);
}

// --- Pixel setups

std::vector<uint32_t> Written(const shader::PixelSetup &setup)
{
    std::vector<uint32_t> words(shader::PixelSetup::BIND_WORDS + 16, 0xDEADBEEF);
    gpu::PushBuffer push(words.data());
    setup.Write(push);
    words.resize(static_cast<size_t>(push.Cursor() - words.data()));
    return words;
}

// The parameter of method in the words Write wrote (method headers are found by walking the counts).
uint32_t MethodValue(const std::vector<uint32_t> &words, uint32_t method)
{
    size_t index = 0;
    while (index < words.size()) {
        uint32_t header = words[index];
        uint32_t first = header & 0x1FFC;
        uint32_t count = (header >> 18) & 0x7FF;
        if (method >= first && method < first + count * 4)
            return words[index + 1 + (method - first) / 4];
        index += 1 + count;
    }
    return 0xFFFFFFFF;
}

shader::PixelSetup PixelAssembled(const char *text, const shader::PixelSetupOptions &options = {})
{
    shader::PixelSetup setup;
    if (setup.Assemble(text, options) != AssembleResult::SUCCESS)
        std::printf("shader_host: (assembling failed: %s)\n", setup.GetDiagnostic().message);
    return setup;
}

void ExpectPixelResult(const char *name, const char *text, AssembleResult expected, uint32_t line = 0, const char *message = nullptr)
{
    shader::PixelSetup setup;
    AssembleResult result = setup.Assemble(text);
    const shader::Diagnostic &diagnostic = setup.GetDiagnostic();
    bool passed = result == expected && (line == 0 || diagnostic.line == line) && (message == nullptr || std::strstr(diagnostic.message, message) != nullptr);
    Check(passed, name, std::string(shader::DescribeAssembleResult(result)) + ": " + diagnostic.message);
}

void ExpectMethod(const char *name, const std::vector<uint32_t> &words, uint32_t method, uint32_t expected)
{
    uint32_t value = MethodValue(words, method);
    Check(value == expected, name, Hex(value) + ", expected " + Hex(expected));
}

void TestPixelSetups()
{
    // tex t0; mul r0, t0, v0: one stage, A = t0 (signed identity), B = v0; the final combiner passes r0.
    std::vector<uint32_t> modulate = Written(PixelAssembled("ps.1.1\ntex t0\nmul r0, t0, v0\n"));
    Check(modulate.size() <= shader::PixelSetup::BIND_WORDS, "Write stays within BIND_WORDS", std::to_string(modulate.size()));
    ExpectMethod("mul: colour inputs", modulate, NV097_SET_COMBINER_COLOR_ICW, 0xC8C40000);
    ExpectMethod("mul: alpha inputs", modulate, NV097_SET_COMBINER_ALPHA_ICW, 0xD8D40000);
    ExpectMethod("mul: colour output", modulate, NV097_SET_COMBINER_COLOR_OCW, 0x000000C0);
    ExpectMethod("mul: alpha output", modulate, NV097_SET_COMBINER_ALPHA_OCW, 0x000000C0);
    ExpectMethod("mul: stage 1 unused", modulate, NV097_SET_COMBINER_COLOR_ICW + 4, 0);
    ExpectMethod("one stage, mux on the MSB, constants per stage", modulate, NV097_SET_COMBINER_CONTROL, 0x00011101);
    ExpectMethod("final combiner D = r0", modulate, NV097_SET_COMBINER_SPECULAR_FOG_CW0, 0x0000000C);
    ExpectMethod("final combiner G = r0.a", modulate, NV097_SET_COMBINER_SPECULAR_FOG_CW1, 0x00001C00);
    ExpectMethod("tex is 2D projective", modulate, NV097_SET_SHADER_STAGE_PROGRAM, 0x00000001);

    // The bump-map ripple: texbem in stage 1, co-issued colour and alpha.
    shader::PixelSetup ripple = PixelAssembled("ps.1.1\ntex t0\ntexbem t1, t0\nmov r0.rgb, t1\n+mov r0.a, t0\n");
    std::vector<uint32_t> rippleWords = Written(ripple);
    Check(ripple.stageCount == 1, "a co-issued pair is one stage");
    ExpectMethod("texbem in stage 1", rippleWords, NV097_SET_SHADER_STAGE_PROGRAM, 0x000000C1);
    ExpectMethod("mov r0.rgb, t1", rippleWords, NV097_SET_COMBINER_COLOR_ICW, 0xC9200000);
    ExpectMethod("+mov r0.a, t0", rippleWords, NV097_SET_COMBINER_ALPHA_ICW, 0xD8200000);
    ripple.textureStages[1].bumpMatrix[0] = 0.5f;
    ripple.textureStages[1].bumpMatrix[2] = 0.25f;
    rippleWords = Written(ripple);
    ExpectMethod("bump matrix m00", rippleWords, NV097_SET_TEXTURE_SET_BUMP_ENV_MAT + 64, 0x3F000000);
    ExpectMethod("bump matrix m10 goes last", rippleWords, NV097_SET_TEXTURE_SET_BUMP_ENV_MAT + 64 + 12, 0x3E800000);

    // Modifiers and operations.
    shader::PixelSetup arithmetic = PixelAssembled("ps.1.1\ndef c2, 1, 0.5, 0, 1\ntex t0\ntex t1\nadd_x2 r1, t0_bx2, -t1_bias\nsub_sat r0, 1-r1, c2\n"
                                                   "lrp r0.rgb, v0, t0, r0\n+mad_d2 r0.a, t1.a, v1.b, -r0.b\ndp3 r1, t0_bx2, t1_bx2\ncnd r0, r0.a, r1, t0\n");
    std::vector<uint32_t> math = Written(arithmetic);
    Check(arithmetic.stageCount == 5, "five stages", std::to_string(arithmetic.stageCount));
    ExpectMethod("add_x2: t0_bx2 + 1 * -t1_bias", math, NV097_SET_COMBINER_COLOR_ICW, 0x4820A920);
    ExpectMethod("add_x2: sum to r1, times two", math, NV097_SET_COMBINER_COLOR_OCW, 0x00010D00);
    ExpectMethod("sub_sat: 1-r1 and c2 (constant 0)", math, NV097_SET_COMBINER_COLOR_ICW + 4, 0x2D200140);
    ExpectMethod("c2 is stage 1's constant 0", math, NV097_SET_COMBINER_FACTOR0 + 4, 0xFFFF8000);
    ExpectMethod("lrp: v0 * t0 + (1 - v0) * r0 (r0 saturated)", math, NV097_SET_COMBINER_COLOR_ICW + 8, 0xC4C8240C);
    ExpectMethod("mad_d2 alpha: t1.a * v1.b + -r0.b * 1", math, NV097_SET_COMBINER_ALPHA_ICW + 8, 0xD9C5EC20);
    ExpectMethod("mad_d2 alpha: halved", math, NV097_SET_COMBINER_ALPHA_OCW + 8, 0x00030C00);
    ExpectMethod("dp3 rgba: dot product, blue to alpha", math, NV097_SET_COMBINER_COLOR_OCW + 12, 0x000820D0);
    ExpectMethod("dp3: alpha portion unused", math, NV097_SET_COMBINER_ALPHA_OCW + 12, 0);
    ExpectMethod("cnd: AB = t0, CD = r1, mux", math, NV097_SET_COMBINER_COLOR_OCW + 16, 0x00004C00);
    ExpectMethod("cnd: inputs", math, NV097_SET_COMBINER_COLOR_ICW + 16, 0xC820CD20);

    shader::PixelSetup constants = PixelAssembled("ps.1.1\nmul r0, c3, c5\n");
    const float color[4] = {1.0f, 0.0f, 0.0f, 0.5f};
    Check(constants.SetConstant(5, color) && constants.stages[0].constant1 == 0x80FF0000 && constants.stages[0].constant0 == 0,
          "SetConstant fills the stages reading it");
    Check(!constants.SetConstant(8, color), "c8 is not a pixel constant");

    shader::PixelSetupOptions cube;
    cube.textures[0] = shader::TextureKind::CUBE_MAP;
    std::vector<uint32_t> reflect = Written(PixelAssembled("ps.1.1\ntex t0\ntexm3x3pad t1, t0_bx2\ntexm3x3pad t2, t0_bx2\ntexm3x3vspec t3, t0_bx2\n"
                                                           "mov r0, t3\n",
                                                           cube));
    ExpectMethod("cube map, two dot products, reflection", reflect, NV097_SET_SHADER_STAGE_PROGRAM, 0x00064623);
    ExpectMethod("_bx2 reads dot products signed", reflect, NV097_SET_DOT_RGBMAPPING, 0x00000111);
    ExpectMethod("stages 2 and 3 read stage 0", reflect, NV097_SET_SHADER_OTHER_STAGE_INPUT, 0x00000000);
    std::vector<uint32_t> dependent = Written(PixelAssembled("ps.1.1\ntex t0\ntexcoord t1\ntexreg2gb t2, t1\ntexkill t3\nmov r0, t2\n"));
    ExpectMethod("texcoord, texreg2gb reading t1, texkill", dependent, NV097_SET_SHADER_STAGE_PROGRAM, 0x0002C081);
    ExpectMethod("stage 2 reads stage 1", dependent, NV097_SET_SHADER_OTHER_STAGE_INPUT, 0x00010000);
    std::vector<uint32_t> dotSt = Written(PixelAssembled("ps.1.1\ntex t0\ntexm3x2pad t1, t0\ntexm3x2tex t2, t0\nmov r0, t2\n"));
    ExpectMethod("texm3x2pad and texm3x2tex", dotSt, NV097_SET_SHADER_STAGE_PROGRAM, 0x00002621);

    ExpectPixelResult("no version", "tex t0\n", AssembleResult::NO_VERSION, 1);
    ExpectPixelResult("ps.1.4", "ps.1.4\nmov r0, v0\n", AssembleResult::UNSUPPORTED);
    ExpectPixelResult("r0 never written", "ps.1.1\ntex t0\nmov r1, t0\n", AssembleResult::SYNTAX_ERROR, 0, "never writes r0");
    ExpectPixelResult("t1 read but not set", "ps.1.1\ntex t0\nmov r0, t1\n", AssembleResult::INVALID_REGISTER, 3, "t1 is read");
    ExpectPixelResult("three constants in a stage", "ps.1.1\nmad r0, c0, c1, c2\n", AssembleResult::TOO_MANY_CONSTANTS, 2);
    ExpectPixelResult("nine stages", "ps.1.1\nmov r0, v0\nmov r0, v0\nmov r0, v0\nmov r0, v0\nmov r0, v0\nmov r0, v0\nmov r0, v0\nmov r0, v0\nmov r0, v0\n",
                      AssembleResult::TOO_MANY_INSTRUCTIONS, 10);
    ExpectPixelResult("texbem in t0", "ps.1.1\ntexbem t0, t0\nmov r0, v0\n", AssembleResult::INVALID_REGISTER, 2);
    ExpectPixelResult("texture after arithmetic", "ps.1.1\nmov r0, v0\ntex t0\n", AssembleResult::SYNTAX_ERROR, 3);
    ExpectPixelResult("a stage twice", "ps.1.1\ntex t1\ntex t1\nmov r0, v0\n", AssembleResult::INVALID_REGISTER, 3);
    ExpectPixelResult("texm3x2tex without a pad", "ps.1.1\ntex t0\ntexm3x2tex t2, t0\nmov r0, v0\n", AssembleResult::SYNTAX_ERROR, 3);
    ExpectPixelResult("'+' without .a", "ps.1.1\nmov r0.rgb, v0\n+mov r0, v1\n", AssembleResult::PAIRING_IMPOSSIBLE, 3);
    ExpectPixelResult("'+' after rgba", "ps.1.1\nmov r0, v0\n+mov r0.a, v1\n", AssembleResult::PAIRING_IMPOSSIBLE, 3);
    ExpectPixelResult("dp3 into .a", "ps.1.1\ndp3 r0.a, v0, v1\n", AssembleResult::INVALID_SWIZZLE, 2);
    ExpectPixelResult("cnd on r1.a", "ps.1.1\ncnd r0, r1.a, v0, v1\n", AssembleResult::INVALID_REGISTER, 2, "r0.a");
    ExpectPixelResult("a negative constant", "ps.1.1\ndef c0, -1, 0, 0, 0\nmov r0, c0\n", AssembleResult::UNSUPPORTED, 2);
    ExpectPixelResult("_x4_bias", "ps.1.1\nmov_x4_bias r0, v0\n", AssembleResult::UNSUPPORTED, 2);
    ExpectPixelResult("texm3x3spec", "ps.1.1\ntex t0\ntexm3x3pad t1, t0\ntexm3x3pad t2, t0\ntexm3x3spec t3, t0, c0\nmov r0, t3\n",
                      AssembleResult::UNSUPPORTED, 5);
    ExpectPixelResult("dp4", "ps.1.1\ndp4 r0, v0, v1\n", AssembleResult::UNSUPPORTED, 2, "dp4 is not supported");
    ExpectPixelResult(".b in an RGB instruction", "ps.1.1\nmov r0, v0.b\n", AssembleResult::INVALID_SWIZZLE, 2);
    ExpectPixelResult("writing a constant", "ps.1.1\nmov c0, v0\n", AssembleResult::INVALID_REGISTER, 2);

    shader::PixelSetup kept = PixelAssembled("ps.1.1\nmov r0, v1\n");
    static_cast<void>(kept.Assemble("ps.1.1\nbad r0\n"));
    Check(kept.stages[0].rgb.a.source == shader::CombinerRegister::SPECULAR, "a failed assembly keeps the setup");

    // Setups built in code.
    shader::PixelSetup built;
    built.stages[0].rgb.a = {shader::CombinerRegister::DIFFUSE, false, shader::InputMapping::UNSIGNED_IDENTITY};
    built.stages[0].rgb.b = shader::ONE;
    built.stages[0].rgb.abOutput = shader::CombinerRegister::SPARE_0;
    built.finalCombiner.d = {shader::CombinerRegister::SPARE_0, false, shader::InputMapping::UNSIGNED_IDENTITY};
    Check(built.Validate() == AssembleResult::SUCCESS, "a setup built in code validates", built.GetDiagnostic().message);
    built.stages[0].alpha.abDotProduct = true;
    Check(built.Validate() == AssembleResult::INVALID_SETUP, "no dot product in alpha");
    built.stages[0].alpha.abDotProduct = false;
    built.finalCombiner.a.mapping = shader::InputMapping::SIGNED_IDENTITY;
    Check(built.Validate() == AssembleResult::INVALID_SETUP, "the final combiner takes unsigned mappings only");
    built.finalCombiner.a.mapping = shader::InputMapping::UNSIGNED_IDENTITY;
    built.textureStages[0].mode = shader::TextureStageMode::BUMP_ENVIRONMENT_MAP;
    Check(built.Validate() == AssembleResult::INVALID_SETUP, "bump mapping cannot run in stage 0");
    ExpectMethod("an illegal stage is written as NONE", Written(built), NV097_SET_SHADER_STAGE_PROGRAM, 0);
    built.textureStages[0].mode = shader::TextureStageMode::PROJECT_2D;
    built.textureStages[2].mode = shader::TextureStageMode::DOT_ST;
    Check(built.Validate() == AssembleResult::INVALID_SETUP, "DOT_ST needs a DOT_PRODUCT before it");
    built.textureStages[2].mode = shader::TextureStageMode::NONE;
    built.stageCount = 9;
    Check(built.Validate() == AssembleResult::INVALID_SETUP, "nine stages are too many");
}

}  // namespace

int main()
{
    TestReferencePrograms();
    TestHandEncodedWords();
    TestDirect3DMatchesNv();
    TestMacros();
    TestPairing();
    TestErrors();
    TestConstants();
    TestPixelSetups();
    TestCounts arb = TestArbVertexPrograms();
    passes += arb.passes;
    failures += arb.failures;
    std::printf("shader_host: %d passed, %d failed\n", passes, failures);
    return failures;
}
