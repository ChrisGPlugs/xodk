// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The options and their menu (options.hpp). The save is "Options" in the title's saves (E:\UDATA\<title ID>\), one file
// of "key=value" lines, read and written with SDL_LoadFile and SDL_SaveFile.

#include "options.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <span>
#include <string>
#include <vector>

#include "procedural_textures.hpp"

namespace neon_alley {

namespace {

namespace ui = xodk::ui;

// --- The save

constexpr const char *SAVE_NAME = "Options";
constexpr const char *FILE_NAME = "options.txt";

std::string SettingsPath()
{
    std::string folder;
    if (xodk::console::saves::OpenSave(SAVE_NAME, &folder) != xodk::console::saves::SaveResult::SUCCESS)
        return {};
    return folder + FILE_NAME;
}

float ReadLevel(const std::string &value)
{
    return std::clamp(static_cast<float>(std::atof(value.c_str())), 0.0f, 1.0f);
}

void ReadSetting(Settings &settings, const std::string &key, const std::string &value)
{
    bool on = value == "1";
    if (key == "invert_look")
        settings.invertLook = on;
    else if (key == "video")
        settings.video = static_cast<VideoChoice>(std::clamp(std::atoi(value.c_str()), 0, VIDEO_CHOICES - 1));
    else if (key == "color_bits")
        settings.sixteenBitColor = value != "32";
    else if (key == "rain")
        settings.rain = ReadLevel(value);
    else if (key == "music")
        settings.music = ReadLevel(value);
    else if (key == "effects")
        settings.effects = ReadLevel(value);
    else if (key == "mist")
        settings.mist = on;
    else if (key == "fog")
        settings.fog = ReadLevel(value);
    else if (key == "steam")
        settings.steam = on;
    else if (key == "lightning")
        settings.lightning = on;
    else if (key == "shadows")
        settings.shadows = on;
    else if (key == "shadow_strength")
        settings.shadowStrength = ReadLevel(value);
    else if (key == "reflection")
        settings.reflection = on;
    else if (key == "halos")
        settings.halos = on;
    else if (key == "halo_occlusion")
        settings.haloOcclusion = on;
    else if (key == "hud")
        settings.hud = on;
    else if (key == "shadow_map_view")
        settings.shadowMapView = on;
    else if (key == "msaa_gaussian")
        settings.msaaGaussian = on;
    else if (key == "gpu_timing")
        settings.gpuTiming = on;
}

// --- The menu

enum class Item : uint8_t {
    INVERT_LOOK, VIDEO, COLOR_DEPTH, MSAA_FILTER, RENDER_MODE, RAIN, MUSIC, EFFECTS, MIST, FOG, STEAM, LIGHTNING, SHADOWS, SHADOW_STRENGTH, REFLECTION,
    HALOS, HALO_OCCLUSION, HUD, SHADOW_MAP_VIEW, GPU_TIMING, BENCHMARK
};
constexpr int ITEMS = 21;
constexpr const char *ITEM_NAMES[ITEMS] = {"Invert look", "Video mode",  "Colour depth", "MSAA filter",     "Render mode",    "Rain",      "Music",
                                           "Effects",     "Mist",        "Fog",             "Steam",          "Lightning", "Shadows",
                                           "Shadow strength", "Reflections", "Halos",       "Halo occlusion", "HUD",       "Shadow map view",
                                           "GPU timing",  "Run GPU benchmark"};

// Whether an item is on the menu now: the MSAA filter only in the multisampled 480p mode.
bool IsShown(int item, const Settings &settings)
{
    return static_cast<Item>(item) != Item::MSAA_FILTER || settings.video == VideoChoice::STANDARD_480P;
}

// The next item on the menu from selected, step 1 (down) or -1 (up), past those not shown.
int NextShown(int selected, int step, const Settings &settings)
{
    int item = selected;
    for (int tries = 0; tries < ITEMS; tries++) {
        item = (item + step + ITEMS) % ITEMS;
        if (IsShown(item, settings))
            return item;
    }
    return selected;
}

// A slider's level moved by step and kept within 0 to 1; A's steps wrap round from full to empty.
float MoveLevel(float level, float step, bool wrap)
{
    float moved = std::round((level + step) * 20.0f) / 20.0f;
    if (wrap && moved > 1.001f)
        return 0.0f;
    return std::clamp(moved, 0.0f, 1.0f);
}

// --- The lists of choices

// The choices an item's list holds (the video modes the console offers, or every render mode) into choices; returns
// how many.
int ListChoices(const Menu &menu, Item item, int (&choices)[BREAKDOWN_MODE_COUNT + VIDEO_CHOICES])
{
    int count = 0;
    if (item == Item::VIDEO) {
        for (int choice = 0; choice < VIDEO_CHOICES; choice++) {
            if (menu.offered[choice])
                choices[count++] = choice;
        }
        return count;
    }
    for (int mode = 0; mode < BREAKDOWN_MODE_COUNT; mode++)
        choices[count++] = mode;
    return count;
}

int CurrentChoice(Item item, const Settings &settings)
{
    return item == Item::VIDEO ? static_cast<int>(settings.video) : static_cast<int>(settings.renderMode);
}

const char *DescribeChoice(Item item, int choice)
{
    return item == Item::VIDEO ? DescribeVideoChoice(static_cast<VideoChoice>(choice)) : NameBreakdownMode(static_cast<BreakdownMode>(choice));
}

// A button while a list is open: up and down move through its choices, A applies the one pointed at, B (or START or
// BACK) closes the list without a change.
MenuAction PressListButton(Menu &menu, Settings &settings, int button)
{
    auto item = static_cast<Item>(menu.selected);
    int choices[BREAKDOWN_MODE_COUNT + VIDEO_CHOICES];
    int count = ListChoices(menu, item, choices);
    int place = 0;
    for (int index = 0; index < count; index++) {
        if (choices[index] == menu.listChoice)
            place = index;
    }
    if (button == SDL_GAMEPAD_BUTTON_DPAD_UP || button == SDL_GAMEPAD_BUTTON_DPAD_DOWN) {
        int step = button == SDL_GAMEPAD_BUTTON_DPAD_UP ? count - 1 : 1;
        menu.listChoice = choices[(place + step) % count];
        return MenuAction::NONE;
    }
    if (button == SDL_GAMEPAD_BUTTON_EAST || button == SDL_GAMEPAD_BUTTON_START || button == SDL_GAMEPAD_BUTTON_BACK) {
        menu.listOpen = false;
        return MenuAction::NONE;
    }
    if (button != SDL_GAMEPAD_BUTTON_SOUTH)
        return MenuAction::NONE;
    menu.listOpen = false;
    if (menu.listChoice == CurrentChoice(item, settings))
        return MenuAction::NONE;
    if (item == Item::VIDEO) {
        settings.video = static_cast<VideoChoice>(menu.listChoice);
        return MenuAction::VIDEO_CHANGED;
    }
    settings.renderMode = static_cast<BreakdownMode>(menu.listChoice);
    return MenuAction::CHANGED;
}

// Changes the selected item: direction 1 (A or right) or -1 (left).
MenuAction ChangeItem(Menu &menu, Settings &settings, int direction, bool pressedA)
{
    switch (static_cast<Item>(menu.selected)) {
    case Item::INVERT_LOOK:
        settings.invertLook = !settings.invertLook;
        return MenuAction::CHANGED;
    case Item::VIDEO:
    case Item::RENDER_MODE:
        if (pressedA) {
            menu.listOpen = true;
            menu.listChoice = CurrentChoice(static_cast<Item>(menu.selected), settings);
            menu.choices = {};
        }
        return MenuAction::NONE;
    case Item::COLOR_DEPTH:
        settings.sixteenBitColor = !settings.sixteenBitColor;
        return MenuAction::VIDEO_CHANGED;
    case Item::RAIN:
        settings.rain = MoveLevel(settings.rain, 0.1f * static_cast<float>(direction), pressedA);
        return MenuAction::CHANGED;
    case Item::MUSIC:
        settings.music = MoveLevel(settings.music, 0.1f * static_cast<float>(direction), pressedA);
        return MenuAction::CHANGED;
    case Item::EFFECTS:
        settings.effects = MoveLevel(settings.effects, 0.1f * static_cast<float>(direction), pressedA);
        return MenuAction::CHANGED;
    case Item::MIST:
        settings.mist = !settings.mist;
        return MenuAction::CHANGED;
    case Item::FOG:
        settings.fog = MoveLevel(settings.fog, 0.1f * static_cast<float>(direction), pressedA);
        return MenuAction::CHANGED;
    case Item::STEAM:
        settings.steam = !settings.steam;
        return MenuAction::CHANGED;
    case Item::LIGHTNING:
        settings.lightning = !settings.lightning;
        return MenuAction::CHANGED;
    case Item::SHADOWS:
        settings.shadows = !settings.shadows;
        return MenuAction::CHANGED;
    case Item::SHADOW_STRENGTH:
        settings.shadowStrength = MoveLevel(settings.shadowStrength, 0.1f * static_cast<float>(direction), pressedA);
        return MenuAction::CHANGED;
    case Item::REFLECTION:
        settings.reflection = !settings.reflection;
        return MenuAction::CHANGED;
    case Item::HALOS:
        settings.halos = !settings.halos;
        return MenuAction::CHANGED;
    case Item::HALO_OCCLUSION:
        settings.haloOcclusion = !settings.haloOcclusion;
        return MenuAction::CHANGED;
    case Item::HUD:
        settings.hud = !settings.hud;
        return MenuAction::CHANGED;
    case Item::MSAA_FILTER:
        settings.msaaGaussian = !settings.msaaGaussian;
        return MenuAction::CHANGED;
    case Item::SHADOW_MAP_VIEW:
        settings.shadowMapView = !settings.shadowMapView;
        return MenuAction::CHANGED;
    case Item::GPU_TIMING:
        settings.gpuTiming = !settings.gpuTiming;
        return MenuAction::CHANGED;
    case Item::BENCHMARK:
        return pressedA ? MenuAction::BENCHMARK : MenuAction::NONE;
    }
    return MenuAction::NONE;
}

// --- Drawing the menu

// The menu's layout in logical units (ui::GetScreenArea): a panel down the middle of the screen, rows ROW_HEIGHT tall
// with their values in a column VALUE_WIDTH wide at the right, the hints along the panel's bottom, and a list of choices
// under (or over) its item.
constexpr float PANEL_WIDTH = 440;
constexpr float PANEL_MARGIN = 6;
constexpr float PANEL_PADDING = 10;
constexpr float ROW_HEIGHT = 19;
constexpr float NAME_INDENT = 16;
constexpr float VALUE_WIDTH = 150;
constexpr float VALUE_RIGHT_GAP = 8;
constexpr float SLIDER_HEIGHT = 12;
constexpr float HINTS_HEIGHT = 18;
constexpr float HINTS_GAP = 4;
constexpr float CHOICES_PADDING = 8;
constexpr const char *CURRENT_MARK = "  (current)";
// The menu's font: the HUD's Roboto this many units tall.
constexpr float FONT_HEIGHT = 13;

// How an item shows its value.
enum class ValueKind : uint8_t { NONE, SWITCH, LEVEL, SELECTOR, TEXT };

// An item's value: a switch (on), a slider (level), a value between arrows or plain text (text; previous and next
// say which arrows are lit).
struct ItemValue {
    ValueKind kind = ValueKind::NONE;
    bool on = false;
    float level = 0.0f;
    std::string text;
    bool previous = false;
    bool next = false;
};

ItemValue MakeSwitch(bool on)
{
    return ItemValue{.kind = ValueKind::SWITCH, .on = on};
}

ItemValue MakeLevel(float level)
{
    return ItemValue{.kind = ValueKind::LEVEL, .level = level};
}

// A value of two that left, right and A toggle: the first with its next arrow lit, the second with its previous.
ItemValue MakeToggle(bool second, const char *first, const char *other)
{
    return ItemValue{.kind = ValueKind::SELECTOR, .text = second ? other : first, .previous = second, .next = !second};
}

ItemValue DescribeValue(Item item, const Settings &settings)
{
    switch (item) {
    case Item::INVERT_LOOK:
        return MakeSwitch(settings.invertLook);
    case Item::VIDEO:
        return ItemValue{.kind = ValueKind::TEXT, .text = DescribeVideoChoice(settings.video)};
    case Item::COLOR_DEPTH:
        return MakeToggle(!settings.sixteenBitColor, "16-bit", "32-bit");
    case Item::RENDER_MODE:
        return ItemValue{.kind = ValueKind::TEXT, .text = NameBreakdownMode(settings.renderMode)};
    case Item::RAIN:
        return MakeLevel(settings.rain);
    case Item::MUSIC:
        return MakeLevel(settings.music);
    case Item::EFFECTS:
        return MakeLevel(settings.effects);
    case Item::MIST:
        return MakeSwitch(settings.mist);
    case Item::FOG:
        return MakeLevel(settings.fog);
    case Item::STEAM:
        return MakeSwitch(settings.steam);
    case Item::LIGHTNING:
        return MakeSwitch(settings.lightning);
    case Item::SHADOWS:
        return MakeSwitch(settings.shadows);
    case Item::SHADOW_STRENGTH:
        return MakeLevel(settings.shadowStrength);
    case Item::REFLECTION:
        return MakeSwitch(settings.reflection);
    case Item::HALOS:
        return MakeSwitch(settings.halos);
    case Item::HALO_OCCLUSION:
        return MakeSwitch(settings.haloOcclusion);
    case Item::HUD:
        return MakeSwitch(settings.hud);
    case Item::MSAA_FILTER:
        return MakeToggle(settings.msaaGaussian, "Box (sharp)", "Gaussian (soft)");
    case Item::SHADOW_MAP_VIEW:
        return MakeSwitch(settings.shadowMapView);
    case Item::GPU_TIMING:
        return MakeSwitch(settings.gpuTiming);
    case Item::BENCHMARK:
        return {};
    }
    return {};
}

// The top of something height tall centred in row.
float CentreIn(const ui::Rect &row, float height)
{
    return row.y + (row.h - height) / 2;
}

// An item's value in the column at row's right.
void DrawValue(const ItemValue &value, const ui::Rect &row, bool selected)
{
    const ui::Theme &theme = ui::GetTheme();
    float x = row.x + row.w - VALUE_WIDTH;
    switch (value.kind) {
    case ValueKind::NONE:
        break;
    case ValueKind::SWITCH:
        ui::DrawSwitch(x, CentreIn(row, ui::GetSwitchHeight()), value.on, selected);
        break;
    case ValueKind::LEVEL:
        ui::DrawSlider(ui::Rect{x, CentreIn(row, SLIDER_HEIGHT), VALUE_WIDTH - VALUE_RIGHT_GAP, SLIDER_HEIGHT}, value.level, selected);
        break;
    case ValueKind::SELECTOR:
        ui::DrawSelector(x, CentreIn(row, ui::GetSelectorHeight()), value.text, value.previous, value.next);
        break;
    case ValueKind::TEXT:
        ui::DrawText(x, CentreIn(row, ui::GetTextHeight()), value.text, selected ? theme.accentPale : theme.text);
        break;
    }
}

// The open list of choices under its item (over it near the screen's bottom), right-aligned with the item's row: each
// choice, the one pointed at under the selection bar, the current one marked.
void DrawChoices(Menu &menu, const Settings &settings, const ui::Rect &row)
{
    const ui::Theme &theme = ui::GetTheme();
    auto item = static_cast<Item>(menu.selected);
    int choices[BREAKDOWN_MODE_COUNT + VIDEO_CHOICES];
    int count = ListChoices(menu, item, choices);
    int pointed = 0;
    float textWidth = 0.0f;
    for (int index = 0; index < count; index++) {
        if (choices[index] == menu.listChoice)
            pointed = index;
        textWidth = std::max(textWidth, ui::MeasureText(DescribeChoice(item, choices[index])));
    }
    float width = NAME_INDENT + textWidth + ui::MeasureText(CURRENT_MARK) + 2.0f * CHOICES_PADDING + VALUE_RIGHT_GAP;
    float height = ROW_HEIGHT * static_cast<float>(count) + 2.0f * CHOICES_PADDING;
    float top = row.y + row.h;
    if (top + height > ui::GetScreenArea().h - PANEL_MARGIN)
        top = row.y - height;
    ui::Panel panel = ui::DrawPanel(ui::Rect{row.x + row.w - width, top, width, height}, CHOICES_PADDING);
    ui::Rect area{panel.x, panel.y, panel.width, ROW_HEIGHT * static_cast<float>(count)};
    ui::ListView list = ui::BeginList(area, count, ROW_HEIGHT, pointed, menu.choices);
    for (int index = 0; index < count; index++) {
        if (!ui::IsRowVisible(list, index))
            continue;
        ui::Rect choice = ui::ListRow(list, index);
        float y = CentreIn(choice, ui::GetTextHeight());
        std::string name = DescribeChoice(item, choices[index]);
        ui::DrawText(choice.x + NAME_INDENT, y, name, index == pointed ? theme.accentPale : theme.text);
        if (choices[index] == CurrentChoice(item, settings))
            ui::DrawText(choice.x + NAME_INDENT + ui::MeasureText(name), y, CURRENT_MARK, theme.accentLight);
    }
    ui::EndList(list);
}

// The widgets' theme in the HUD's colours (main.cpp's telemetry and the old menu's): magenta for the accent, the
// selected option's amber for selected text, dark glass and grey plates.
ui::Theme MakeNeonTheme(std::optional<ui::Font> font)
{
    ui::Theme theme = ui::PlainTheme();
    theme.accent = ui::MakeColour(0xFF4DBF);
    theme.accentLight = ui::MakeColour(0xFF8AD6);
    theme.accentPale = ui::MakeColour(0xFFD940);
    theme.accentDark = ui::MakeColour(0x4D1A59);
    theme.accentDeep = ui::MakeColour(0x1F0A24);
    theme.textOnAccent = ui::MakeColour(0x1F0A24);
    theme.text = ui::MakeColour(0xD9E0F2);
    theme.dimText = ui::MakeColour(0x999EB3);
    theme.panelTop = ui::MakeColour(0x05050D, 0.9f);
    theme.panelBottom = ui::MakeColour(0x05050D, 0.95f);
    theme.plateTop = ui::MakeColour(0x40404D);
    theme.plateBottom = ui::MakeColour(0x2A2A33);
    theme.track = ui::MakeColour(0x2A2A33);
    theme.headingPlate = ui::MakeColour(0x0D0614);
    theme.font = font ? *font : ui::Font::MODERN_DOS_8X16;
    return theme;
}

}  // namespace

const char *DescribeVideoChoice(VideoChoice choice)
{
    switch (choice) {
    case VideoChoice::STANDARD_480P:
        return "480p + 4x MSAA";
    case VideoChoice::HIGH_720P:
        return "720p";
    case VideoChoice::HIGH_1080I:
        return "1080i";
    }
    return "?";
}

bool LoadSettings(Settings &settings)
{
    std::string path = SettingsPath();
    size_t size = 0;
    void *data = path.empty() ? nullptr : SDL_LoadFile(path.c_str(), &size);
    if (data == nullptr)
        return false;
    std::string text(static_cast<const char *>(data), size);
    SDL_free(data);
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        std::string line = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
        size_t equals = line.find('=');
        if (equals != std::string::npos)
            ReadSetting(settings, line.substr(0, equals), line.substr(equals + 1));
        if (end == std::string::npos)
            break;
        start = end + 1;
    }
    return true;
}

bool SaveSettings(const Settings &settings)
{
    std::string path = SettingsPath();
    char text[512];
    int length = std::snprintf(text, sizeof(text),
                               "invert_look=%d\nvideo=%d\ncolor_bits=%d\nrain=%.2f\nmusic=%.2f\neffects=%.2f\nmist=%d\nfog=%.2f\nsteam=%d\nlightning=%d\n"
                               "shadows=%d\nshadow_strength=%.2f\nreflection=%d\nhalos=%d\nhalo_occlusion=%d\nhud=%d\nshadow_map_view=%d\n"
                               "msaa_gaussian=%d\ngpu_timing=%d\n",
                               settings.invertLook ? 1 : 0, static_cast<int>(settings.video), settings.sixteenBitColor ? 16 : 32,
                               static_cast<double>(settings.rain), static_cast<double>(settings.music), static_cast<double>(settings.effects),
                               settings.mist ? 1 : 0, static_cast<double>(settings.fog), settings.steam ? 1 : 0, settings.lightning ? 1 : 0,
                               settings.shadows ? 1 : 0, static_cast<double>(settings.shadowStrength), settings.reflection ? 1 : 0, settings.halos ? 1 : 0,
                               settings.haloOcclusion ? 1 : 0, settings.hud ? 1 : 0,
                               settings.shadowMapView ? 1 : 0, settings.msaaGaussian ? 1 : 0, settings.gpuTiming ? 1 : 0);
    if (path.empty() || length <= 0 || !SDL_SaveFile(path.c_str(), text, static_cast<size_t>(length))) {
        std::printf("neon_alley: the options could not be saved: %s\n", SDL_GetError());
        return false;
    }
    return true;
}

MenuAction PressMenuButton(Menu &menu, Settings &settings, int button)
{
    if (menu.listOpen)
        return PressListButton(menu, settings, button);
    switch (button) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP:
        menu.selected = NextShown(menu.selected, -1, settings);
        return MenuAction::NONE;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
        menu.selected = NextShown(menu.selected, 1, settings);
        return MenuAction::NONE;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
        return ChangeItem(menu, settings, -1, false);
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
        return ChangeItem(menu, settings, 1, false);
    case SDL_GAMEPAD_BUTTON_SOUTH:
        return ChangeItem(menu, settings, 1, true);
    case SDL_GAMEPAD_BUTTON_EAST:
    case SDL_GAMEPAD_BUTTON_START:
    case SDL_GAMEPAD_BUTTON_BACK:
        menu.open = false;
        return MenuAction::CLOSED;
    default:
        return MenuAction::NONE;
    }
}

bool OpenMenuWidgets()
{
    if (!ui::OpenOverlay(MakeNeonTheme(std::nullopt)))
        return false;
    std::span<const unsigned char> font = GetEmbeddedFont();
    std::optional<ui::Font> roboto = xodk::graphics::canvas::LoadFont(font.data(), font.size(), FONT_HEIGHT);
    if (!roboto)
        std::printf("neon_alley: the menu's font did not load: the built-in one instead\n");
    ui::SetTheme(MakeNeonTheme(roboto));
    return true;
}

void DrawMenu(Menu &menu, const Settings &settings)
{
    const ui::Theme &theme = ui::GetTheme();
    ui::Rect screen = ui::GetScreenArea();
    std::array<int, ITEMS> shown{};
    int count = 0;
    int selectedRow = 0;
    for (int item = 0; item < ITEMS; item++) {
        if (!IsShown(item, settings))
            continue;
        if (item == menu.selected)
            selectedRow = count;
        shown[static_cast<size_t>(count++)] = item;
    }
    float width = std::min(PANEL_WIDTH, screen.w - 2.0f * PANEL_MARGIN);
    ui::Panel panel = ui::DrawPanel(ui::Rect{(screen.w - width) / 2, PANEL_MARGIN, width, screen.h - 2.0f * PANEL_MARGIN}, PANEL_PADDING);
    ui::DrawPanelHeading(panel, "Options");
    float hintsY = panel.bottom - HINTS_HEIGHT;
    ui::Rect area{panel.x, panel.y, panel.width, hintsY - HINTS_GAP - panel.y};
    ui::ListView list = ui::BeginList(area, count, ROW_HEIGHT, selectedRow, menu.rows);
    ui::Rect selectedRect = area;
    for (int row = 0; row < count; row++) {
        if (!ui::IsRowVisible(list, row))
            continue;
        int item = shown[static_cast<size_t>(row)];
        ui::Rect rect = ui::ListRow(list, row);
        bool selected = row == selectedRow;
        if (selected)
            selectedRect = rect;
        ui::DrawText(rect.x + NAME_INDENT, CentreIn(rect, ui::GetTextHeight()), ITEM_NAMES[item], selected ? theme.accentPale : theme.text);
        DrawValue(DescribeValue(static_cast<Item>(item), settings), rect, selected);
    }
    ui::EndList(list);
    using xodk::input::gamepad::Button;
    std::vector<ui::Hint> hints;
    if (menu.listOpen) {
        hints = {{ui::ArrowGlyph(ui::ButtonShape::UP_DOWN), "choose"},
                 {ui::GamepadGlyph(Button::A), "apply"},
                 {ui::GamepadGlyph(Button::B), "cancel"}};
    } else {
        hints = {{ui::ArrowGlyph(ui::ButtonShape::UP_DOWN), "choose"},
                 {ui::GamepadGlyph(Button::A), "change"},
                 {ui::GamepadGlyph(Button::B), "close"},
                 {ui::GamepadGlyph(Button::START), "close"}};
    }
    ui::DrawHints(panel.x + (panel.width - ui::MeasureHints(hints)) / 2, hintsY, hints);
    if (menu.listOpen)
        DrawChoices(menu, settings, selectedRect);
}

}  // namespace neon_alley
