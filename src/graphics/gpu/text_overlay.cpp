// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2007 Guillaume Lamonoca
// SPDX-FileCopyrightText: 2017 espes
// SPDX-FileCopyrightText: 2017-2020 Jannik Vogel
// SPDX-FileCopyrightText: 2018-2022 Stefan Schmidt
// SPDX-FileCopyrightText: 2019 Lucas Jansson
// SPDX-FileCopyrightText: 2021-2025 Erik Abair
// SPDX-FileCopyrightText: 2026 XODK contributors

// The text overlay: a 16 x 60 character grid the title prints into, drawn into the render target as white Fill
// rectangles, one per run of set pixels in a font row (each font pixel 1 x 2 screen pixels, characters 10 pixels apart,
// rows 25).

#include "graphics/gpu/driver.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace xodk::graphics::gpu {

namespace {

constexpr int ROWS = 16;
constexpr int COLUMNS = 60;
constexpr int LEFT = 20;
constexpr int TOP = 25;
constexpr int CHARACTER_STEP = 10;
constexpr int ROW_STEP = 25;
constexpr int PIXEL_HEIGHT = 2;
constexpr uint32_t WHITE = 0xFFFFFF;

constexpr uint8_t FONT[] = {
#include "overlay_font.inc"
};

static_assert(sizeof(FONT) == 256 * 8);

char grid[ROWS][COLUMNS];
int cursorRow = 0;
int cursorColumn = 0;

void NextRow()
{
    if (++cursorRow >= ROWS) {
        cursorRow = ROWS - 1;
        memmove(&grid[0][0], &grid[1][0], (ROWS - 1) * COLUMNS);
        memset(&grid[ROWS - 1][0], 0, COLUMNS);
    }
    cursorColumn = 0;
}

void PutCharacter(char character)
{
    if (character == '\n') {
        NextRow();
    } else if (character == '\r') {
        cursorColumn = 0;
    } else if (character == '\b') {
        if (--cursorColumn < 0)
            cursorColumn = 0;
    } else if (character >= ' ') {
        grid[cursorRow][cursorColumn++] = character;
        if (cursorColumn >= COLUMNS)
            NextRow();
    }
}

void PutFormatted(const char *format, va_list arguments) __attribute__((format(printf, 1, 0)));

void PutFormatted(const char *format, va_list arguments)
{
    char text[512];
    vsnprintf(text, sizeof(text), format, arguments);
    for (const char *next = text; *next != '\0'; next++)
        PutCharacter(*next);
}

// Draws one font row of character at (x, y) as runs of set pixels.
void DrawFontRow(uint8_t bits, int x, int y)
{
    int runStart = -1;
    for (int pixel = 0; pixel <= 8; pixel++) {
        bool set = pixel < 8 && (bits & (0x80 >> pixel)) != 0;
        if (set && runStart < 0)
            runStart = pixel;
        if (!set && runStart >= 0) {
            Fill(x + runStart, y, pixel - runStart, PIXEL_HEIGHT, WHITE);
            runStart = -1;
        }
    }
}

}  // namespace

void PrintOverlay(const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    PutFormatted(format, arguments);
    va_end(arguments);
}

void PrintOverlayArguments(const char *format, va_list arguments)
{
    PutFormatted(format, arguments);
}

void PrintOverlayAtArguments(int row, int column, const char *format, va_list arguments)
{
    if (row >= 0 && row < ROWS)
        cursorRow = row;
    if (column >= 0 && column < COLUMNS)
        cursorColumn = column;
    PutFormatted(format, arguments);
}

void PrintOverlayAt(int row, int column, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    PrintOverlayAtArguments(row, column, format, arguments);
    va_end(arguments);
}

void ClearOverlay()
{
    cursorRow = 0;
    cursorColumn = 0;
    memset(grid, 0, sizeof(grid));
}

void DrawOverlay()
{
    for (int row = 0; row < ROWS; row++) {
        for (int column = 0; column < COLUMNS; column++) {
            auto character = static_cast<uint8_t>(grid[row][column]);
            if (character == 0 || character == ' ' || character == '\t')
                continue;
            for (int fontRow = 0; fontRow < 8; fontRow++)
                DrawFontRow(FONT[character * 8 + fontRow], LEFT + column * CHARACTER_STEP, TOP + row * ROW_STEP + fontRow * PIXEL_HEIGHT);
        }
    }
}

}  // namespace xodk::graphics::gpu
