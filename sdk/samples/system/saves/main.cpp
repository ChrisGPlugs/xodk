// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Saves: a player profile kept in saves the dashboard knows (xodk::console::saves). Each save is a folder in
// E:\UDATA\<title ID>\ with a SaveMeta.xbx that names it, so the dashboard's memory screen lists it under the title's
// name and can delete it. The profile (a player name, a level and a score) is written into the save's folder as a
// small text file with C stdio, and read back the same way. The screen is XODK UI's widgets (ui::Open), read with
// gamepad button events: no SDL.
//
// D-pad up and down choose a save, left and right change the score, WHITE and BLACK the level, START the player name.
// X makes a new save of the profile, Y writes it over the chosen save, A loads the chosen save, B deletes it (after
// asking). BACK ends the title.

#include <algorithm>
#include <cstdio>
#include <xodk.hpp>
#include <string>
#include <vector>

using namespace xodk::console;

namespace {

namespace gamepad = xodk::input::gamepad;
namespace ui = xodk::ui;
using gamepad::Button;

constexpr const char *PROFILE_FILE = "profile.txt";
constexpr const char *PLAYER_NAMES[] = {"Ada", "Brook", "Cass", "Dex", "Echo"};
// The layout in logical units (ui::GetScreenArea, 854 or 640 wide, 480 tall): the profile panel at the left, the saves
// at the right, the buttons along the bottom.
constexpr float MARGIN = 24;
constexpr float PANEL_TOP = 66;
constexpr float PANEL_HEIGHT = 270;
constexpr float PROFILE_WIDTH = 250;
constexpr float PANEL_GAP = 12;
constexpr float LINE_HEIGHT = 22;
constexpr float ROW_HEIGHT = 22;
// How long a status shows, and a failure at the start.
constexpr float STATUS_SECONDS = 3;
constexpr float START_FAILURE_SECONDS = 10;

// --- The profile

struct Profile {
    std::string player = PLAYER_NAMES[0];
    int level = 1;
    int score = 0;
};

// Writes the profile into the save's folder, one "key=value" line each.
bool WriteProfile(const std::string &folder, const Profile &profile)
{
    std::FILE *file = std::fopen((folder + PROFILE_FILE).c_str(), "w");
    if (file == nullptr)
        return false;
    bool written = std::fprintf(file, "player=%s\nlevel=%d\nscore=%d\n", profile.player.c_str(), profile.level, profile.score) > 0;
    return std::fclose(file) == 0 && written;
}

bool ReadProfile(const std::string &folder, Profile *profile)
{
    std::FILE *file = std::fopen((folder + PROFILE_FILE).c_str(), "r");
    if (file == nullptr)
        return false;
    Profile read;
    char line[128];
    while (std::fgets(line, sizeof(line), file) != nullptr) {
        char player[64];
        if (std::sscanf(line, "player=%63[^\n]", player) == 1)
            read.player = player;
        std::sscanf(line, "level=%d", &read.level);
        std::sscanf(line, "score=%d", &read.score);
    }
    std::fclose(file);
    *profile = read;
    return true;
}

// --- The saves

// "Save 1", "Save 2", ...: the first name no save has.
std::string NewSaveName(const std::vector<saves::Save> &list)
{
    for (int number = 1;; number++) {
        std::string name = "Save " + std::to_string(number);
        bool taken = std::any_of(list.begin(), list.end(), [&name](const saves::Save &save) {
            return save.name == name;
        });
        if (!taken)
            return name;
    }
}


// --- The screen

// What the title shows and works on.
struct State {
    Profile profile;
    std::vector<saves::Save> list;
    int selected = 0;
    ui::ListState listState;
    ui::Toast status;
    std::string titleFolder;
    bool running = true;
};

void Refresh(State &state)
{
    saves::SaveResult listed = saves::ListSaves(&state.list);
    if (listed != saves::SaveResult::SUCCESS)
        ui::ShowToast(state.status, std::string("Listing failed: ") + saves::DescribeSaveResult(listed), STATUS_SECONDS);
    state.selected = std::clamp(state.selected, 0, std::max(0, static_cast<int>(state.list.size()) - 1));
}

// The profile: the player, the level and the score (between the arrows left and right change it).
void DrawProfile(const State &state, ui::Panel panel)
{
    const ui::Theme &theme = ui::GetTheme();
    ui::DrawPanelSection(panel, "Profile");
    ui::DrawText(panel.x + 8, panel.y, "Player: " + state.profile.player, theme.text);
    ui::DrawText(panel.x + 8, panel.y + LINE_HEIGHT, "Level: " + std::to_string(state.profile.level), theme.text);
    float scoreY = panel.y + 2 * LINE_HEIGHT;
    std::string label = "Score: ";
    ui::DrawText(panel.x + 8, scoreY, label, theme.text);
    // The selector, centred on the line.
    float selectorTop = scoreY - (ui::GetSelectorHeight() - ui::GetTextHeight()) / 2;
    ui::DrawSelector(panel.x + 8 + ui::MeasureText(label), selectorTop, std::to_string(state.profile.score), state.profile.score > 0, true);
}

// The saves as a list, the chosen one under the selection bar.
void DrawSaves(State &state, ui::Panel panel)
{
    const ui::Theme &theme = ui::GetTheme();
    ui::DrawPanelSection(panel, "Saves (" + std::to_string(state.list.size()) + ")");
    if (state.list.empty()) {
        ui::DrawText(panel.x + 8, panel.y, "None yet: X makes one", theme.dimText);
        return;
    }
    int count = static_cast<int>(state.list.size());
    ui::ListView view = ui::BeginList(ui::Rect{panel.x, panel.y, panel.width, panel.bottom - panel.y}, count, ROW_HEIGHT, state.selected,
                                      state.listState);
    for (int index = 0; index < count; index++) {
        if (!ui::IsRowVisible(view, index))
            continue;
        ui::Rect row = ui::ListRow(view, index);
        ui::DrawTextAsWritten(row.x + 16, row.y + (ROW_HEIGHT - ui::GetTextHeight()) / 2, state.list[static_cast<size_t>(index)].name,
                              index == state.selected ? theme.accentPale : theme.text);
    }
    ui::EndList(view);
}

void DrawScreen(State &state)
{
    const ui::Theme &theme = ui::GetTheme();
    ui::Rect screen = ui::GetScreenArea();
    float textWidth = screen.w - 2 * MARGIN;
    ui::DrawText(MARGIN, 18, "XODK saves", theme.accentPale, 2);
    ui::DrawTextAsWritten(MARGIN, 44, ui::ShortenToWidth("Title folder: " + state.titleFolder, textWidth), theme.dimText);

    DrawProfile(state, ui::DrawPanel(ui::Rect{MARGIN, PANEL_TOP, PROFILE_WIDTH, PANEL_HEIGHT}));
    float savesLeft = MARGIN + PROFILE_WIDTH + PANEL_GAP;
    DrawSaves(state, ui::DrawPanel(ui::Rect{savesLeft, PANEL_TOP, screen.w - MARGIN - savesLeft, PANEL_HEIGHT}));
    if (!state.list.empty()) {
        std::string folder = "Folder: " + state.list[static_cast<size_t>(state.selected)].path;
        ui::DrawTextAsWritten(MARGIN, PANEL_TOP + PANEL_HEIGHT + 10, ui::ShortenToWidth(folder, textWidth), theme.dimText);
    }
    ui::DrawToast(state.status, screen.w / 2, PANEL_TOP + PANEL_HEIGHT + 30);

    ui::DrawHints(MARGIN, screen.h - 58,
                  {{ui::ArrowGlyph(ui::ButtonShape::LEFT_RIGHT), "SCORE"},
                   {ui::GamepadGlyph(Button::WHITE), ""},
                   {ui::GamepadGlyph(Button::BLACK), "LEVEL"},
                   {ui::GamepadGlyph(Button::START), "PLAYER"}});
    ui::DrawHints(MARGIN, screen.h - 32,
                  {{ui::GamepadGlyph(Button::X), "NEW SAVE"},
                   {ui::GamepadGlyph(Button::Y), "OVERWRITE"},
                   {ui::GamepadGlyph(Button::A), "LOAD"},
                   {ui::GamepadGlyph(Button::B), "DELETE"},
                   {ui::GamepadGlyph(Button::BACK), "END"}});
}

void Draw(State &state)
{
    ui::BeginFrame();
    DrawScreen(state);
    ui::EndFrame();
}

// Asks before deleting, over the screen; true when the player chose Delete.
bool ConfirmDelete(State &state, const std::string &name)
{
    ui::Dialog question;
    question.kind = ui::DialogKind::WARNING;
    question.title = "Delete \"" + name + "\"?";
    question.confirm = "Delete";
    question.cancel = "Keep";
    return ui::Ask(question, [&state]() {
        DrawScreen(state);
    });
}

// --- The pad

const saves::Save *Selected(const State &state)
{
    if (state.list.empty())
        return nullptr;
    return &state.list[static_cast<size_t>(state.selected)];
}

void NewSave(State &state)
{
    std::string name = NewSaveName(state.list);
    std::string folder;
    saves::SaveResult opened = saves::OpenSave(name, &folder);
    if (opened != saves::SaveResult::SUCCESS)
        ui::ShowToast(state.status, name + ": " + saves::DescribeSaveResult(opened), STATUS_SECONDS);
    else if (!WriteProfile(folder, state.profile))
        ui::ShowToast(state.status, name + ": the profile could not be written", STATUS_SECONDS);
    else
        ui::ShowToast(state.status, "Saved as \"" + name + "\"", STATUS_SECONDS);
    Refresh(state);
}

void OverwriteSave(State &state)
{
    const saves::Save *save = Selected(state);
    if (save == nullptr)
        ui::ShowToast(state.status, "No save chosen", STATUS_SECONDS);
    else if (!WriteProfile(save->path, state.profile))
        ui::ShowToast(state.status, save->name + ": the profile could not be written", STATUS_SECONDS);
    else
        ui::ShowToast(state.status, "Saved over \"" + save->name + "\"", STATUS_SECONDS);
}

void LoadSave(State &state)
{
    const saves::Save *save = Selected(state);
    if (save == nullptr)
        ui::ShowToast(state.status, "No save chosen", STATUS_SECONDS);
    else if (!ReadProfile(save->path, &state.profile))
        ui::ShowToast(state.status, save->name + " has no profile", STATUS_SECONDS);
    else
        ui::ShowToast(state.status, "Loaded \"" + save->name + "\"", STATUS_SECONDS);
}

void RemoveSave(State &state)
{
    const saves::Save *save = Selected(state);
    if (save == nullptr || !ConfirmDelete(state, save->name))
        return;
    std::string name = save->name;
    saves::SaveResult deleted = saves::DeleteSave(name);
    ui::ShowToast(state.status, deleted == saves::SaveResult::SUCCESS ? "Deleted \"" + name + "\"" : name + ": " + saves::DescribeSaveResult(deleted),
                  STATUS_SECONDS);
    Refresh(state);
}

void NextPlayer(State &state)
{
    auto *current = std::find(std::begin(PLAYER_NAMES), std::end(PLAYER_NAMES), state.profile.player);
    size_t next = current == std::end(PLAYER_NAMES) ? 0 : (static_cast<size_t>(current - std::begin(PLAYER_NAMES)) + 1) % std::size(PLAYER_NAMES);
    state.profile.player = PLAYER_NAMES[next];
}

// Handles one press: the D-pad or the left stick moves, the buttons act.
void OnButton(State &state, Button button)
{
    int saveCount = static_cast<int>(state.list.size());
    switch (ui::GetDirection(button)) {
    case ui::Direction::UP:
        state.selected = std::max(0, state.selected - 1);
        return;
    case ui::Direction::DOWN:
        state.selected = std::min(std::max(0, saveCount - 1), state.selected + 1);
        return;
    case ui::Direction::LEFT:
        state.profile.score = std::max(0, state.profile.score - 100);
        return;
    case ui::Direction::RIGHT:
        state.profile.score += 100;
        return;
    case ui::Direction::NONE:
        break;
    }
    switch (button) {
    case Button::WHITE:
        state.profile.level = std::max(1, state.profile.level - 1);
        break;
    case Button::BLACK:
        state.profile.level++;
        break;
    case Button::START:
        NextPlayer(state);
        break;
    case Button::X:
        NewSave(state);
        break;
    case Button::Y:
        OverwriteSave(state);
        break;
    case Button::A:
        LoadSave(state);
        break;
    case Button::B:
        RemoveSave(state);
        break;
    case Button::BACK:
        state.running = false;
        break;
    default:
        break;
    }
}

}  // namespace

int main()
{
    // The widgets on their own: the screen, the theme and the controllers (the debug output says why when it fails).
    if (!ui::Open())
        return 1;
    State state;
    saves::SaveResult prepared = saves::PrepareTitleFolder(&state.titleFolder);
    if (prepared == saves::SaveResult::SUCCESS)
        ui::ShowToast(state.status, "Ready", STATUS_SECONDS);
    else
        ui::ShowToast(state.status, std::string("No title folder: ") + saves::DescribeSaveResult(prepared), START_FAILURE_SECONDS);
    Refresh(state);
    while (state.running) {
        gamepad::ButtonEvent event;
        while (state.running && gamepad::NextButtonEvent(&event)) {
            if (event.pressed)
                OnButton(state, event.button);
        }
        Draw(state);
    }
    ui::Close();
    return 0;
}
