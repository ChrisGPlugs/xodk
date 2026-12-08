// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The text helper's layout (text_layout.cpp): the font's texels and the quads of a string's glyphs, worked out on the
// CPU without the GL, so that tests/gl_text_statistics_host checks them on the build machine.

#pragma once

#include <cstdint>
#include <vector>
#include <xodk/graphics/gl/text.hpp>

namespace xodk::graphics::gl {

// The font texture: printable ASCII (0x20 to 0x7F), 16 glyphs a row, 6 rows, in a power-of-two alpha texture (the NV2A
// swizzles it and samples it fastest).
inline constexpr int FONT_TEXTURE_WIDTH = 128;
inline constexpr int FONT_TEXTURE_HEIGHT = 64;
inline constexpr int FONT_COLUMNS = FONT_TEXTURE_WIDTH / TEXT_GLYPH_PIXELS;
inline constexpr char FIRST_GLYPH = 0x20;
inline constexpr int GLYPH_COUNT = 96;
// The glyph a character outside printable ASCII draws as.
inline constexpr char UNKNOWN_GLYPH = '?';
// Tabs move to the next multiple of this many characters.
inline constexpr int TAB_CHARACTERS = 4;

// A corner of a glyph's quad as DrawString sends it: its position in pixels, its font texture coordinates and its colour
// (red, green, blue, alpha bytes, which the NV2A reads in place).
struct GlyphVertex {
    float x;
    float y;
    float u;
    float v;
    uint8_t color[4];
};

static_assert(sizeof(GlyphVertex) == 20);

// The font's alpha texels, row 0 the top: 0xFF where a glyph's pixel is set, 0 elsewhere.
void MakeFontTexels(uint8_t (&texels)[FONT_TEXTURE_HEIGHT][FONT_TEXTURE_WIDTH]);

// Appends the quads (four corners each, clockwise from the top left) of text's glyphs at (x, y) in style: the shadow's
// quads first when it has one, then the outline's four copies (left, right, up, down) when it has one, then the text;
// spaces add none. Returns how many corners it appended.
size_t LayOutText(const char *text, float x, float y, const TextStyle &style, std::vector<GlyphVertex> &vertices);

}  // namespace xodk::graphics::gl
