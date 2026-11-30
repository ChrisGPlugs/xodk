// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Saves: a player profile kept in saves the dashboard knows (xodk::console::saves). Each save is a folder in
// E:\UDATA\<title ID>\ with a SaveMeta.xbx that names it, so the dashboard's memory screen lists it under the title's
// name and can delete it. The profile (a player name, a level and a score) is written into the save's folder as a
// small text file with C stdio, and read back the same way.
//
// D-pad up and down choose a save, left and right change the score, WHITE and BLACK the level, START the player name.
// X makes a new save of the profile, Y writes it over the chosen save, A loads the chosen save, B deletes it (after
// asking). BACK ends the title.

#include <SDL3/SDL.h>
#include <SDL3/SDL_ttf.h>
#include <algorithm>
#include <cstdio>
#include <xodk.hpp>
#include <string>
#include <vector>

using namespace xodk::console;

namespace {

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;
constexpr const char *PROFILE_FILE = "profile.txt";
constexpr const char *PLAYER_NAMES[] = {"Ada", "Brook", "Cass", "Dex", "Echo"};

// The font, built into the XBE (Roboto, OFL-1.1, THIRD_PARTY.md).
constexpr unsigned char FONT[] = {
#embed "assets/Roboto-Regular.ttf"
};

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

// Asks before deleting; true when the player chose Delete.
bool ConfirmDelete(const std::string &name)
{
    const SDL_MessageBoxButtonData buttons[] = {
        {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Keep"},
        {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Delete"},
    };
    std::string question = "Delete \"" + name + "\"?";
    SDL_MessageBoxData box{SDL_MESSAGEBOX_WARNING, nullptr, "Saves", question.c_str(), 2, buttons, nullptr};
    int chosen = 0;
    bool answered = SDL_ShowMessageBox(&box, &chosen);
    return answered && chosen == 1;
}

// --- The screen

// What the title shows and works on.
struct State {
    Profile profile;
    std::vector<saves::Save> list;
    int selected = 0;
    std::string status;
    std::string titleFolder;
};

void Refresh(State &state)
{
    saves::SaveResult listed = saves::ListSaves(&state.list);
    if (listed != saves::SaveResult::SUCCESS)
        state.status = std::string("Listing failed: ") + saves::DescribeSaveResult(listed);
    state.selected = std::clamp(state.selected, 0, std::max(0, static_cast<int>(state.list.size()) - 1));
}

// One line of text, drawn through one reused TTF_Text.
struct Writer {
    SDL_Renderer *renderer;
    TTF_Text *text;

    void Draw(float x, float y, const std::string &line, SDL_Color colour) const
    {
        TTF_SetTextString(text, line.c_str(), 0);
        TTF_SetTextColor(text, colour.r, colour.g, colour.b, colour.a);
        TTF_DrawRendererText(text, x, y);
    }
};

constexpr SDL_Color WHITE{255, 255, 255, 255};
constexpr SDL_Color GREY{150, 160, 180, 255};
constexpr SDL_Color YELLOW{255, 220, 90, 255};

void Draw(const Writer &writer, const State &state)
{
    SDL_SetRenderDrawColor(writer.renderer, 20, 28, 48, 255);
    SDL_RenderClear(writer.renderer);
    writer.Draw(30, 20, "XODK saves", WHITE);
    writer.Draw(30, 46, "Title folder: " + state.titleFolder, GREY);

    writer.Draw(30, 84, "Profile", YELLOW);
    writer.Draw(50, 108, "Player: " + state.profile.player, WHITE);
    writer.Draw(50, 130, "Level: " + std::to_string(state.profile.level), WHITE);
    writer.Draw(50, 152, "Score: " + std::to_string(state.profile.score), WHITE);

    writer.Draw(330, 84, "Saves (" + std::to_string(state.list.size()) + ")", YELLOW);
    if (state.list.empty())
        writer.Draw(350, 108, "None yet: X makes one", GREY);
    for (size_t index = 0; index < state.list.size() && index < 10; index++) {
        bool chosen = static_cast<int>(index) == state.selected;
        if (chosen) {
            SDL_SetRenderDrawColor(writer.renderer, 60, 80, 130, 255);
            SDL_FRect bar{335, 106 + 22.0f * static_cast<float>(index), 280, 22};
            SDL_RenderFillRect(writer.renderer, &bar);
        }
        writer.Draw(350, 108 + 22.0f * static_cast<float>(index), state.list[index].name, chosen ? WHITE : GREY);
    }
    if (!state.list.empty())
        writer.Draw(30, 350, "Folder: " + state.list[static_cast<size_t>(state.selected)].path, GREY);

    writer.Draw(30, 380, state.status, YELLOW);
    writer.Draw(30, 414, "Left/right: score   WHITE/BLACK: level   START: player", GREY);
    writer.Draw(30, 436, "X: new save   Y: overwrite   A: load   B: delete   BACK: end", GREY);
    SDL_RenderPresent(writer.renderer);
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
        state.status = name + ": " + saves::DescribeSaveResult(opened);
    else if (!WriteProfile(folder, state.profile))
        state.status = name + ": the profile could not be written";
    else
        state.status = "Saved as \"" + name + "\"";
    Refresh(state);
}

void OverwriteSave(State &state)
{
    const saves::Save *save = Selected(state);
    if (save == nullptr)
        state.status = "No save chosen";
    else if (!WriteProfile(save->path, state.profile))
        state.status = save->name + ": the profile could not be written";
    else
        state.status = "Saved over \"" + save->name + "\"";
}

void LoadSave(State &state)
{
    const saves::Save *save = Selected(state);
    if (save == nullptr)
        state.status = "No save chosen";
    else if (!ReadProfile(save->path, &state.profile))
        state.status = save->name + " has no profile";
    else
        state.status = "Loaded \"" + save->name + "\"";
}

void RemoveSave(State &state)
{
    const saves::Save *save = Selected(state);
    if (save == nullptr || !ConfirmDelete(save->name))
        return;
    std::string name = save->name;
    saves::SaveResult deleted = saves::DeleteSave(name);
    state.status = deleted == saves::SaveResult::SUCCESS ? "Deleted \"" + name + "\"" : name + ": " + saves::DescribeSaveResult(deleted);
    Refresh(state);
}

// Handles one button; false when the title should end.
bool OnButton(State &state, Uint8 button)
{
    int saveCount = static_cast<int>(state.list.size());
    switch (button) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP:
        state.selected = std::max(0, state.selected - 1);
        break;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
        state.selected = std::min(std::max(0, saveCount - 1), state.selected + 1);
        break;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
        state.profile.score = std::max(0, state.profile.score - 100);
        break;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
        state.profile.score += 100;
        break;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
        state.profile.level = std::max(1, state.profile.level - 1);
        break;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
        state.profile.level++;
        break;
    case SDL_GAMEPAD_BUTTON_START: {
        auto *current = std::find(std::begin(PLAYER_NAMES), std::end(PLAYER_NAMES), state.profile.player);
        size_t next = current == std::end(PLAYER_NAMES) ? 0 : (static_cast<size_t>(current - std::begin(PLAYER_NAMES)) + 1) % std::size(PLAYER_NAMES);
        state.profile.player = PLAYER_NAMES[next];
        break;
    }
    case SDL_GAMEPAD_BUTTON_WEST:
        NewSave(state);
        break;
    case SDL_GAMEPAD_BUTTON_NORTH:
        OverwriteSave(state);
        break;
    case SDL_GAMEPAD_BUTTON_SOUTH:
        LoadSave(state);
        break;
    case SDL_GAMEPAD_BUTTON_EAST:
        RemoveSave(state);
        break;
    case SDL_GAMEPAD_BUTTON_BACK:
        return false;
    default:
        break;
    }
    return true;
}

// Shows what failed and its reason in a message box (answered with A), or on the debug screen without SDL's video.
int Fail(const char *what)
{
    std::string message = what;
    if (*SDL_GetError() != '\0')
        message += std::string(": ") + SDL_GetError();
    SDL_Log("saves: %s", message.c_str());
    if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Saves", message.c_str(), nullptr) &&
        xodk::graphics::video::SetMode(WIDTH, HEIGHT, 32, xodk::graphics::video::DEFAULT_REFRESH_HZ)) {
        xodk::debug::screen::Print("%s\n", message.c_str());
        SDL_Delay(10000);
    }
    SDL_Quit();
    return 1;
}

}  // namespace

int main()
{
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD) || !TTF_Init())
        return Fail("SDL_Init");
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    if (!SDL_CreateWindowAndRenderer("Saves", WIDTH, HEIGHT, 0, &window, &renderer))
        return Fail("Window or renderer");
    SDL_SetRenderVSync(renderer, 1);
    TTF_Font *font = TTF_OpenFontIO(SDL_IOFromConstMem(FONT, sizeof(FONT)), true, 17.0f);
    TTF_TextEngine *engine = font != nullptr ? TTF_CreateRendererTextEngine(renderer) : nullptr;
    TTF_Text *text = engine != nullptr ? TTF_CreateText(engine, font, "", 0) : nullptr;
    if (text == nullptr)
        return Fail("Font");

    State state;
    saves::SaveResult prepared = saves::PrepareTitleFolder(&state.titleFolder);
    state.status = prepared == saves::SaveResult::SUCCESS ? "Ready" : std::string("No title folder: ") + saves::DescribeSaveResult(prepared);
    Refresh(state);
    Writer writer{renderer, text};
    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT)
                running = false;
            else if (event.type == SDL_EVENT_GAMEPAD_ADDED)
                SDL_OpenGamepad(event.gdevice.which);
            else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN)
                running = OnButton(state, event.gbutton.button) && running;
        }
        Draw(writer, state);
    }
    TTF_DestroyText(text);
    TTF_DestroyRendererTextEngine(engine);
    TTF_CloseFont(font);
    TTF_Quit();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
