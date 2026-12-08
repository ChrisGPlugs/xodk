// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Text in OpenGL titles: a frame rate, a score, a menu. A built-in 8 x 8 pixel font of printable ASCII, kept in a
// 128 x 64 alpha texture (8 KB) made once, drawn in screen pixels from the top left at a scale and colour: one draw a
// call, the GL state the title set put back after it. The C API is <xodk/graphics/gl/text.h>.
//
// It is meant for debug HUDs, menus in tools and overlays: a title with a look of its own draws its own font (a
// texture of its glyphs, FreeType from the SDK, or SDL_ttf).
//
//     gl::TextFont *font = gl::CreateTextFont();            // once, with the context current
//     ...
//     gl::PrintString(font, 32, 24, {.scale = 3.0f}, "Score %d", score);
//     gl::DrawString(font, 32, 400, "PRESS START", {.color = 0xFFFFD040, .shadowColor = 0xC0000000});
//     gl::SwapBuffers();
//
// Each call sends the GL state the title had again at its next draw (a few hundred push buffer words): draw a HUD as a
// few calls, with "\n" between its lines, rather than one call a word.

#pragma once

#include <cstdarg>
#include <cstdint>

namespace xodk::graphics::gl {

// The font's texture in the context it was made in (CreateTextFont).
struct TextFont;

// A glyph's width and height, and the step from one line's top to the next, in font pixels.
inline constexpr int TEXT_GLYPH_PIXELS = 8;
inline constexpr int TEXT_LINE_PIXELS = 10;

// How DrawString draws.
struct TextStyle {
    float scale = 2.0f;        // screen pixels a font pixel; whole numbers keep the glyphs sharp
    uint32_t color = 0xFFFFFFFF;  // 0xAARRGGBB; alpha below 0xFF blends the text over what is behind it
    uint32_t shadowColor = 0;  // 0xAARRGGBB of a shadow one font pixel right of and below the text; alpha 0: none
    uint32_t outlineColor = 0;  // 0xAARRGGBB of an outline one font pixel wide around the glyphs (four offset copies,
                                // in the same draw); alpha 0: none
};

// A string's size in screen pixels (MeasureString).
struct TextSize {
    float width;
    float height;
};

// Makes the font's texture in the current context; null without a context or GPU memory. Destroy it before the context.
[[nodiscard]] TextFont *CreateTextFont();

// Deletes the font's texture and frees the font. Null does nothing.
void DestroyTextFont(TextFont *font);

// Draws text with its top left at (x, y), in pixels from the top left of what the GL draws into (the window, or the
// bound framebuffer object), over the whole of it whatever the viewport and scissor. "\n" starts a new line under the
// first, "\t" moves to the next column of four characters, and characters outside printable ASCII draw as '?'. The
// text is drawn without depth, lighting, fog or vertex programs, blended over the frame (source alpha), in one draw;
// every GL state the title set is as it was afterwards. Does nothing without a current context or inside glBegin and
// glEnd; draws at once even while a display list is compiled, and is not recorded in it.
void DrawString(TextFont *font, float x, float y, const char *text, const TextStyle &style = {});

// DrawString of printf-style text (floats included; up to 1023 characters).
void PrintString(TextFont *font, float x, float y, const TextStyle &style, const char *format, ...) __attribute__((format(printf, 5, 6)));
void PrintStringArguments(TextFont *font, float x, float y, const TextStyle &style, const char *format, va_list arguments)
    __attribute__((format(printf, 5, 0)));

// The size text takes at scale: its longest line's width, and its lines' height (the last one TEXT_GLYPH_PIXELS high).
// For centring and right-aligning; the shadow adds one font pixel on the right and at the bottom, the outline one on
// every side.
[[nodiscard]] TextSize MeasureString(const char *text, float scale);

}  // namespace xodk::graphics::gl
