// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The lighting coefficients' tests (src/graphics/gpu/lighting_curves.cpp), on the build machine: the specular curve the
// NV2A evaluates, f(x) = (x + L) / (M x + N) for x = N.H, written out again here, against the console's readings and
// against pow(x, shininess). Each check prints "lighting_host: PASS name" or "lighting_host: FAIL name: why"; the exit
// status is the number of failures.

#include "graphics/gpu/gpu.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

using namespace xodk::graphics;

namespace {

int failures = 0;
int passes = 0;

void Check(bool passed, const std::string &name, const std::string &why = "")
{
    if (passed) {
        passes++;
        std::printf("lighting_host: PASS %s\n", name.c_str());
    } else {
        failures++;
        std::printf("lighting_host: FAIL %s: %s\n", name.c_str(), why.c_str());
    }
}

std::string Describe(const char *format, double value)
{
    char text[128];
    std::snprintf(text, sizeof(text), format, value);
    return text;
}

std::string Describe(const char *format, double first, double second)
{
    char text[128];
    std::snprintf(text, sizeof(text), format, first, second);
    return text;
}

// The hardware's specular factor for one (L, M, N) at x: 0 where x <= -L or the denominator is negative, else the
// quotient (US patent 6,417,851's lighting logic unit, as xemu's nv2a fixed-function vertex shader models it).
double HardwareSpecular(const float *curve, double x)
{
    if (x <= -curve[0])
        return 0.0;
    double denominator = curve[1] * x + curve[2];
    if (denominator <= 0.0)
        return 0.0;
    return std::min((x + curve[0]) / denominator, 10000.0);
}

// The largest distance of the curve from pow(x, power) over x from start to 1.
double LargestError(const float *curve, double power, double start)
{
    double largest = 0.0;
    for (int step = 0; step <= 2000; step++) {
        double x = start + (1.0 - start) * step / 2000.0;
        largest = std::max(largest, std::abs(HardwareSpecular(curve, x) - std::pow(x, power)));
    }
    return largest;
}

// --- The model against the console

// The coefficients the OpenGL core sent before (Mesa's NV10 shininess tables) for shininess 1 and 20, and what the
// 1.6 read at N.H = 1 with them (tests/gl_texgen_probe variants 19-26, 2026-11-26): 222 and 240 of 255, and 120 of 128
// with a specular colour of 0.5.
void TestConsoleReadings()
{
    const float shininess1[3] = {0.004545f, 0.499425f, 0.656443f};
    const float shininess20[3] = {-0.835281f, -2.876628f, 3.051719f};
    double read1 = std::round(255.0 * HardwareSpecular(shininess1, 1.0));
    double read20 = std::round(255.0 * HardwareSpecular(shininess20, 1.0));
    double readHalf = std::round(128.0 * HardwareSpecular(shininess20, 1.0));
    Check(read1 == 222.0, "the model gives the console's 222 for the old shininess 1 curve", Describe("%.0f, %.0f", read1, 222.0));
    Check(read20 == 240.0, "the model gives the console's 240 for the old shininess 20 curve", Describe("%.0f, %.0f", read20, 240.0));
    Check(readHalf == 120.0, "the model gives the console's 120 of 128 for specular 0.5", Describe("%.0f, %.0f", readHalf, 120.0));
}

// --- The new curves

// Every shininess reaches the full specular colour at N.H = 1, and the second curve is the first of half the shininess.
void TestFullHighlight()
{
    double worstPeak = 0.0;
    double worstSecond = 0.0;
    for (int quarter = 0; quarter <= 4 * 128; quarter++) {
        float shininess = quarter / 4.0f;
        float coefficients[6];
        float half[6];
        gpu::ComputeSpecularCoefficients(shininess, coefficients);
        gpu::ComputeSpecularCoefficients(shininess / 2.0f, half);
        worstPeak = std::max(worstPeak, std::abs(HardwareSpecular(&coefficients[0], 1.0) - 1.0));
        worstPeak = std::max(worstPeak, std::abs(HardwareSpecular(&coefficients[3], 1.0) - 1.0));
        for (int index = 0; index < 3; index++)
            worstSecond = std::max(worstSecond, static_cast<double>(std::abs(coefficients[3 + index] - half[index])));
    }
    Check(worstPeak < 1e-5, "f(1) is 1 for shininess 0 to 128", Describe("off by %g", worstPeak));
    Check(std::round(255.0 * (1.0 - worstPeak)) == 255.0, "a highlight at N.H = 1 reads 255", Describe("%g", worstPeak));
    Check(worstSecond == 0.0, "the second curve is the first of half the shininess", Describe("off by %g", worstSecond));
}

// The curves follow pow(x, shininess): within 0.03 everywhere from shininess 1 up, exactly the line at 1, and 1 at 0.
// Below 1 the power climbs from 0 to near 1 almost at once, which no curve of this form follows near 0, so that range
// is checked from x = 0.1, within 0.015.
void TestPowerFit()
{
    double worstAbove = 0.0;
    double worstAt = 0.0;
    for (float shininess : {1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 5.0f, 8.0f, 10.0f, 16.0f, 20.0f, 32.0f, 50.0f, 64.0f, 100.0f, 128.0f, 512.0f, 1024.0f}) {
        float coefficients[6];
        gpu::ComputeSpecularCoefficients(shininess, coefficients);
        double error = LargestError(coefficients, shininess, 0.0);
        if (error > worstAbove) {
            worstAbove = error;
            worstAt = shininess;
        }
    }
    Check(worstAbove < 0.03, "within 0.03 of pow for shininess 1 to 1024", Describe("%.4f at shininess %g", worstAbove, worstAt));
    float line[6];
    gpu::ComputeSpecularCoefficients(1.0f, line);
    Check(LargestError(line, 1.0, 0.0) < 1e-6, "shininess 1 is the line x", Describe("%g", LargestError(line, 1.0, 0.0)));
    float flat[6];
    gpu::ComputeSpecularCoefficients(0.0f, flat);
    Check(LargestError(flat, 0.0, 0.0) == 0.0, "shininess 0 is 1 from N.H = 0 up", Describe("%g", LargestError(flat, 0.0, 0.0)));
    double worstBelow = 0.0;
    for (float shininess : {0.001f, 0.01f, 0.05f, 0.1f, 0.25f, 0.5f, 0.75f, 0.9f, 0.99f}) {
        float coefficients[6];
        gpu::ComputeSpecularCoefficients(shininess, coefficients);
        worstBelow = std::max(worstBelow, LargestError(coefficients, shininess, 0.1));
    }
    Check(worstBelow < 0.015, "within 0.015 of pow for shininess below 1, from N.H = 0.1", Describe("%.4f", worstBelow));
}

// The curves never fall as N.H rises, so a highlight has no ring.
void TestRising()
{
    bool rising = true;
    for (int shininess = 0; shininess <= 128; shininess++) {
        float coefficients[6];
        gpu::ComputeSpecularCoefficients(static_cast<float>(shininess), coefficients);
        double previous = 0.0;
        for (int step = 0; step <= 1000; step++) {
            double value = HardwareSpecular(coefficients, step / 1000.0);
            rising = rising && value >= previous - 1e-9;
            previous = value;
        }
    }
    Check(rising, "every curve rises with N.H");
}

}  // namespace

int main()
{
    TestConsoleReadings();
    TestFullHighlight();
    TestPowerFit();
    TestRising();
    std::printf("lighting_host: %d passed, %d failed\n", passes, failures);
    return failures;
}
