// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The "Built with XODK" sign of the finale: dark until the tour ignites it, then it comes on like an old neon tube (a
// stutter, the letters striking one by one, a pop and a bright settle) and stays on the fritz: letters drop out now and
// then, two bad tubes buzz and stutter, and sparks fall from them. Each event asks for its sound.

#pragma once

#include <array>
#include <random>

#include "procedural_textures.hpp"
#include "scene.hpp"

namespace neon_alley {

enum class SignState : uint8_t { DARK, STUTTER, IGNITING, LIT };

struct Spark {
    Vector3 position;
    Vector3 velocity;
    float age;  // seconds; at or past its life the spark is gone
    float life;
};

constexpr int SPARKS = 64;
constexpr int BAD_LETTERS = 2;

struct FinaleSign {
    SignState state;
    float stateSeconds;
    bool clunkDue;  // the ignition's clunk is asked for at the next update
    std::array<LetterSpan, FINALE_LETTERS> letters;  // across the texture; spaces are empty
    std::array<float, FINALE_LETTERS> brightness;    // 0 to 1.5 (over 1 right after striking)
    std::array<float, FINALE_LETTERS> dropoutLeft;   // seconds left of a letter's dropout
    std::array<float, FINALE_LETTERS> nextDropout;   // seconds until it drops out
    std::array<int, BAD_LETTERS> badLetters;
    std::array<float, BAD_LETTERS> stutterLeft;      // seconds left of a bad tube's stutter
    std::array<float, BAD_LETTERS> nextStutter;
    std::array<float, BAD_LETTERS> flickerLeft;      // seconds until a stuttering tube switches
    std::array<bool, BAD_LETTERS> stutterOn;
    float stutterLevel;   // the whole sign's level while it stutters at ignition
    float stutterSwitch;  // seconds until it changes
    int lettersStruck;
    float settle;         // the bright settle after the pop, fading from 0.5
    float average;        // the lit letters' mean brightness, 0 to 1 (the halo, the hum)
    std::array<Spark, SPARKS> sparks;
    int nextSpark;
    std::minstd_rand random;
};

// The sounds an update asks for.
struct SignSounds {
    bool clunk;
    bool pop;
    int crackles;
    float crackleStrength;
};

void StartFinaleSign(FinaleSign &sign, const LetterSpan (&letters)[FINALE_LETTERS]);
// Starts the ignition (once; later calls do nothing).
void IgniteFinaleSign(FinaleSign &sign);
[[nodiscard]] SignSounds UpdateFinaleSign(FinaleSign &sign, float seconds);

// The middle of a letter on the sign, in the world.
[[nodiscard]] Vector3 LetterPosition(const FinaleSign &sign, int letter);

}  // namespace neon_alley
