// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of <xodk/graphics/gl/text.hpp>: text in OpenGL titles, in a built-in 8 x 8 pixel font. Each function calls
// its C++ twin.

#pragma once

#include <stdarg.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct xodk_gl_text_font xodk_gl_text_font;

#define XODK_GL_TEXT_GLYPH_PIXELS 8
#define XODK_GL_TEXT_LINE_PIXELS 10

// scale: screen pixels a font pixel; color, shadow_color and outline_color: 0xAARRGGBB (alpha 0: no shadow, no outline).
typedef struct xodk_gl_text_style {
    float scale;
    uint32_t color;
    uint32_t shadow_color;
    uint32_t outline_color;
} xodk_gl_text_style;

typedef struct xodk_gl_text_size {
    float width;
    float height;
} xodk_gl_text_size;

// Scale 2, white, no shadow, no outline.
xodk_gl_text_style xodk_gl_default_text_style(void);
// Null without a current context or GPU memory.
xodk_gl_text_font *xodk_gl_create_text_font(void);
void xodk_gl_destroy_text_font(xodk_gl_text_font *font);
// style null draws with the defaults.
void xodk_gl_draw_string(xodk_gl_text_font *font, float x, float y, const char *text, const xodk_gl_text_style *style);
void xodk_gl_print_string(xodk_gl_text_font *font, float x, float y, const xodk_gl_text_style *style, const char *format, ...)
    __attribute__((format(printf, 5, 6)));
void xodk_gl_print_string_arguments(xodk_gl_text_font *font, float x, float y, const xodk_gl_text_style *style, const char *format, va_list arguments)
    __attribute__((format(printf, 5, 0)));
xodk_gl_text_size xodk_gl_measure_string(const char *text, float scale);

#ifdef __cplusplus
}
#endif
