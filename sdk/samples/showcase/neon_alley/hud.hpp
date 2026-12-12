// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Text and panels over the frame: SDL_ttf's
// glyphs of the printable ASCII characters in one GL texture, sized for the video mode, drawn in screen pixels for
// the telemetry and the splash's meter.

#pragma once

#include <GL/gl.h>
#include <array>
#include <xodk.hpp>

namespace neon_alley {

using xodk::math::Vector3;

// A glyph's place in the atlas (texels) and how far the pen moves after it.
struct Glyph {
    int x;
    int y;
    int width;
    int height;
};

constexpr char FIRST_GLYPH = ' ';
constexpr char LAST_GLYPH = '~';

struct Hud {
    GLuint texture;
    std::array<Glyph, LAST_GLYPH - FIRST_GLYPH + 1> glyphs;
    int lineHeight;  // pixels
    int screenWidth;
    int screenHeight;
};

// Makes the glyph atlas for a screen of width x height pixels (the letters scale with its height); false if the font
// did not load.
[[nodiscard]] bool CreateHud(Hud &hud, int screenWidth, int screenHeight);
void DestroyHud(Hud &hud);

// Starts drawing over the frame in screen pixels (y down), alpha-blended without depth; EndOverlay puts the GL's state
// back as the renderer expects it.
void BeginOverlay(const Hud &hud);
void EndOverlay();

// A filled rectangle in colour with alpha.
void DrawPanel(float x, float y, float width, float height, Vector3 color, float alpha);
// Text from (x, y) (its top left), scale times the HUD's size; returns its width in pixels.
float DrawText(const Hud &hud, float x, float y, const char *text, Vector3 color, float scale = 1.0f);
// The width text would take.
[[nodiscard]] float MeasureText(const Hud &hud, const char *text, float scale = 1.0f);

}  // namespace neon_alley
