// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The options and their menu (options.hpp). The save is "Options" in the title's saves (E:\UDATA\<title ID>\), one file
// of "key=value" lines, read and written with SDL_LoadFile and SDL_SaveFile.

#include "options.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace neon_alley {

namespace {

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

// The open list beside its item: each choice, the one pointed at highlighted, the current one marked.
void DrawList(const Menu &menu, const Settings &settings, const Hud &hud, float right, float y, float line, float scale)
{
    auto item = static_cast<Item>(menu.selected);
    int choices[BREAKDOWN_MODE_COUNT + VIDEO_CHOICES];
    int count = ListChoices(menu, item, choices);
    float padding = line * 0.5f;
    float width = 0.0f;
    for (int index = 0; index < count; index++)
        width = std::max(width, MeasureText(hud, DescribeChoice(item, choices[index]), scale) + MeasureText(hud, "  (current)", 0.75f * scale));
    width += 2.0f * padding;
    float height = line * static_cast<float>(count) + padding;
    float left = right - width;
    float top = y + line;
    DrawPanel(left, top, width, height, Vector3{0.05f, 0.03f, 0.1f}, 0.95f);
    DrawPanel(left, top, width, 2.0f, Vector3{0.2f, 0.85f, 1.0f}, 1.0f);
    for (int index = 0; index < count; index++) {
        float rowY = top + padding * 0.5f + line * static_cast<float>(index);
        bool pointed = choices[index] == menu.listChoice;
        if (pointed)
            DrawPanel(left + 2.0f, rowY - line * 0.05f, width - 4.0f, line * 0.95f, Vector3{0.15f, 0.45f, 0.6f}, 0.8f);
        Vector3 color = pointed ? Vector3{1.0f, 1.0f, 1.0f} : Vector3{0.75f, 0.8f, 0.9f};
        float textWidth = DrawText(hud, left + padding, rowY, DescribeChoice(item, choices[index]), color, scale);
        if (choices[index] == CurrentChoice(item, settings))
            DrawText(hud, left + padding + textWidth, rowY + line * 0.12f, "  (current)", Vector3{0.5f, 0.9f, 0.6f}, 0.75f * scale);
    }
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

// The value shown beside an item; level is drawn as a bar instead when it is 0 or more.
std::string ItemValue(Item item, const Settings &settings, float &level)
{
    level = -1.0f;
    switch (item) {
    case Item::INVERT_LOOK:
        return settings.invertLook ? "On" : "Off";
    case Item::VIDEO:
        return DescribeVideoChoice(settings.video);
    case Item::COLOR_DEPTH:
        return settings.sixteenBitColor ? "16-bit" : "32-bit";
    case Item::RENDER_MODE:
        return NameBreakdownMode(settings.renderMode);
    case Item::RAIN:
        level = settings.rain;
        return {};
    case Item::MUSIC:
        level = settings.music;
        return {};
    case Item::EFFECTS:
        level = settings.effects;
        return {};
    case Item::MIST:
        return settings.mist ? "On" : "Off";
    case Item::FOG:
        level = settings.fog;
        return {};
    case Item::STEAM:
        return settings.steam ? "On" : "Off";
    case Item::LIGHTNING:
        return settings.lightning ? "On" : "Off";
    case Item::SHADOWS:
        return settings.shadows ? "On" : "Off";
    case Item::SHADOW_STRENGTH:
        level = settings.shadowStrength;
        return {};
    case Item::REFLECTION:
        return settings.reflection ? "On" : "Off";
    case Item::HALOS:
        return settings.halos ? "On" : "Off";
    case Item::HALO_OCCLUSION:
        return settings.haloOcclusion ? "On" : "Off";
    case Item::HUD:
        return settings.hud ? "On" : "Off";
    case Item::MSAA_FILTER:
        return settings.msaaGaussian ? "Gaussian (soft)" : "Box (sharp)";
    case Item::SHADOW_MAP_VIEW:
        return settings.shadowMapView ? "On" : "Off";
    case Item::GPU_TIMING:
        return settings.gpuTiming ? "On" : "Off";
    case Item::BENCHMARK:
        return {};
    }
    return {};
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

void DrawMenu(const Menu &menu, const Settings &settings, const Hud &hud)
{
    int shown = 0;
    for (int index = 0; index < ITEMS; index++)
        shown += IsShown(index, settings) ? 1 : 0;
    // Rows 1.1 lines apart, the heading and the help line 3 rows between them; all of it scaled down to fit in 94 % of
    // the screen's height when it would not.
    constexpr float SPACING = 1.1f;
    constexpr float FRAME_ROWS = 3.0f;
    float natural = static_cast<float>(hud.lineHeight) * SPACING * (static_cast<float>(shown) + FRAME_ROWS);
    float scale = std::min(1.0f, static_cast<float>(hud.screenHeight) * 0.94f / natural);
    float line = static_cast<float>(hud.lineHeight) * SPACING * scale;
    float width = static_cast<float>(hud.screenHeight) * 0.85f;
    float height = line * (static_cast<float>(shown) + FRAME_ROWS);
    float left = (static_cast<float>(hud.screenWidth) - width) * 0.5f;
    float top = (static_cast<float>(hud.screenHeight) - height) * 0.5f;
    float padding = line * 0.6f;
    constexpr Vector3 PANEL{0.02f, 0.02f, 0.05f};
    constexpr Vector3 TITLE{1.0f, 0.3f, 0.75f};
    constexpr Vector3 TEXT{0.85f, 0.88f, 0.95f};
    constexpr Vector3 CHOSEN{1.0f, 0.85f, 0.25f};
    DrawPanel(left, top, width, height, PANEL, 0.82f);
    DrawPanel(left, top, width, 3.0f, TITLE, 1.0f);
    DrawText(hud, left + padding, top + padding * 0.5f, "Options", TITLE, 1.15f * scale);
    int row = 0;
    float selectedY = top;
    for (int index = 0; index < ITEMS; index++) {
        if (!IsShown(index, settings))
            continue;
        float y = top + line * (static_cast<float>(row++) + 1.45f);
        bool selected = index == menu.selected;
        if (selected)
            selectedY = y;
        if (selected)
            DrawPanel(left + padding * 0.5f, y - line * 0.1f, width - padding, line, Vector3{0.3f, 0.1f, 0.35f}, 0.7f);
        Vector3 color = selected ? CHOSEN : TEXT;
        DrawText(hud, left + padding, y, ITEM_NAMES[index], color, scale);
        float level = -1.0f;
        std::string value = ItemValue(static_cast<Item>(index), settings, level);
        float valueRight = left + width - padding;
        if (level >= 0.0f) {
            float barWidth = width * 0.3f;
            float barHeight = line * 0.35f;
            float barTop = y + (line - barHeight) * 0.4f;
            DrawPanel(valueRight - barWidth, barTop, barWidth, barHeight, Vector3{0.25f, 0.25f, 0.3f}, 1.0f);
            DrawPanel(valueRight - barWidth, barTop, barWidth * level, barHeight, color, 1.0f);
        } else if (!value.empty()) {
            DrawText(hud, valueRight - MeasureText(hud, value.c_str(), scale), y, value.c_str(), color, scale);
        }
    }
    if (menu.listOpen)
        DrawList(menu, settings, hud, left + width - padding, selectedY, line, scale);
    const char *help = menu.listOpen ? "D-pad: choose   A: apply   B: cancel" : "D-pad: choose   A: change   B or START: close";
    float helpScale = 0.75f * scale;
    DrawText(hud, left + (width - MeasureText(hud, help, helpScale)) * 0.5f, top + height - line * 1.05f, help, Vector3{0.6f, 0.62f, 0.7f},
             helpScale);
}

}  // namespace neon_alley
