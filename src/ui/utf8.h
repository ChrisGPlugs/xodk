// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// UTF-8 for the widgets' text (drawing.cpp, keyboard.cpp): text is cut, wrapped, counted and edited a whole character
// at a time, never inside one, as the canvas draws it (a character is one code point).

#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>

namespace xodk::ui {

// Whether byte continues a character (10xxxxxx).
[[nodiscard]] inline bool ContinuesCharacter(char byte)
{
    return (static_cast<unsigned char>(byte) & 0xC0) == 0x80;
}

// Where the character after the one at index starts (text.size() at the end).
[[nodiscard]] inline size_t NextCharacter(std::string_view text, size_t index)
{
    if (index >= text.size())
        return text.size();
    index++;
    while (index < text.size() && ContinuesCharacter(text[index]))
        index++;
    return index;
}

// Where the character before index starts (0 at the start).
[[nodiscard]] inline size_t PreviousCharacter(std::string_view text, size_t index)
{
    if (index == 0)
        return 0;
    index = std::min(index, text.size()) - 1;
    while (index > 0 && ContinuesCharacter(text[index]))
        index--;
    return index;
}

// How many characters text holds.
[[nodiscard]] inline size_t CountCharacters(const std::string &text)
{
    size_t count = 0;
    for (char byte : text) {
        if (!ContinuesCharacter(byte))
            count++;
    }
    return count;
}

// How many bytes the first characters of text take (all of it when it has fewer).
[[nodiscard]] inline size_t BytesOfCharacters(const std::string &text, size_t characters)
{
    size_t index = 0;
    for (size_t counted = 0; counted < characters && index < text.size(); counted++)
        index = NextCharacter(text, index);
    return index;
}

}  // namespace xodk::ui
