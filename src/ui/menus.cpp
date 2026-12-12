// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Menus and navigation (ui.hpp): directions from the D-pad or the stick, the tabs' buttons, menus of large buttons, and
// the launch animation (XODK Dash's: a flash, the line, a fade to black).

#include <xodk/ui/ui.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace xodk::ui {

namespace {

using input::gamepad::Button;

}  // namespace

Direction GetDirection(Button button)
{
    switch (button) {
    case Button::DPAD_UP:
    case Button::LEFT_STICK_UP:
        return Direction::UP;
    case Button::DPAD_DOWN:
    case Button::LEFT_STICK_DOWN:
        return Direction::DOWN;
    case Button::DPAD_LEFT:
    case Button::LEFT_STICK_LEFT:
        return Direction::LEFT;
    case Button::DPAD_RIGHT:
    case Button::LEFT_STICK_RIGHT:
        return Direction::RIGHT;
    default:
        break;
    }
    return Direction::NONE;
}

// --- Directional focus

int FindFocus(std::span<const Rect> targets, int focused, Direction direction)
{
    if (focused < 0 || focused >= static_cast<int>(targets.size()) || direction == Direction::NONE)
        return focused;
    const Rect &from = targets[static_cast<size_t>(focused)];
    float fromX = from.x + from.w / 2;
    float fromY = from.y + from.h / 2;
    int best = focused;
    float bestScore = 0;
    for (size_t index = 0; index < targets.size(); index++) {
        if (static_cast<int>(index) == focused)
            continue;
        const Rect &target = targets[index];
        float dx = target.x + target.w / 2 - fromX;
        float dy = target.y + target.h / 2 - fromY;
        // How far it lies along the direction, and how far off to the side.
        bool across = direction == Direction::LEFT || direction == Direction::RIGHT;
        float along = direction == Direction::RIGHT ? dx : direction == Direction::LEFT ? -dx : direction == Direction::DOWN ? dy : -dy;
        float aside = across ? std::fabs(dy) : std::fabs(dx);
        if (along <= 0.5f)
            continue;
        float score = along + 2 * aside;
        if (best == focused || score < bestScore) {
            best = static_cast<int>(index);
            bestScore = score;
        }
    }
    return best;
}

int PressFocus(std::span<const Rect> targets, int focused, Button button)
{
    return FindFocus(targets, focused, GetDirection(button));
}

void DrawFocusRing(const Rect &rect, float radius)
{
    const Theme &theme = GetTheme();
    float pulse = 0.6f + 0.4f * std::sin(GetTime() * 4);
    Rect ring{rect.x - 3, rect.y - 3, rect.w + 6, rect.h + 6};
    DrawGlow(ring, radius + 3, FadeColour(theme.accent, 0.3f * pulse), 6);
    StrokeRounded(ring, radius + 3, 2, FadeColour(theme.accentPale, pulse));
}

int PressTabs(int selected, int count, Button button)
{
    if (count <= 0)
        return selected;
    if (button == Button::LEFT_TRIGGER)
        return (selected + count - 1) % count;
    if (button == Button::RIGHT_TRIGGER)
        return (selected + 1) % count;
    return selected;
}

Hint GetTabsHint()
{
    return Hint{PillGlyph("LT RT"), Translate("TABS")};
}

MenuResult PressMenu(MenuState &menu, int count, Button button, bool repeat)
{
    if (count <= 0)
        return MenuResult::NONE;
    Direction direction = GetDirection(button);
    if (direction == Direction::UP || direction == Direction::DOWN) {
        int step = direction == Direction::UP ? -1 : 1;
        int next = menu.selected + step;
        // A held direction stops at the ends; a fresh press wraps round.
        if (next < 0 || next >= count) {
            if (repeat)
                return MenuResult::NONE;
            next = (next + count) % count;
        }
        menu.selected = next;
        return MenuResult::MOVED;
    }
    if (button == Button::A) {
        menu.selected = std::clamp(menu.selected, 0, count - 1);
        return MenuResult::CHOSEN;
    }
    return button == Button::B ? MenuResult::CANCELLED : MenuResult::NONE;
}

void DrawMenu(const Rect &area, const std::vector<std::string> &items, const MenuState &menu, float buttonHeight)
{
    float gap = buttonHeight / 2;
    auto count = static_cast<float>(items.size());
    float height = count * buttonHeight + std::max(0.0f, count - 1) * gap;
    float width = std::min(area.w, 400.0f);
    float x = area.x + (area.w - width) / 2;
    float y = area.y + std::max(0.0f, (area.h - height) / 2);
    // The theme's menu size (3 at 720p, 2 at 480p unless the theme says), smaller where the button is not tall enough;
    // DrawBoxButton makes a label smaller still where the button is too narrow for it.
    const Theme &theme = GetTheme();
    float wanted = theme.menuTextScale > 0 ? theme.menuTextScale : graphics::canvas::GetOutputHeight() > 480 ? 3.0f : 2.0f;
    float scale = std::clamp((buttonHeight - 16) / GetTextHeight(), 1.0f, wanted);
    // One size for every label: the largest the widest label fits at (DrawBoxButton's room for a menu button).
    float room = width - 16 - 36;
    for (const std::string &item : items) {
        float itemWidth = MeasureText(item);
        if (itemWidth > 0)
            scale = std::max(1.0f, std::min(scale, room / itemWidth));
    }
    for (int index = 0; index < static_cast<int>(items.size()); index++) {
        DrawBoxButton(Rect{x, y, width, buttonHeight}, items[static_cast<size_t>(index)], index == menu.selected, BoxButtonOptions{scale, true});
        y += buttonHeight + gap;
    }
}

void PlayLaunch(const std::string &text, const DrawBehind &behind, float seconds)
{
    PlayLaunch(text, std::string(), behind, seconds);
}

void PlayLaunch(const std::string &text, const std::string &detail, const DrawBehind &behind, float seconds)
{
    const Theme &theme = GetTheme();
    float start = -1;
    for (;;) {
        BeginFrame();
        if (start < 0)
            start = GetTime();
        float since = GetTime() - start;
        if (behind)
            behind();
        Rect screen = GetScreenArea();
        FillDown(screen, FadeColour(theme.accentPale, std::max(0.0f, 0.6f - since * 3)), FadeColour(theme.accent, std::max(0.0f, 0.4f - since * 2)),
                 Blend::ADD);
        float dark = SmoothStep(since / seconds);
        FillDown(screen, MakeColour(0, dark), MakeColour(0, dark));
        float scale = MeasureText(text, 2) > screen.w - 40 ? 1.0f : 2.0f;
        float shown = SmoothStep(since / 0.2f);
        DrawShadowedText((screen.w - MeasureText(text, scale)) / 2, screen.h / 2 - 8, text, FadeColour(theme.accentLight, shown), scale);
        // The detail under it, wrapped, as long as the text stands.
        float y = screen.h / 2 - 8 + GetTextHeight(scale) + 10;
        for (const std::string &line : WrapToWidth(detail, screen.w - 40)) {
            DrawShadowedText((screen.w - MeasureText(line)) / 2, y, line, FadeColour(theme.dimText, shown));
            y += GetTextHeight() + 4;
        }
        EndFrame();
        if (since >= seconds)
            return;
    }
}

}  // namespace xodk::ui
