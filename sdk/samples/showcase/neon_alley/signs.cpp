// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The neon fixtures' places, elements and animations (signs.hpp). Wall fixtures sit flush, 5.5 cm off their wall on a
// 5 cm backing, facing into the alley; the HOTEL blade stands out from the right wall facing up the alley.

#include "signs.hpp"

#include <cmath>

namespace neon_alley {

namespace {

// Facing into the alley from the left wall (x = -6) and from the right wall (x = 6), and up the alley (+z): the
// direction of a fixture's right for each.
constexpr Vector3 LEFT_WALL_RIGHT = {0.0f, 0.0f, -1.0f};
constexpr Vector3 RIGHT_WALL_RIGHT = {0.0f, 0.0f, 1.0f};
constexpr Vector3 UP_ALLEY_RIGHT = {1.0f, 0.0f, 0.0f};
constexpr Vector3 UP = {0.0f, 1.0f, 0.0f};
constexpr float LEFT_WALL_X = -5.945f;
constexpr float RIGHT_WALL_X = 5.945f;

constexpr Vector3 HOTEL_RED = {1.0f, 0.18f, 0.25f};
constexpr Vector3 RAMEN_AMBER = {1.0f, 0.55f, 0.1f};
constexpr Vector3 STEAM_WHITE = {0.75f, 0.9f, 1.0f};
constexpr Vector3 COCKTAIL_MAGENTA = {1.0f, 0.2f, 0.85f};
constexpr Vector3 OPEN_ORANGE = {1.0f, 0.35f, 0.1f};
constexpr Vector3 ARROW_YELLOW = {1.0f, 0.85f, 0.1f};
constexpr Vector3 PHARMACY_GREEN = {0.15f, 1.0f, 0.35f};
constexpr Vector3 EYE_CYAN = {0.1f, 0.85f, 1.0f};
constexpr Vector3 SCRIPT_VIOLET = {0.6f, 0.35f, 1.0f};
constexpr Vector3 SCRIPT_TEAL = {0.15f, 1.0f, 0.8f};

// The eye's cycle: looking left, ahead, right, ahead (seconds each), and a blink every BLINK_PERIOD seconds.
constexpr float LOOK_SECONDS[4] = {1.6f, 1.0f, 1.6f, 1.0f};
constexpr int LOOK_DIRECTIONS[4] = {0, 1, 2, 1};
constexpr float BLINK_PERIOD = 4.3f;
constexpr float BLINK_SECONDS = 0.16f;

bool EyeClosed(float seconds)
{
    return std::fmod(seconds, BLINK_PERIOD) < BLINK_SECONDS;
}

int EyeDirection(float seconds)
{
    float cycle = LOOK_SECONDS[0] + LOOK_SECONDS[1] + LOOK_SECONDS[2] + LOOK_SECONDS[3];
    float time = std::fmod(seconds, cycle);
    for (int look = 0; look < 4; look++) {
        if (time < LOOK_SECONDS[look])
            return LOOK_DIRECTIONS[look];
        time -= LOOK_SECONDS[look];
    }
    return 1;
}

// A script glyph's size on its fixture (they are stacked without gaps) and its atlas cell.
constexpr float GLYPH_SIZE = 0.55f;

constexpr AtlasRect ScriptGlyph(int strip, int glyph)
{
    return AtlasRect{atlas::SCRIPT_STRIPS[strip].x, glyph * 64, 64, 64};
}

// Glyph number glyph of a strip, top the height of the first glyph's centre on the fixture.
constexpr SignElement Glyph(int strip, int glyph, Vector3 color, float top)
{
    float y = top - static_cast<float>(glyph) * GLYPH_SIZE;
    return SignElement{ScriptGlyph(strip, glyph), 0.0f, y, GLYPH_SIZE, GLYPH_SIZE, color, SignAnimation::CHASE, glyph};
}

}  // namespace

const SignElement SIGN_ELEMENTS[SIGN_ELEMENT_COUNT] = {
    // 0-4: HOTEL, top to bottom; the T is dying.
    {atlas::HOTEL_LETTERS[0], 0.0f, 2.0f, 1.0f, 1.0f, HOTEL_RED, SignAnimation::STEADY, 0},
    {atlas::HOTEL_LETTERS[1], 0.0f, 1.0f, 1.0f, 1.0f, HOTEL_RED, SignAnimation::STEADY, 0},
    {atlas::HOTEL_LETTERS[2], 0.0f, 0.0f, 1.0f, 1.0f, HOTEL_RED, SignAnimation::DYING, 0},
    {atlas::HOTEL_LETTERS[3], 0.0f, -1.0f, 1.0f, 1.0f, HOTEL_RED, SignAnimation::STEADY, 0},
    {atlas::HOTEL_LETTERS[4], 0.0f, -2.0f, 1.0f, 1.0f, HOTEL_RED, SignAnimation::STEADY, 0},
    // 5-8: the ramen bowl and its steam.
    {atlas::BOWL, 0.0f, -0.4f, 1.7f, 1.7f, RAMEN_AMBER, SignAnimation::STEADY, 0},
    {atlas::STEAM_FRAMES[0], 0.0f, 0.85f, 1.2f, 1.2f, STEAM_WHITE, SignAnimation::FRAMES, 0},
    {atlas::STEAM_FRAMES[1], 0.0f, 0.85f, 1.2f, 1.2f, STEAM_WHITE, SignAnimation::FRAMES, 1},
    {atlas::STEAM_FRAMES[2], 0.0f, 0.85f, 1.2f, 1.2f, STEAM_WHITE, SignAnimation::FRAMES, 2},
    // 9: the cocktail glass.
    {atlas::COCKTAIL, 0.0f, 0.0f, 1.8f, 1.8f, COCKTAIL_MAGENTA, SignAnimation::PULSE, 1},
    // 10-11: OPEN and its arrow.
    {atlas::OPEN_TEXT, -0.45f, 0.0f, 2.0f, 1.0f, OPEN_ORANGE, SignAnimation::STEADY, 0},
    {atlas::ARROW, 1.1f, 0.0f, 0.9f, 0.9f, ARROW_YELLOW, SignAnimation::BLINK, 0},
    // 12-13: the pharmacy cross, its inner cross breathing.
    {atlas::CROSS_OUTER, 0.0f, 0.0f, 1.5f, 1.5f, PHARMACY_GREEN, SignAnimation::STEADY, 0},
    {atlas::CROSS_INNER, 0.0f, 0.0f, 1.5f, 1.5f, PHARMACY_GREEN, SignAnimation::PULSE, 3},
    // 14-18: the eye: its outline, its iris looking left, ahead and right, its closed lid.
    {atlas::EYE_OUTLINE, 0.0f, 0.0f, 2.6f, 2.6f, EYE_CYAN, SignAnimation::EYE_OPEN, 0},
    {atlas::IRISES[0], 0.0f, 0.0f, 2.6f, 2.6f, EYE_CYAN, SignAnimation::IRIS, 0},
    {atlas::IRISES[1], 0.0f, 0.0f, 2.6f, 2.6f, EYE_CYAN, SignAnimation::IRIS, 1},
    {atlas::IRISES[2], 0.0f, 0.0f, 2.6f, 2.6f, EYE_CYAN, SignAnimation::IRIS, 2},
    {atlas::LID, 0.0f, 0.0f, 2.6f, 2.6f, EYE_CYAN, SignAnimation::LID, 0},
    // 19-26: the violet script strip; 27-31: the teal one (its first five glyphs).
    Glyph(0, 0, SCRIPT_VIOLET, 1.925f), Glyph(0, 1, SCRIPT_VIOLET, 1.925f), Glyph(0, 2, SCRIPT_VIOLET, 1.925f), Glyph(0, 3, SCRIPT_VIOLET, 1.925f),
    Glyph(0, 4, SCRIPT_VIOLET, 1.925f), Glyph(0, 5, SCRIPT_VIOLET, 1.925f), Glyph(0, 6, SCRIPT_VIOLET, 1.925f), Glyph(0, 7, SCRIPT_VIOLET, 1.925f),
    Glyph(1, 0, SCRIPT_TEAL, 1.1f), Glyph(1, 1, SCRIPT_TEAL, 1.1f), Glyph(1, 2, SCRIPT_TEAL, 1.1f), Glyph(1, 3, SCRIPT_TEAL, 1.1f),
    Glyph(1, 4, SCRIPT_TEAL, 1.1f),
};

const NeonFixture NEON_FIXTURES[NEON_FIXTURE_COUNT] = {
    // The HOTEL blade, standing out from the right wall, facing up the alley.
    {{{5.3f, 7.0f, -23.42f}, UP_ALLEY_RIGHT, UP, 1.1f, 5.2f}, 0.15f, 0, 5, HOTEL_RED},
    {{{LEFT_WALL_X, 4.3f, -15.0f}, LEFT_WALL_RIGHT, UP, 2.0f, 2.9f}, 0.05f, 5, 4, RAMEN_AMBER},
    {{{RIGHT_WALL_X, 5.6f, -31.5f}, RIGHT_WALL_RIGHT, UP, 1.9f, 1.9f}, 0.05f, 9, 1, COCKTAIL_MAGENTA},
    {{{LEFT_WALL_X, 3.4f, -33.0f}, LEFT_WALL_RIGHT, UP, 3.2f, 1.1f}, 0.05f, 10, 2, OPEN_ORANGE},
    {{{RIGHT_WALL_X, 4.9f, -7.5f}, RIGHT_WALL_RIGHT, UP, 1.6f, 1.6f}, 0.05f, 12, 2, PHARMACY_GREEN},
    {{{LEFT_WALL_X, 7.6f, -22.0f}, LEFT_WALL_RIGHT, UP, 2.7f, 1.8f}, 0.05f, 14, 5, EYE_CYAN},
    {{{RIGHT_WALL_X, 5.0f, -36.5f}, RIGHT_WALL_RIGHT, UP, 0.7f, 4.6f}, 0.05f, 19, 8, SCRIPT_VIOLET},
    {{{LEFT_WALL_X, 8.2f, -26.3f}, LEFT_WALL_RIGHT, UP, 0.7f, 2.9f}, 0.05f, 27, 5, SCRIPT_TEAL},
};

float ElementBrightness(const SignElement &element, float seconds)
{
    switch (element.animation) {
    case SignAnimation::STEADY:
        return 1.0f;
    case SignAnimation::DYING: {
        float catching = std::sin(seconds * 13.0f) * std::sin(seconds * 7.7f) * std::sin(seconds * 2.3f);
        return catching > 0.3f ? 0.85f : 0.1f + 0.05f * std::sin(seconds * 120.0f);
    }
    case SignAnimation::FRAMES:
        return static_cast<int>(seconds * 4.0f) % 3 == element.parameter ? 0.9f : 0.0f;
    case SignAnimation::BLINK:
        return std::fmod(seconds, 1.0f) < 0.6f ? 1.0f : 0.0f;
    case SignAnimation::PULSE:
        return 0.6f + 0.4f * std::sin(seconds * static_cast<float>(element.parameter));
    case SignAnimation::EYE_OPEN:
        return EyeClosed(seconds) ? 0.0f : 1.0f;
    case SignAnimation::IRIS:
        return !EyeClosed(seconds) && EyeDirection(seconds) == element.parameter ? 1.0f : 0.0f;
    case SignAnimation::LID:
        return EyeClosed(seconds) ? 1.0f : 0.0f;
    case SignAnimation::CHASE: {
        int lit = static_cast<int>(seconds * 3.0f) % atlas::SCRIPT_GLYPHS;
        return lit == element.parameter ? 1.0f : 0.45f;
    }
    }
    return 1.0f;
}

}  // namespace neon_alley
