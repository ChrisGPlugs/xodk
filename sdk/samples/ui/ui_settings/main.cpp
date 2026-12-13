// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// ui_settings: a title's options screen made with XODK's widgets (<xodk/ui/ui.hpp>): four tabs (VIDEO, AUDIO, CONTROLS,
// PROFILE), each a form (ui::DrawForm, ui::PressForm) of a selector, switches, volume sliders or a player name typed on
// the on-screen keyboard; APPLY and RESET box buttons, a notice when the settings are applied, and a question before
// leaving with changes not applied. The settings are kept in memory only. Drawn on the canvas, read with gamepad button
// events; no SDL and no OpenGL.

#include <algorithm>
#include <string>
#include <vector>
#include <xodk.hpp>

namespace {

namespace canvas = xodk::graphics::canvas;
namespace gamepad = xodk::input::gamepad;
namespace ui = xodk::ui;
using gamepad::Button;

// The logical screen: 854 x 480 units, stretched over 720p or 480p.
constexpr float WIDTH = 854;
constexpr float HEIGHT = 480;
constexpr float HINTS_Y = HEIGHT - 32;

// The tabs, and the panel under them.
enum class Tab : uint8_t {
    VIDEO,
    AUDIO,
    CONTROLS,
    PROFILE,
};
constexpr int TAB_COUNT = 4;
const ui::Rect TABS_AREA{40, 30, WIDTH - 80, 400};

// A row's height.
constexpr float ROW_HEIGHT = 36;

// The box buttons at the bottom of the panel.
constexpr float BUTTON_WIDTH = 160;
constexpr float BUTTON_HEIGHT = 32;
constexpr float BUTTON_GAP = 20;

// Every setting the screen changes.
struct Settings {
    int resolution = 1;       // 0: 480P, 1: 720P
    bool widescreen = true;
    int music = 8;            // tenths of full volume
    int effects = 10;
    bool vibration = true;
    bool invertY = false;
    std::string name = "PLAYER";

    bool operator==(const Settings &) const = default;
};

// What the screen shows: the settings being changed and those last applied, the tab, the tab's form (or the buttons
// below it, APPLY or RESET), the keyboard and the dialog shown.
struct Screen {
    Settings settings;
    Settings applied;
    Tab tab = Tab::VIDEO;
    ui::FormState form;
    bool onButtons = false;            // the focus is on the buttons under the form
    int button = 0;                    // on the buttons: 0 APPLY, 1 RESET
    ui::TextBoxState name{"", 0, 16};  // the name being typed, kept only on ENTER
    ui::TextBoxState nameShown;        // what the NAME field shows
    bool typing = false;
    ui::KeyboardState keyboard;
    bool savedNotice = false;          // the SETTINGS SAVED notice is up
    bool leaveQuestion = false;        // the question about leaving without applying is up
    bool running = true;
    ui::TabsState tabs;
};

// The tab's settings as a form's fields, each pointing at its value (ui::DrawForm draws them, ui::PressForm changes
// them).
std::vector<ui::Field> MakeFields(Screen &screen)
{
    Settings &settings = screen.settings;
    switch (screen.tab) {
    case Tab::VIDEO:
        return {ui::Field{.kind = ui::FieldKind::CHOICE, .label = "RESOLUTION", .value = &settings.resolution, .choices = {"480P", "720P"}},
                ui::Field{.kind = ui::FieldKind::SWITCH, .label = "WIDESCREEN", .on = &settings.widescreen}};
    case Tab::AUDIO:
        return {ui::Field{.kind = ui::FieldKind::SLIDER, .label = "MUSIC", .value = &settings.music, .maximum = 10, .shownStep = 10, .suffix = "%"},
                ui::Field{.kind = ui::FieldKind::SLIDER, .label = "EFFECTS", .value = &settings.effects, .maximum = 10, .shownStep = 10, .suffix = "%"}};
    case Tab::CONTROLS:
        return {ui::Field{.kind = ui::FieldKind::SWITCH, .label = "VIBRATION", .on = &settings.vibration},
                ui::Field{.kind = ui::FieldKind::SWITCH, .label = "INVERT Y", .on = &settings.invertY}};
    case Tab::PROFILE:
        screen.nameShown = screen.typing ? screen.name : ui::TextBoxState{settings.name, settings.name.size(), 16};
        return {ui::Field{.kind = ui::FieldKind::TEXT, .label = "NAME", .text = &screen.nameShown}};
    }
    return {};
}

// --- Input

// Opens the keyboard on a copy of the player's name.
void StartTyping(Screen &screen)
{
    screen.name.text = screen.settings.name;
    screen.name.caret = screen.name.text.size();
    ui::OpenKeyboard(screen.keyboard, ui::KeyboardLayout::TEXT, screen.name.text.empty());
    screen.typing = true;
}

void PressKeyboard(Screen &screen, Button button)
{
    ui::KeyboardResult result = ui::PressKeyboard(screen.keyboard, screen.name, button);
    if (result == ui::KeyboardResult::NONE)
        return;
    if (result == ui::KeyboardResult::ENTER)
        screen.settings.name = ui::UpperCase(screen.name.text);
    screen.typing = false;
}

void PressButtons(Screen &screen, Button button)
{
    ui::Direction direction = ui::GetDirection(button);
    if (direction == ui::Direction::UP) {
        screen.onButtons = false;
    } else if (direction == ui::Direction::LEFT) {
        screen.button = 0;
    } else if (direction == ui::Direction::RIGHT) {
        screen.button = 1;
    } else if (button == Button::A && screen.button == 0) {
        screen.applied = screen.settings;
        screen.savedNotice = true;
    } else if (button == Button::A) {
        screen.settings = screen.applied;
    }
}

void Press(Screen &screen, Button button)
{
    // While the keyboard or a dialog is up, every button is its own.
    if (screen.typing) {
        PressKeyboard(screen, button);
        return;
    }
    if (screen.savedNotice) {
        if (button == Button::A)
            screen.savedNotice = false;
        return;
    }
    if (screen.leaveQuestion) {
        if (button == Button::A)
            screen.running = false;
        else if (button == Button::B)
            screen.leaveQuestion = false;
        return;
    }
    if (button == Button::LEFT_TRIGGER || button == Button::RIGHT_TRIGGER) {
        int step = button == Button::LEFT_TRIGGER ? TAB_COUNT - 1 : 1;
        screen.tab = static_cast<Tab>((static_cast<int>(screen.tab) + step) % TAB_COUNT);
        screen.form.selected = 0;
        screen.onButtons = false;
        return;
    }
    if (button == Button::BACK) {
        if (screen.settings == screen.applied)
            screen.running = false;
        else
            screen.leaveQuestion = true;
        return;
    }
    if (screen.onButtons) {
        PressButtons(screen, button);
        return;
    }
    std::vector<ui::Field> fields = MakeFields(screen);
    ui::FormPress press = ui::PressForm(fields, screen.form, button);
    if (press.result == ui::FormResult::PAST_END)
        screen.onButtons = true;
    else if (press.result == ui::FormResult::ACTIVATED && screen.tab == Tab::PROFILE)
        StartTyping(screen);
}

// --- Drawing

// The form's rows in the panel, above the buttons.
ui::Rect FindFormArea(const ui::Panel &panel)
{
    return ui::Rect{panel.x + 16, panel.y + 8, panel.width - 16, panel.bottom - BUTTON_HEIGHT - 16 - panel.y};
}

// APPLY and RESET at the bottom of the panel, centred side by side, lit while they have the focus.
void DrawButtons(const Screen &screen, const ui::Panel &panel)
{
    float width = 2 * BUTTON_WIDTH + BUTTON_GAP;
    ui::Rect area{panel.x + (panel.width - width) / 2, panel.bottom - BUTTON_HEIGHT, width, BUTTON_HEIGHT};
    std::vector<ui::Rect> buttons = ui::SplitColumns(area, 2, BUTTON_GAP);
    ui::DrawBoxButton(buttons[0], "APPLY", screen.onButtons && screen.button == 0);
    ui::DrawBoxButton(buttons[1], "RESET", screen.onButtons && screen.button == 1);
}

// The legend: the keyboard's while typing, else what the selected row takes.
// The hints in a list kept between frames: it allocates nothing once grown.
const std::vector<ui::Hint> &FindHints(const Screen &screen)
{
    static std::vector<ui::Hint> hints;
    if (screen.typing) {
        ui::GetKeyboardHints(screen.keyboard, hints);
        hints.push_back({ui::PillGlyph("LT RT"), "CARET"});
        return hints;
    }
    hints.clear();
    hints.push_back({ui::PillGlyph("LT RT"), "TABS"});
    hints.push_back({ui::ArrowGlyph(ui::ButtonShape::UP_DOWN), "MOVE"});
    if (screen.onButtons)
        hints.push_back({ui::GamepadGlyph(Button::A), "SELECT"});
    else if (screen.tab == Tab::PROFILE)
        hints.push_back({ui::GamepadGlyph(Button::A), "TYPE"});
    else
        hints.push_back({ui::ArrowGlyph(ui::ButtonShape::LEFT_RIGHT), "CHANGE"});
    hints.push_back({ui::GamepadGlyph(Button::BACK), "QUIT"});
    return hints;
}

void Draw(Screen &screen)
{
    ui::BeginFrame();
    ui::Panel panel = ui::DrawTabs(TABS_AREA, {"VIDEO", "AUDIO", "CONTROLS", "PROFILE"}, static_cast<int>(screen.tab), screen.tabs);
    ui::Rect formArea = FindFormArea(panel);
    {
        // A new tab's rows slide in from the side of the tab before, inside the panel.
        ui::ClipScope clip(panel.rect);
        ui::OffsetScope slide(ui::GetTabSlide(screen.tabs), 0);
        std::vector<ui::Field> fields = MakeFields(screen);
        ui::DrawForm(formArea, fields, screen.form, ROW_HEIGHT, !screen.onButtons);
    }
    if (screen.typing) {
        float keyboardY = formArea.y + ROW_HEIGHT + 12;
        ui::DrawKeyboard(ui::PlaceKeyboard(screen.keyboard, ui::Rect{panel.x, keyboardY, panel.width, 0}, keyboardY, false), screen.keyboard, false);
    } else {
        DrawButtons(screen, panel);
    }
    if (screen.savedNotice || screen.leaveQuestion) {
        ui::Dialog dialog;
        dialog.kind = screen.savedNotice ? ui::DialogKind::NOTICE : ui::DialogKind::QUESTION;
        dialog.title = screen.savedNotice ? "SETTINGS SAVED" : "EXIT WITHOUT SAVING CHANGES?";
        ui::DrawDialog(ui::GetScreenArea(), dialog);
    } else {
        ui::DrawHints(TABS_AREA.x, HINTS_Y, FindHints(screen));
    }
    ui::EndFrame();
}

}  // namespace

int main()
{
    if (!ui::Open(ui::PlainTheme()))
        return 1;
    // One layout at both screen sizes: 854 x 480 units, squeezed into 640 x 480 at 480p.
    canvas::SetLogicalSize(static_cast<int>(WIDTH), static_cast<int>(HEIGHT));
    Screen screen;
    while (screen.running) {
        gamepad::ButtonEvent event;
        while (gamepad::NextButtonEvent(&event)) {
            if (event.pressed)
                Press(screen, event.button);
        }
        Draw(screen);
    }
    ui::Close();
    return 0;
}
