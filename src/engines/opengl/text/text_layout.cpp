// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The text helper's layout (text_layout.h): the font texture's texels from the overlay font (graphics/gpu's 8 x 8 font,
// MIT), the glyph quads of a string and its size (MeasureString). No GL: tests/gl_text_statistics_host runs it on the
// build machine.

#include "engines/opengl/text/text_layout.h"

#include <algorithm>

namespace xodk::graphics::gl {

namespace {

// The overlay font: 8 bytes a character, a byte a row, the leftmost pixel in the top bit.
constexpr uint8_t FONT[] = {
#include "graphics/gpu/overlay_font.inc"
};

static_assert(sizeof(FONT) == 256 * TEXT_GLYPH_PIXELS);
static_assert(GLYPH_COUNT <= FONT_COLUMNS * (FONT_TEXTURE_HEIGHT / TEXT_GLYPH_PIXELS));

// The glyph a character draws: its index from FIRST_GLYPH.
int GlyphOf(char character)
{
    auto code = static_cast<unsigned char>(character);
    if (code < static_cast<unsigned char>(FIRST_GLYPH) || code >= static_cast<unsigned char>(FIRST_GLYPH) + GLYPH_COUNT)
        code = static_cast<unsigned char>(UNKNOWN_GLYPH);
    return code - FIRST_GLYPH;
}

// The column a tab at column moves to.
int NextTabStop(int column)
{
    return (column / TAB_CHARACTERS + 1) * TAB_CHARACTERS;
}

// Appends the quads of text's glyphs at (x, y) in one colour (0xAARRGGBB).
void LayOutGlyphs(const char *text, float x, float y, float scale, uint32_t color, std::vector<GlyphVertex> &vertices)
{
    const uint8_t bytes[4] = {static_cast<uint8_t>(color >> 16), static_cast<uint8_t>(color >> 8), static_cast<uint8_t>(color),
                              static_cast<uint8_t>(color >> 24)};
    const float side = TEXT_GLYPH_PIXELS * scale;
    const float lineStep = TEXT_LINE_PIXELS * scale;
    constexpr float GLYPH_U = static_cast<float>(TEXT_GLYPH_PIXELS) / FONT_TEXTURE_WIDTH;
    constexpr float GLYPH_V = static_cast<float>(TEXT_GLYPH_PIXELS) / FONT_TEXTURE_HEIGHT;
    int line = 0;
    int column = 0;
    for (const char *next = text; *next != '\0'; next++) {
        if (*next == '\n') {
            line++;
            column = 0;
            continue;
        }
        if (*next == '\t') {
            column = NextTabStop(column);
            continue;
        }
        int glyph = GlyphOf(*next);
        float left = x + static_cast<float>(column) * side;
        float top = y + static_cast<float>(line) * lineStep;
        column++;
        if (*next == ' ')
            continue;
        float u = static_cast<float>(glyph % FONT_COLUMNS) * GLYPH_U;
        float v = static_cast<float>(glyph / FONT_COLUMNS) * GLYPH_V;
        const GlyphVertex corners[4] = {
            {left, top, u, v, {bytes[0], bytes[1], bytes[2], bytes[3]}},
            {left + side, top, u + GLYPH_U, v, {bytes[0], bytes[1], bytes[2], bytes[3]}},
            {left + side, top + side, u + GLYPH_U, v + GLYPH_V, {bytes[0], bytes[1], bytes[2], bytes[3]}},
            {left, top + side, u, v + GLYPH_V, {bytes[0], bytes[1], bytes[2], bytes[3]}},
        };
        vertices.insert(vertices.end(), std::begin(corners), std::end(corners));
    }
}

}  // namespace

void MakeFontTexels(uint8_t (&texels)[FONT_TEXTURE_HEIGHT][FONT_TEXTURE_WIDTH])
{
    for (auto &row : texels)
        std::fill(std::begin(row), std::end(row), uint8_t{0});
    for (int glyph = 0; glyph < GLYPH_COUNT; glyph++) {
        int left = (glyph % FONT_COLUMNS) * TEXT_GLYPH_PIXELS;
        int top = (glyph / FONT_COLUMNS) * TEXT_GLYPH_PIXELS;
        const uint8_t *rows = &FONT[(FIRST_GLYPH + glyph) * TEXT_GLYPH_PIXELS];
        for (int row = 0; row < TEXT_GLYPH_PIXELS; row++) {
            for (int pixel = 0; pixel < TEXT_GLYPH_PIXELS; pixel++) {
                if ((rows[row] & (0x80 >> pixel)) != 0)
                    texels[top + row][left + pixel] = 0xFF;
            }
        }
    }
}

size_t LayOutText(const char *text, float x, float y, const TextStyle &style, std::vector<GlyphVertex> &vertices)
{
    size_t before = vertices.size();
    if ((style.shadowColor >> 24) != 0)
        LayOutGlyphs(text, x + style.scale, y + style.scale, style.scale, style.shadowColor, vertices);
    // The outline: four copies one font pixel left, right, up and down, under the text.
    if ((style.outlineColor >> 24) != 0) {
        const float offsets[4][2] = {{-1.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, -1.0f}, {0.0f, 1.0f}};
        for (const auto &offset : offsets)
            LayOutGlyphs(text, x + offset[0] * style.scale, y + offset[1] * style.scale, style.scale, style.outlineColor, vertices);
    }
    LayOutGlyphs(text, x, y, style.scale, style.color, vertices);
    return vertices.size() - before;
}

TextSize MeasureString(const char *text, float scale)
{
    int lines = 1;
    int column = 0;
    int longest = 0;
    for (const char *next = text; *next != '\0'; next++) {
        if (*next == '\n') {
            lines++;
            column = 0;
        } else if (*next == '\t') {
            column = NextTabStop(column);
        } else {
            column++;
        }
        longest = std::max(longest, column);
    }
    float height = static_cast<float>((lines - 1) * TEXT_LINE_PIXELS + TEXT_GLYPH_PIXELS) * scale;
    return TextSize{static_cast<float>(longest * TEXT_GLYPH_PIXELS) * scale, height};
}

}  // namespace xodk::graphics::gl
