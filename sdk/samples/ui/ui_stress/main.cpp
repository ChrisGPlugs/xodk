// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// ui_stress: XODK UI's widgets with what makes layouts fail, to catch fitting bugs in a screenshot rather than in a
// title: a row of 30 tabs that scrolls, LONG TEXT (long labels in narrow buttons, a dialog with a long title and detail,
// text fitted over lines), VALUES (0, 999 and 999 OF 999 in selectors, badges, bars and sliders), NARROW (panels 140
// and 200 units wide) and LIST (200 rows of long names). The frame's draws, vertices and time stay on screen
// (ui::DrawDebugOverlay); Y outlines the layout's rectangles (ui::DrawDebugBounds) and X switches between the 854 and
// the 640 unit layout, so both screen widths are seen on one console.

#include <array>
#include <cstdio>
#include <string>
#include <vector>
#include <xodk.hpp>

namespace {

namespace ui = xodk::ui;
namespace canvas = xodk::graphics::canvas;
namespace gamepad = xodk::input::gamepad;
using gamepad::Button;

constexpr int TAB_COUNT = 30;
constexpr int LIST_ROWS = 200;
constexpr float LIST_ROW_HEIGHT = 20;
const std::string LONG_NAME = "A SAVE NAME FAR LONGER THAN ANY ROW HAS ROOM FOR, WITH MORE WORDS AFTER IT";
const std::string WRAPPED_TEXT = LONG_NAME + " AND STILL MORE TEXT TO WRAP OVER THREE LINES";
const std::string DIALOG_DETAIL = LONG_NAME + ", " + LONG_NAME;

// What the screen shows: the tab, the list's selection, the dialog, the outlines, the layout's width.
struct Stress {
    int tab = 0;
    ui::TabsState tabs;
    int listSelected = 0;
    ui::ListState list;
    bool dialog = false;
    bool bounds = false;
    bool switchWidth = false;  // X was pressed: the other layout width
    bool running = true;
    std::vector<ui::Rect> outlined;  // the rectangles laid out this frame, for the outlines
};

// The tabs' labels, made once: a list the screen draws every frame is kept, not built each time.
const std::vector<std::string> &TabLabels()
{
    static const std::vector<std::string> labels = [] {
        std::vector<std::string> made{"LONG TEXT", "VALUES", "NARROW", "LIST"};
        for (int tab = static_cast<int>(made.size()) + 1; tab <= TAB_COUNT; tab++)
            made.push_back("TAB " + std::to_string(tab));
        return made;
    }();
    return labels;
}

void Press(Stress &stress, Button button)
{
    if (stress.dialog) {
        stress.dialog = button != Button::A && button != Button::B;
        return;
    }
    stress.tab = ui::PressTabs(stress.tab, TAB_COUNT, button);
    if (button == Button::BACK)
        stress.running = false;
    else if (button == Button::Y)
        stress.bounds = !stress.bounds;
    else if (button == Button::X)
        stress.switchWidth = true;
    else if (button == Button::A && stress.tab == 0)
        stress.dialog = true;
    else if (stress.tab == 3 && ui::GetDirection(button) == ui::Direction::UP)
        stress.listSelected = std::max(0, stress.listSelected - 1);
    else if (stress.tab == 3 && ui::GetDirection(button) == ui::Direction::DOWN)
        stress.listSelected = std::min(LIST_ROWS - 1, stress.listSelected + 1);
}

// --- Drawing

void DrawLongText(Stress &stress, const ui::Panel &panel)
{
    const ui::Theme &theme = ui::GetTheme();
    ui::Stack rows(ui::Rect{panel.x, panel.y, panel.width, panel.bottom - panel.y}, 10);
    ui::Rect buttons = rows.Row(32);
    std::array<ui::Rect, 4> columns{};
    ui::SplitColumns(buttons, columns, 8);
    const char *labels[] = {"APPLY ALL CHANGES NOW", "OK", "RESET EVERY SETTING TO ITS DEFAULT", "CANCEL"};
    for (size_t index = 0; index < columns.size(); index++) {
        ui::DrawBoxButton(columns[index], labels[index], index == 1, ui::BoxButtonOptions{.chevron = index == 2});
        stress.outlined.push_back(columns[index]);
    }
    ui::Rect fitted = rows.Row(60);
    stress.outlined.push_back(fitted);
    ui::DrawFittedText(fitted.x, fitted.y, ui::FitText(WRAPPED_TEXT, fitted.w / 2, 2, 1, 3),
                       theme.text);
    ui::Rect shortened = rows.Row(ui::GetTextHeight());
    stress.outlined.push_back(shortened);
    ui::DrawText(shortened.x, shortened.y, ui::FitText(LONG_NAME, shortened.w / 2).lines[0], theme.accentPale);
    ui::Rect hints = rows.Row(20);
    // Hints, status lines and dialogs hold their words as strings: ones that do not change are made once.
    static const std::vector<ui::Hint> longHints{
        {ui::GamepadGlyph(Button::A), "A HINT WITH A LONG LABEL"}, {ui::PillGlyph("START"), "ANOTHER ONE"}, {ui::GamepadGlyph(Button::B), "B"}};
    ui::DrawHints(hints.x, hints.y, longHints);
}

void DrawValues(Stress &stress, const ui::Panel &panel)
{
    ui::Stack rows(ui::Rect{panel.x, panel.y, panel.width, panel.bottom - panel.y}, 12);
    for (float fraction : {0.0f, 1.0f}) {
        ui::Rect row = rows.Row(24);
        stress.outlined.push_back(row);
        std::array<ui::Rect, 4> parts{};
        ui::SplitColumns(row, parts, 12);
        ui::DrawSelector(parts[0].x, ui::CentreIn(row, ui::GetSelectorHeight()), fraction > 0 ? "999 OF 999" : "0", fraction > 0, fraction == 0);
        ui::DrawBadge(parts[1].x, ui::CentreIn(row, ui::GetSelectorHeight()), fraction > 0 ? "999" : "0", ui::GetTheme().accent);
        ui::DrawProgressBar(ui::Rect{parts[2].x, ui::CentreIn(row, 10), parts[2].w, 10}, fraction, fraction > 0);
        ui::DrawSlider(ui::Rect{parts[3].x, ui::CentreIn(row, 12), parts[3].w, 12}, fraction, fraction > 0);
    }
    ui::Rect switches = rows.Row(24);
    float x = switches.x;
    for (bool on : {false, true})
        x += ui::DrawSwitch(x, ui::CentreIn(switches, ui::GetSwitchHeight()), on, on) + 16;
}

void DrawNarrow(Stress &stress, const ui::Panel &panel)
{
    float x = panel.x;
    for (float width : {140.0f, 200.0f}) {
        ui::Rect area{x, panel.y, width, panel.bottom - panel.y};
        stress.outlined.push_back(area);
        ui::Panel narrow = ui::DrawPanel(area);
        ui::DrawPanelHeading(narrow, "A HEADING TOO LONG FOR THE PANEL");
        ui::DrawPanelSection(narrow, "SECTION", "A NOTE", "999");
        static const std::vector<ui::StatusLine> longLine{{"A STATUS LINE LONGER THAN THE PANEL", ui::GetTheme().warning}};
        narrow.y = ui::DrawStatus(narrow.x, narrow.y, narrow.width, "STATUS", ui::Lamp::WAITING, longLine);
        ui::DrawBoxButton(ui::Rect{narrow.x, narrow.y + 8, narrow.width, 28}, "A LONG BUTTON LABEL", true);
        x += width + 16;
    }
}

void DrawList(Stress &stress, const ui::Panel &panel)
{
    const ui::Theme &theme = ui::GetTheme();
    ui::Rect area{panel.x, panel.y, panel.width, panel.bottom - panel.y};
    stress.outlined.push_back(area);
    ui::ListView view = ui::BeginList(area, LIST_ROWS, LIST_ROW_HEIGHT, stress.listSelected, stress.list);
    for (int row = 0; row < LIST_ROWS; row++) {
        if (!ui::IsRowVisible(view, row))
            continue;
        ui::Rect rect = ui::ListRow(view, row);
        // Numbers written into buffers on the stack: a row drawn every frame builds no strings.
        std::array<char, 16> size{};
        std::snprintf(size.data(), size.size(), "%d KB", row * 37 % 1000);
        float sizeWidth = ui::MeasureText(size.data());
        std::array<char, 128> name{};
        std::snprintf(name.data(), name.size(), "%d %s", row + 1, LONG_NAME.c_str());
        const ui::FittedText &fitted = ui::FitText(name.data(), rect.w - sizeWidth - 40);
        ui::DrawText(rect.x + 16, rect.y + 6, fitted.lines[0], row == stress.listSelected ? theme.accentPale : theme.text);
        ui::DrawText(rect.x + rect.w - sizeWidth - 8, rect.y + 6, size.data(), theme.dimText);
    }
    ui::EndList(view);
}

void Draw(Stress &stress)
{
    const ui::Theme &theme = ui::GetTheme();
    stress.outlined.clear();
    ui::BeginFrame();
    ui::Rect screen = ui::GetScreenArea();
    ui::Rect area{20, 40, screen.w - 40, screen.h - 90};
    ui::Panel panel = ui::DrawTabs(area, TabLabels(), stress.tab, stress.tabs);
    {
        ui::ClipScope clip(panel.rect);
        ui::OffsetScope slide(ui::GetTabSlide(stress.tabs), 0);
        if (stress.tab == 0)
            DrawLongText(stress, panel);
        else if (stress.tab == 1)
            DrawValues(stress, panel);
        else if (stress.tab == 2)
            DrawNarrow(stress, panel);
        else if (stress.tab == 3)
            DrawList(stress, panel);
        else
            ui::DrawCentredText(panel.x + panel.width / 2, panel.y + 40, TabLabels()[static_cast<size_t>(stress.tab)], theme.dimText, 2);
    }
    if (stress.bounds)
        ui::DrawDebugBounds(stress.outlined);
    if (stress.dialog) {
        static const ui::Dialog dialog = [] {
            ui::Dialog made;
            made.kind = ui::DialogKind::QUESTION;
            made.title = "A DIALOG TITLE THAT IS FAR TOO LONG TO FIT ON ONE LINE AT ANY SCALE";
            made.detail = DIALOG_DETAIL;
            made.alert = "AND AN ALERT LINE AFTER IT.";
            return made;
        }();
        ui::DrawDialog(screen, dialog);
    } else {
        ui::DrawHints(20, screen.h - 34,
                      {ui::GetTabsHint(), {ui::GamepadGlyph(Button::A), "DIALOG"}, {ui::GamepadGlyph(Button::Y), "BOUNDS"},
                       {ui::GamepadGlyph(Button::X), screen.w > 640 ? "640 WIDE" : "854 WIDE"}, {ui::GamepadGlyph(Button::BACK), "QUIT"}});
    }
    ui::DrawDebugOverlay();
    ui::EndFrame();
}

}  // namespace

int main()
{
    if (!ui::Open())
        return 1;
    Stress stress;
    while (stress.running) {
        gamepad::ButtonEvent event;
        while (gamepad::NextButtonEvent(&event)) {
            if (event.pressed)
                Press(stress, event.button);
        }
        // X switches between the 854 and the 640 unit layout, whatever the screen (854 is squeezed into a 480-line one,
        // as on a TV set to widescreen).
        if (stress.switchWidth) {
            stress.switchWidth = false;
            canvas::SetLogicalSize(ui::GetScreenArea().w > 640 ? 640 : 854, 480);
        }
        Draw(stress);
    }
    ui::Close();
    return 0;
}
