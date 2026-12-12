// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// What canvas.cpp (which draws text) and font_loading.cpp (which reads TrueType and OpenType files with FreeType) share:
// a loaded font's glyphs in an atlas. The drawing never calls FreeType, so a title that loads no font links none.

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>
#include <xodk/graphics/canvas.hpp>

namespace xodk::graphics::canvas {

// The characters a loaded font has glyphs for, by their place in a table: 32 to 255 (ASCII and Latin-1). Past them, the
// ranges of EXTRA_CHARACTER_RANGES the font has glyphs for, looked up by code point; any other draws as '?'.
inline constexpr uint32_t FIRST_LOADED_CHARACTER = 32;
inline constexpr uint32_t LAST_LOADED_CHARACTER = 255;
inline constexpr size_t LOADED_CHARACTER_COUNT = LAST_LOADED_CHARACTER - FIRST_LOADED_CHARACTER + 1;

// First and last code point of each range loaded past Latin-1: Latin Extended-A (Central European letters), the
// Romanian comma letters, Greek, Cyrillic, general punctuation (dashes, curly quotes, the ellipsis, the per mille), the
// euro sign and the trade mark.
struct CharacterRange {
    uint32_t first;
    uint32_t last;
};
inline constexpr CharacterRange EXTRA_CHARACTER_RANGES[] = {
    {0x0100, 0x017F}, {0x0218, 0x021B}, {0x0384, 0x03CE}, {0x0400, 0x045F}, {0x2010, 0x2027}, {0x2030, 0x203A}, {0x20AC, 0x20AC}, {0x2122, 0x2122},
};

// A glyph: where it is in the atlas (texels), where it stands from the pen (left of it, above the baseline) and how far
// it moves the pen, in output pixels.
struct LoadedGlyph {
    float x;
    float y;
    float width;
    float height;
    float left;
    float top;
    float advance;
};

// A loaded font: its atlas, how many output pixels it was drawn at per canvas unit, its ascent and line height in
// canvas units, and its glyphs.
struct LoadedFont {
    Texture *atlas;
    float pixelsPerUnit;
    float ascent;
    float height;
    std::array<LoadedGlyph, LOADED_CHARACTER_COUNT> glyphs;
    // The glyphs past Latin-1 the font has, by code point in increasing order.
    std::vector<uint32_t> extraCharacters;
    std::vector<LoadedGlyph> extraGlyphs;
};

// Output pixels per canvas unit, down the screen (1.5 for 480 units on 720 lines).
[[nodiscard]] float GetPixelsPerUnit();

// Keeps font and gives it a Font value; nothing when every value is taken.
[[nodiscard]] std::optional<Font> AddLoadedFont(const LoadedFont &font);

}  // namespace xodk::graphics::canvas
