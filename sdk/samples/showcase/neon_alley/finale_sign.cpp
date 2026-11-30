// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The finale sign's life (finale_sign.hpp). Timeline after IgniteFinaleSign: STUTTER_SECONDS of the whole sign
// flickering as the transformer fights the cold tubes, then the letters striking one by one LETTER_SECONDS apart (each
// with a flash), a pop and a bright settle, then LIT for good: every letter drops out every few seconds for a moment,
// and the two bad tubes stutter in bursts with sparks.

#include "finale_sign.hpp"

#include <algorithm>
#include <cmath>

namespace neon_alley {

namespace {

constexpr float STUTTER_SECONDS = 1.4f;
constexpr float LETTER_SECONDS = 0.13f;
constexpr float SPARK_GRAVITY = 9.8f;

float Between(FinaleSign &sign, float a, float b)
{
    return std::uniform_real_distribution<float>(a, b)(sign.random);
}

bool IsSpace(const FinaleSign &sign, int letter)
{
    const LetterSpan &span = sign.letters[static_cast<size_t>(letter)];
    return span.end <= span.start;
}

// Throws count sparks from the bottom of letter.
void ThrowSparks(FinaleSign &sign, int letter, int count)
{
    Vector3 origin = LetterPosition(sign, letter) - FINALE_PLACEMENT.up * (FINALE_PLACEMENT.height * 0.25f);
    for (int index = 0; index < count; index++) {
        Spark &spark = sign.sparks[static_cast<size_t>(sign.nextSpark)];
        sign.nextSpark = (sign.nextSpark + 1) % SPARKS;
        spark.position = origin;
        spark.velocity = Vector3{Between(sign, -1.2f, 1.2f), Between(sign, -0.2f, 1.6f), Between(sign, 0.4f, 1.6f)};
        spark.age = 0.0f;
        spark.life = Between(sign, 0.5f, 1.1f);
    }
}

void UpdateSparks(FinaleSign &sign, float seconds)
{
    for (Spark &spark : sign.sparks) {
        if (spark.age >= spark.life)
            continue;
        spark.age += seconds;
        spark.velocity.y -= SPARK_GRAVITY * seconds;
        spark.position += spark.velocity * seconds;
    }
}

// The ignition's stutter: the whole sign jumps between dark, a glimmer and nearly lit; a crackle each time it catches.
void Stutter(FinaleSign &sign, float seconds, SignSounds &sounds)
{
    sign.stutterSwitch -= seconds;
    if (sign.stutterSwitch <= 0.0f) {
        constexpr float LEVELS[3] = {0.0f, 0.25f, 0.8f};
        float level = LEVELS[std::uniform_int_distribution<int>(0, 2)(sign.random)];
        if (level > sign.stutterLevel + 0.2f) {
            sounds.crackles++;
            sounds.crackleStrength = std::max(sounds.crackleStrength, 0.6f);
        }
        sign.stutterLevel = level;
        sign.stutterSwitch = Between(sign, 0.04f, 0.12f);
    }
    for (int letter = 0; letter < FINALE_LETTERS; letter++)
        sign.brightness[static_cast<size_t>(letter)] = sign.stutterLevel * Between(sign, 0.6f, 1.0f);
}

// The letters striking in turn: those not yet struck glimmer, a struck one flashes and settles to full.
void Ignite(FinaleSign &sign, float seconds, SignSounds &sounds)
{
    int due = static_cast<int>(sign.stateSeconds / LETTER_SECONDS);
    while (sign.lettersStruck < FINALE_LETTERS && sign.lettersStruck <= due) {
        int letter = sign.lettersStruck++;
        if (IsSpace(sign, letter))
            continue;
        sign.brightness[static_cast<size_t>(letter)] = 1.5f;
        sounds.crackles++;
        sounds.crackleStrength = std::max(sounds.crackleStrength, 0.35f);
    }
    for (int letter = 0; letter < FINALE_LETTERS; letter++) {
        float &brightness = sign.brightness[static_cast<size_t>(letter)];
        if (letter < sign.lettersStruck)
            brightness += (1.0f - brightness) * std::min(1.0f, seconds * 8.0f);
        else
            brightness = Between(sign, 0.0f, 0.12f);
    }
}

// Lit: dropouts on every letter, stuttering bursts on the bad ones.
void Fritz(FinaleSign &sign, float seconds, SignSounds &sounds)
{
    sign.settle *= std::exp(-seconds * 4.0f);
    for (int letter = 0; letter < FINALE_LETTERS; letter++) {
        auto index = static_cast<size_t>(letter);
        sign.nextDropout[index] -= seconds;
        if (sign.nextDropout[index] <= 0.0f) {
            sign.dropoutLeft[index] = Between(sign, 0.05f, 0.25f);
            sign.nextDropout[index] = Between(sign, 3.0f, 12.0f);
            sounds.crackles++;
            sounds.crackleStrength = std::max(sounds.crackleStrength, 0.5f);
            if (Between(sign, 0.0f, 1.0f) < 0.3f)
                ThrowSparks(sign, letter, 8);
        }
        sign.dropoutLeft[index] = std::max(0.0f, sign.dropoutLeft[index] - seconds);
        sign.brightness[index] = sign.dropoutLeft[index] > 0.0f ? Between(sign, 0.05f, 0.3f) : 1.0f + sign.settle;
    }
    for (int bad = 0; bad < BAD_LETTERS; bad++) {
        auto index = static_cast<size_t>(bad);
        auto letter = static_cast<size_t>(sign.badLetters[index]);
        sign.nextStutter[index] -= seconds;
        if (sign.nextStutter[index] <= 0.0f) {
            sign.stutterLeft[index] = Between(sign, 0.3f, 1.2f);
            sign.nextStutter[index] = Between(sign, 1.0f, 4.0f) + sign.stutterLeft[index];
            if (Between(sign, 0.0f, 1.0f) < 0.5f)
                ThrowSparks(sign, sign.badLetters[index], 12);
        }
        if (sign.stutterLeft[index] <= 0.0f)
            continue;
        sign.stutterLeft[index] -= seconds;
        sign.flickerLeft[index] -= seconds;
        if (sign.flickerLeft[index] <= 0.0f) {
            sign.stutterOn[index] = !sign.stutterOn[index];
            sign.flickerLeft[index] = Between(sign, 1.0f / 30.0f, 1.0f / 12.0f);
            if (sign.stutterOn[index]) {
                sounds.crackles++;
                sounds.crackleStrength = std::max(sounds.crackleStrength, 0.3f);
            }
        }
        sign.brightness[letter] = std::min(sign.brightness[letter], sign.stutterOn[index] ? 1.0f : 0.1f);
    }
}

}  // namespace

void StartFinaleSign(FinaleSign &sign, const LetterSpan (&letters)[FINALE_LETTERS])
{
    sign = {};
    sign.random.seed(2026);
    std::copy(std::begin(letters), std::end(letters), sign.letters.begin());
    // The bad tubes: the "i" of "Built" and the "D" of "XODK".
    sign.badLetters = {2, 13};
    for (float &next : sign.nextDropout)
        next = Between(sign, 2.0f, 12.0f);
    for (float &next : sign.nextStutter)
        next = Between(sign, 0.5f, 3.0f);
}

void IgniteFinaleSign(FinaleSign &sign)
{
    if (sign.state != SignState::DARK)
        return;
    sign.state = SignState::STUTTER;
    sign.stateSeconds = 0.0f;
    sign.clunkDue = true;
}

SignSounds UpdateFinaleSign(FinaleSign &sign, float seconds)
{
    SignSounds sounds{};
    UpdateSparks(sign, seconds);
    if (sign.state == SignState::DARK)
        return sounds;
    sounds.clunk = sign.clunkDue;
    sign.clunkDue = false;
    sign.stateSeconds += seconds;
    if (sign.state == SignState::STUTTER) {
        Stutter(sign, seconds, sounds);
        if (sign.stateSeconds >= STUTTER_SECONDS) {
            sign.state = SignState::IGNITING;
            sign.stateSeconds = 0.0f;
        }
    } else if (sign.state == SignState::IGNITING) {
        Ignite(sign, seconds, sounds);
        if (sign.lettersStruck >= FINALE_LETTERS && sign.stateSeconds >= FINALE_LETTERS * LETTER_SECONDS + 0.3f) {
            sign.state = SignState::LIT;
            sign.settle = 0.5f;
            sounds.pop = true;
            ThrowSparks(sign, FINALE_LETTERS / 2, 16);
        }
    } else {
        Fritz(sign, seconds, sounds);
    }
    float sum = 0.0f;
    int lit = 0;
    for (int letter = 0; letter < FINALE_LETTERS; letter++) {
        if (IsSpace(sign, letter))
            continue;
        sum += std::min(sign.brightness[static_cast<size_t>(letter)], 1.0f);
        lit++;
    }
    sign.average = lit > 0 ? sum / static_cast<float>(lit) : 0.0f;
    return sounds;
}

Vector3 LetterPosition(const FinaleSign &sign, int letter)
{
    const LetterSpan &span = sign.letters[static_cast<size_t>(letter)];
    float across = (span.start + span.end) * 0.5f - 0.5f;
    return FINALE_PLACEMENT.center + FINALE_PLACEMENT.right * (across * FINALE_PLACEMENT.width);
}

}  // namespace neon_alley
