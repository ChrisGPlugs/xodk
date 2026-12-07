// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The float work every thread of tests/float_state runs and checks: long chains of additions, multiplications and
// divisions whose results are known to the bit (EXPECTED_* below, computed on a PC with this same code). On the Pentium
// III, clang keeps float in SSE registers and double on the x87 stack, so FloatWork checks the SSE state (the XMM
// registers and MXCSR) and DoubleWork the x87 state (its registers, tags and control word: 53-bit precision, rounding to
// nearest). Any register a DPC or another thread changes while a chain runs shows as a different result.

#pragma once

#include <cstdint>
#include <cstring>

namespace tests::float_work {

constexpr int STEPS = 20000;

// Four accumulators that stay in XMM registers through the whole loop.
inline float FloatWork(float seed)
{
    float first = seed;
    float second = seed * 0.5f;
    float third = seed * 0.25f;
    float fourth = 1.0f;
    for (int step = 1; step <= STEPS; step++) {
        float value = static_cast<float>(step);
        first = first * 0.999f + value / (value + 1.0f);
        second = second * 0.998f + 1.0f / value;
        third = third * 0.997f + (value - second) / (first + 2.0f);
        fourth = fourth * 0.5f + third / (fourth + 3.0f);
    }
    return first + second + third + fourth;
}

// The same chain in double: on the Pentium III, values on the x87 stack.
inline double DoubleWork(double seed)
{
    double first = seed;
    double second = seed * 0.5;
    double third = seed * 0.25;
    double fourth = 1.0;
    for (int step = 1; step <= STEPS; step++) {
        double value = static_cast<double>(step);
        first = first * 0.999 + value / (value + 1.0);
        second = second * 0.998 + 1.0 / value;
        third = third * 0.997 + (value - second) / (first + 2.0);
        fourth = fourth * 0.5 + third / (fourth + 3.0);
    }
    return first + second + third + fourth;
}

// The seeds and the bits of their results.
constexpr float FLOAT_SEED = 3.0f;
constexpr double DOUBLE_SEED = 3.0;
constexpr uint32_t EXPECTED_FLOAT_BITS = 0x45EF40E9;          // 7656.11377
constexpr uint64_t EXPECTED_DOUBLE_BITS = 0x40BDE80605D433F7;  // 7656.023526442229

inline uint32_t BitsOf(float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

inline uint64_t BitsOf(double value)
{
    uint64_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

}  // namespace tests::float_work
