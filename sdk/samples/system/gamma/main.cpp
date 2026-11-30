// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2020 Jannik Vogel
// SPDX-FileCopyrightText: 2026 XODK contributors

// Gamma: what the GPU's gamma ramp does to the picture on its way out, without touching the framebuffer. Draws red,
// green and blue gradients once, then, naming each on the debug screen:
//   1. cycles the ramp through curves (linear, gamma corrections, tone maps, inverse, single channels), one a second;
//   2. fades through the ramp: a mix towards a colour, and a cinematic fade between two sets of black and white levels,
//      each out and back in over two seconds, linearly or smoothly, one step per vertical blank.
// A ramp fade costs no drawing at all (a scene with much overdraw keeps its time) but applies to the whole picture,
// HUD included.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <xodk.hpp>
#include <thread>

using namespace xodk;
using graphics::video::GammaRampEntry;

namespace {

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;
constexpr uint32_t BORDER_GREY = 0x808080;
constexpr std::chrono::duration<float> FADE_TIME = std::chrono::seconds(2);

// --- Curves

// A curve: its name, and the ramp entry for each input level 0-255.
struct Curve {
    const char *name;
    GammaRampEntry (*entryOf)(int level);
};

GammaRampEntry Grey(float value)
{
    auto level = static_cast<uint8_t>(0xFF * value);
    return GammaRampEntry{level, level, level};
}

float Fraction(int level)
{
    return static_cast<float>(level) / 0xFF;
}

constexpr Curve CURVES[] = {
    {"Linear",
     [](int level) {
         return Grey(Fraction(level));
     }},
    {"Gamma correction (Simplified 2.2)",
     [](int level) {
         return Grey(std::pow(Fraction(level), 1.0f / 2.2f));
     }},
    // https://seblagarde.files.wordpress.com/2015/07/course_notes_moving_frostbite_to_pbr_v32.pdf (listing 30)
    {"Gamma correction (Accurate sRGB)",
     [](int level) {
         float value = Fraction(level);
         return Grey(value <= 0.0031308f ? value * 12.92f : std::pow(value, 1.0f / 2.4f) * 1.055f - 0.055f);
     }},
    // http://filmicworlds.com/blog/why-reinhard-desaturates-your-blacks/
    {"Tonemap (Reinhard) + Gamma correction (Simplified 2.2)",
     [](int level) {
         float value = Fraction(level);
         return Grey(std::pow(value / (value + 1.0f), 1.0f / 2.2f));
     }},
    // http://filmicworlds.com/blog/why-a-filmic-curve-saturates-your-blacks/
    {"Tonemap (Filmic) + Gamma correction (Simplified 2.2)",
     [](int level) {
         float value = std::fmax(Fraction(level) - 0.004f, 0.0f);
         return Grey((value * (6.2f * value + 0.5f)) / (value * (6.2f * value + 1.7f) + 0.06f));
     }},
    {"Inverse",
     [](int level) {
         auto inverse = static_cast<uint8_t>(0xFF - level);
         return GammaRampEntry{inverse, inverse, inverse};
     }},
    {"Red only",
     [](int level) {
         return GammaRampEntry{static_cast<uint8_t>(level), 0, 0};
     }},
    {"Green only",
     [](int level) {
         return GammaRampEntry{0, static_cast<uint8_t>(level), 0};
     }},
    {"Blue only",
     [](int level) {
         return GammaRampEntry{0, 0, static_cast<uint8_t>(level)};
     }},
};

// --- Fades

// value from [inLow, inHigh] to [outLow, outHigh].
float Remap(float inLow, float inHigh, float outLow, float outHigh, float value)
{
    return (value - inLow) / (inHigh - inLow) * (outHigh - outLow) + outLow;
}

float Mix(float from, float to, float amount)
{
    return from * (1.0f - amount) + to * amount;
}

float Linear(float amount)
{
    return amount;
}

float Smooth(float amount)
{
    return amount * amount * (3.0f - 2.0f * amount);
}

// The black and white points of the input and output: input levels between them map onto the output's.
struct Levels {
    float blackInput;
    float whiteInput;
    float blackOutput;
    float whiteOutput;
};

constexpr Levels UNCHANGED = {0.0f, 1.0f, 0.0f, 1.0f};

uint8_t Byte(float value)
{
    return static_cast<uint8_t>(0xFF * value);
}

void SetMixFade(float red, float green, float blue, float amount)
{
    GammaRampEntry ramp[graphics::video::GAMMA_RAMP_ENTRIES];
    for (int level = 0; level < 256; level++) {
        float value = static_cast<float>(level) / 0xFF;
        ramp[level] = GammaRampEntry{Byte(Mix(value, red, amount)), Byte(Mix(value, green, amount)), Byte(Mix(value, blue, amount))};
    }
    graphics::video::SetGammaRamp(0, ramp);
}

void SetCinematicFade(const Levels &from, const Levels &to, float amount)
{
    Levels now = {Mix(from.blackInput, to.blackInput, amount), Mix(from.whiteInput, to.whiteInput, amount),
                  Mix(from.blackOutput, to.blackOutput, amount), Mix(from.whiteOutput, to.whiteOutput, amount)};
    GammaRampEntry ramp[graphics::video::GAMMA_RAMP_ENTRIES];
    for (int level = 0; level < 256; level++) {
        float value = std::clamp(static_cast<float>(level) / 0xFF, now.blackInput, now.whiteInput);
        value = Remap(now.blackInput, now.whiteInput, now.blackOutput, now.whiteOutput, value);
        uint8_t output = Byte(std::clamp(value, now.blackOutput, now.whiteOutput));
        ramp[level] = GammaRampEntry{output, output, output};
    }
    graphics::video::SetGammaRamp(0, ramp);
}

// One fade: towards a colour (mix) or towards other levels (cinematic), eased by easing.
struct Fade {
    const char *name;
    bool cinematic;
    float red;
    float green;
    float blue;
    Levels target;
    float (*easing)(float);
};

constexpr Levels CINEMATIC_BLACK = {0.7f, 1.0f, 0.0f, 0.0f};
constexpr Levels CINEMATIC_WHITE = {0.0f, 0.3f, 1.0f, 1.0f};

constexpr Fade FADES[] = {
    {"Mix fade to black (Linear)", false, 0.0f, 0.0f, 0.0f, {}, Linear},
    {"Mix fade to black (Smooth)", false, 0.0f, 0.0f, 0.0f, {}, Smooth},
    {"Mix fade to white (Linear)", false, 1.0f, 1.0f, 1.0f, {}, Linear},
    {"Mix fade to white (Smooth)", false, 1.0f, 1.0f, 1.0f, {}, Smooth},
    {"Mix fade to pink (Linear)", false, 1.0f, 0.0f, 1.0f, {}, Linear},
    {"Mix fade to pink (Smooth)", false, 1.0f, 0.0f, 1.0f, {}, Smooth},
    {"Cinematic fade to black (Linear)", true, 0, 0, 0, CINEMATIC_BLACK, Linear},
    {"Cinematic fade to black (Smooth)", true, 0, 0, 0, CINEMATIC_BLACK, Smooth},
    {"Cinematic fade to white (Linear)", true, 0, 0, 0, CINEMATIC_WHITE, Linear},
    {"Cinematic fade to white (Smooth)", true, 0, 0, 0, CINEMATIC_WHITE, Smooth},
};

void Apply(const Fade &fade, float amount)
{
    float eased = fade.easing(amount);
    if (fade.cinematic)
        SetCinematicFade(UNCHANGED, fade.target, eased);
    else
        SetMixFade(fade.red, fade.green, fade.blue, eased);
}

// Runs half a fade, one step per vertical blank: out (amount 0 to 1) or back in (1 to 0).
void RunHalf(const Fade &fade, bool back)
{
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    for (;;) {
        graphics::video::WaitForVerticalBlank();
        std::chrono::duration<float> elapsed = std::chrono::steady_clock::now() - start;
        float amount = std::min(Remap(0.0f, FADE_TIME.count() / 2, 0.0f, 1.0f, elapsed.count()), 1.0f);
        Apply(fade, back ? 1.0f - amount : amount);
        if (amount >= 1.0f)
            return;
    }
}

// --- The picture

// Three horizontal stripes (red, green, blue) of a 512-pixel gradient, with grey borders.
void DrawGradients()
{
    auto *pixel = reinterpret_cast<uint32_t *>(graphics::video::GetFramebuffer());
    constexpr int BORDER = (WIDTH - 512) / 2;
    for (int y = 0; y < HEIGHT; y++) {
        int stripe = y / (HEIGHT / 3);
        for (int x = 0; x < BORDER; x++)
            *pixel++ = BORDER_GREY;
        for (uint32_t level = 0; level < 256; level++) {
            uint32_t color = level << (16 - stripe * 8);
            *pixel++ = color;
            *pixel++ = color;
        }
        for (int x = 0; x < BORDER; x++)
            *pixel++ = BORDER_GREY;
    }
    graphics::video::FlushFramebuffer();
}

// Writes name at the top left, padded so it covers a longer name before it.
void ShowName(const char *name)
{
    debug::screen::ResetCursor();
    debug::screen::Print("%-60s", name);
}

}  // namespace

int main()
{
    if (!graphics::video::SetMode(WIDTH, HEIGHT, 32, graphics::video::DEFAULT_REFRESH_HZ))
        return 1;
    DrawGradients();
    GammaRampEntry ramp[graphics::video::GAMMA_RAMP_ENTRIES];
    for (;;) {
        for (const Curve &curve : CURVES) {
            ShowName(curve.name);
            for (int level = 0; level < 256; level++)
                ramp[level] = curve.entryOf(level);
            graphics::video::SetGammaRamp(0, ramp);
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
        for (const Fade &fade : FADES) {
            ShowName(fade.name);
            RunHalf(fade, false);
            RunHalf(fade, true);
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
    }
}
