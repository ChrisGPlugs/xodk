// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Text fitted without a heap allocation in a steady frame (drawing.cpp): the widgets shorten labels into buffers they
// keep between frames, which grow to their longest text once and are reused after.

#pragma once

#include <string>
#include <string_view>
#include <xodk/ui/ui.hpp>

namespace xodk::ui {

// Whether text is drawn in capitals now: the theme says so and no AsWrittenScope lives.
[[nodiscard]] bool InCapitals();

// button's hint with label written into hint, reusing its strings (a legend made every frame allocates nothing).
void AssignHint(Hint &hint, input::gamepad::Button button, std::string_view label);

// text in capitals (as UpperCase) written into capitals, which keeps its room between calls.
void UpperCaseInto(std::string_view text, std::string &capitals);

// text when it fits width at scale, else text shortened with ".." (as ShortenToWidth) written into scratch.
[[nodiscard]] std::string_view ShortenInto(std::string_view text, float width, float scale, std::string &scratch);

}  // namespace xodk::ui
