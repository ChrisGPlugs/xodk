// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Button glyphs and hints (ui.hpp): pills with a button's name, round buttons with a letter or a shape, and the hints a
// legend shows ("A SELECT  B BACK").

#include <xodk/ui/ui.hpp>

#include "ui/scratch_text.h"

#include <algorithm>
#include <array>

namespace xodk::ui {

namespace {

using input::gamepad::Button;

// The space between a glyph and its label, and after a hint.
constexpr float GLYPH_GAP = 6;
constexpr float HINT_GAP = 18;

// The colours of the controller's buttons.
constexpr uint32_t BUTTON_A = 0x47C83E;
constexpr uint32_t BUTTON_B = 0xE53935;
constexpr uint32_t BUTTON_X = 0x2F7FE0;
constexpr uint32_t BUTTON_Y = 0xF5C518;
constexpr uint32_t BUTTON_BLACK = 0x2A2A2A;
constexpr uint32_t BUTTON_WHITE = 0xE8E8E8;

// Whether shape is one of the D-pad's arrows (or a pair of them).
bool IsArrow(ButtonShape shape)
{
    return shape >= ButtonShape::LEFT;
}

// A solid arrow pointing in direction (LEFT, RIGHT, UP or DOWN), centred at x, y, size across.
void DrawArrow(ButtonShape direction, float x, float y, float size, Colour colour)
{
    float half = size / 2;
    float depth = size * 0.45f;
    std::array<Point, 3> points{};
    switch (direction) {
    case ButtonShape::LEFT:
        points = {{{x - depth, y}, {x + depth, y - half}, {x + depth, y + half}}};
        break;
    case ButtonShape::RIGHT:
        points = {{{x + depth, y}, {x - depth, y + half}, {x - depth, y - half}}};
        break;
    case ButtonShape::UP:
        points = {{{x, y - depth}, {x + half, y + depth}, {x - half, y + depth}}};
        break;
    default:
        points = {{{x, y + depth}, {x - half, y - depth}, {x + half, y - depth}}};
        break;
    }
    FillPolygon(points, colour, colour);
}

// The arrows of shape centred at x, y, each size across: one, or a pair side by side.
void DrawArrows(ButtonShape shape, float x, float y, float size, Colour colour)
{
    float offset = size * 0.75f;
    if (shape == ButtonShape::LEFT_RIGHT) {
        DrawArrow(ButtonShape::LEFT, x - offset, y, size, colour);
        DrawArrow(ButtonShape::RIGHT, x + offset, y, size, colour);
    } else if (shape == ButtonShape::UP_DOWN) {
        DrawArrow(ButtonShape::UP, x - offset, y, size, colour);
        DrawArrow(ButtonShape::DOWN, x + offset, y, size, colour);
    } else {
        DrawArrow(shape, x, y, size, colour);
    }
}

// How wide a pill glyph is: its name and a margin, or its arrows.
float MeasurePill(const ButtonGlyph &glyph)
{
    if (IsArrow(glyph.shape))
        return glyph.shape == ButtonShape::LEFT_RIGHT || glyph.shape == ButtonShape::UP_DOWN ? 26 : 16;
    return MeasureText(glyph.label) + 8;
}

// The shape on a round button centred at x, y, size across, in colour.
void DrawShape(ButtonShape shape, float x, float y, float size, Colour colour)
{
    if (IsArrow(shape)) {
        DrawArrows(shape, x, y, shape == ButtonShape::LEFT_RIGHT || shape == ButtonShape::UP_DOWN ? size * 0.6f : size, colour);
        return;
    }
    float half = size / 2;
    float line = std::max(1.5f, size / 6);
    switch (shape) {
    case ButtonShape::TRIANGLE: {
        float height = size * 0.87f;
        std::array<Point, 3> outer{{{x, y - height * 0.6f}, {x + half, y + height * 0.4f}, {x - half, y + height * 0.4f}}};
        std::array<Point, 3> inner{{{x, y - height * 0.6f + line * 1.9f}, {x + half - line * 1.7f, y + height * 0.4f - line},
                                    {x - half + line * 1.7f, y + height * 0.4f - line}}};
        FillBand(outer, inner, colour);
        break;
    }
    case ButtonShape::CIRCLE:
        StrokeCircle(x, y, half - line / 2, line, colour);
        break;
    case ButtonShape::SQUARE:
        StrokeRounded(Rect{x - half, y - half, size, size}, 1, line, colour);
        break;
    case ButtonShape::CROSS: {
        float arm = half * 0.95f;
        float width = line * 0.7f;
        FillPolygon({{x - arm, y - arm + width}, {x - arm + width, y - arm}, {x + arm, y + arm - width}, {x + arm - width, y + arm}}, colour, colour);
        FillPolygon({{x + arm - width, y - arm}, {x + arm, y - arm + width}, {x - arm + width, y + arm}, {x - arm, y + arm - width}}, colour, colour);
        break;
    }
    default:
        break;
    }
}

}  // namespace

ButtonGlyph PillGlyph(const std::string &label)
{
    return ButtonGlyph{false, label, ButtonShape::LETTER, Colour{1, 1, 1, 1}};
}

ButtonGlyph RoundGlyph(const std::string &letter, Colour colour)
{
    return ButtonGlyph{true, letter, ButtonShape::LETTER, colour};
}

ButtonGlyph ShapeGlyph(ButtonShape shape, Colour colour)
{
    return ButtonGlyph{true, "", shape, colour};
}

ButtonGlyph ArrowGlyph(ButtonShape arrows)
{
    return ButtonGlyph{false, "", arrows, Colour{1, 1, 1, 1}};
}

ButtonGlyph GamepadGlyph(Button button)
{
    switch (button) {
    case Button::A:
        return RoundGlyph("A", MakeColour(BUTTON_A));
    case Button::B:
        return RoundGlyph("B", MakeColour(BUTTON_B));
    case Button::X:
        return RoundGlyph("X", MakeColour(BUTTON_X));
    case Button::Y:
        return RoundGlyph("Y", MakeColour(BUTTON_Y));
    case Button::BLACK:
        return RoundGlyph("", MakeColour(BUTTON_BLACK));
    case Button::WHITE:
        return RoundGlyph("", MakeColour(BUTTON_WHITE));
    default:
        break;
    }
    return PillGlyph(input::gamepad::DescribeButton(button));
}

float DrawButtonGlyph(float x, float y, const ButtonGlyph &glyph, float size)
{
    if (!glyph.round) {
        // A grey pill as tall as the round buttons' faces, the name (or the arrows) in dark.
        float height = size - 3;
        float width = MeasurePill(glyph);
        FillRounded(Rect{x, y + 2, width, height}, height / 2, MakeColour(0xD8D8D8), MakeColour(0x8A8A8A));
        if (IsArrow(glyph.shape))
            DrawArrows(glyph.shape, x + width / 2, y + 2 + height / 2, height * 0.5f, MakeColour(0x101010));
        else
            DrawText(x + 4, y + 2 + (height - GetTextHeight()) / 2, glyph.label, MakeColour(0x101010));
        return width;
    }
    float radius = size / 2;
    float centreX = x + radius;
    float centreY = y + radius;
    // A coloured face with a highlight on its upper half, and a faint glow around it.
    FillCircle(centreX, centreY, radius + 1, FadeColour(glyph.colour, 0.25f), Blend::ADD);
    FillCircle(centreX, centreY, radius, glyph.colour);
    FillCircle(centreX, centreY - radius * 0.22f, radius * 0.66f, MakeColour(0xFFFFFF, 0.25f));
    bool lightFace = glyph.colour.r * 0.3f + glyph.colour.g * 0.59f + glyph.colour.b * 0.11f > 0.35f;
    Colour mark = lightFace ? MakeColour(0x000000) : MakeColour(0xFFFFFF);
    if (glyph.shape == ButtonShape::LETTER) {
        if (!glyph.label.empty()) {
            float textHeight = GetTextHeight();
            DrawText(centreX - MeasureText(glyph.label) / 2, centreY - textHeight / 2 + (textHeight > 8 ? 0 : 0.5f), glyph.label, mark);
        }
    } else {
        DrawShape(glyph.shape, centreX, centreY, size * 0.5f, mark);
    }
    return size;
}

void AssignHint(Hint &hint, input::gamepad::Button button, std::string_view label)
{
    ButtonGlyph glyph = GamepadGlyph(button);
    hint.glyph.round = glyph.round;
    hint.glyph.label.assign(glyph.label);
    hint.glyph.shape = glyph.shape;
    hint.glyph.colour = glyph.colour;
    hint.label.assign(label);
}

float DrawHint(float x, float y, const Hint &hint)
{
    float used = DrawButtonGlyph(x, y, hint.glyph);
    DrawText(x + used + GLYPH_GAP, y + (18 - GetTextHeight()) / 2, hint.label, GetTheme().text);
    return x + used + GLYPH_GAP + MeasureText(hint.label) + HINT_GAP;
}

float DrawHints(float x, float y, std::span<const Hint> hints)
{
    for (const Hint &hint : hints)
        x = DrawHint(x, y, hint);
    return x;
}

float MeasureHints(std::span<const Hint> hints)
{
    float width = 0;
    for (const Hint &hint : hints) {
        float glyph = hint.glyph.round ? 18 : MeasurePill(hint.glyph);
        width += glyph + GLYPH_GAP + MeasureText(hint.label) + HINT_GAP;
    }
    return hints.empty() ? 0 : width - HINT_GAP;
}

float DrawHints(float x, float y, std::initializer_list<Hint> hints)
{
    return DrawHints(x, y, std::span<const Hint>(hints.begin(), hints.size()));
}

float MeasureHints(std::initializer_list<Hint> hints)
{
    return MeasureHints(std::span<const Hint>(hints.begin(), hints.size()));
}

}  // namespace xodk::ui
