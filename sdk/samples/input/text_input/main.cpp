// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Text input: SDL's standard text input on the console. SDL_StartTextInput shows XODK's on-screen keyboard over the
// frame, the pad types on it, and the text arrives as SDL_EVENT_TEXT_INPUT, as it would from a keyboard on a desktop.
// SDL_StartTextInputWithProperties says what is typed, and the keyboard's layout follows: here a number type with
// XODK's "XODK.textinput.ipv4" property gives a keypad of digits and a dot for an IPv4 address. A toast (the XODK_TOAST
// hint) says whether the address was one.
//
// On the keyboard: the D-pad moves, A types, B is backspace, X a space (a dot on the keypad), Y shift, START enter, the
// triggers move the cursor, BLACK or BACK hide it. The text input stays active while it is hidden, so BLACK (XODK's
// toggle button) shows it again; the title's gamepad gets the other buttons: A types notes, Y an IPv4 address, BACK
// ends the title.

#include <SDL3/SDL.h>
#include <optional>
#include <xodk.hpp>
#include <string>

namespace {

constexpr size_t MAXIMUM_TEXT = 60;
constexpr size_t MAXIMUM_ADDRESS = 15;
constexpr int NOTE_LINES = 8;

// What the keyboard types into.
enum class Field : uint8_t { NOTES, ADDRESS };

// The lines typed so far, the last one being edited, and the IPv4 address.
struct Notebook {
    std::string lines[NOTE_LINES];
    int current = 0;
    std::string address;
    Field field = Field::NOTES;
};

std::string &FieldText(Notebook &notebook)
{
    if (notebook.field == Field::ADDRESS)
        return notebook.address;
    return notebook.lines[notebook.current];
}

void AddText(Notebook &notebook, const char *text)
{
    std::string &line = FieldText(notebook);
    size_t maximum = notebook.field == Field::ADDRESS ? MAXIMUM_ADDRESS : MAXIMUM_TEXT;
    if (line.size() + SDL_strlen(text) <= maximum)
        line += text;
}

void NewLine(Notebook &notebook)
{
    notebook.current = (notebook.current + 1) % NOTE_LINES;
    notebook.lines[notebook.current].clear();
}

void Backspace(Notebook &notebook)
{
    std::string &line = FieldText(notebook);
    // Removes the last UTF-8 character: its continuation bytes, then its first byte.
    while (!line.empty() && (static_cast<unsigned char>(line.back()) & 0xC0) == 0x80)
        line.pop_back();
    if (!line.empty())
        line.pop_back();
}

// The areas of the two fields, in the 640 x 480 units: both in the top half, so the keyboard goes below them.
constexpr SDL_Rect ADDRESS_AREA{20, 64, 600, 16};
constexpr SDL_Rect NOTES_AREA{20, 92, 600, NOTE_LINES * 16};

// Opens the keyboard for field: letters for the notes, the IPv4 keypad for the address.
void StartTyping(SDL_Window *window, Notebook &notebook, Field field)
{
    notebook.field = field;
    SDL_PropertiesID properties = SDL_CreateProperties();
    if (field == Field::ADDRESS) {
        SDL_SetNumberProperty(properties, SDL_PROP_TEXTINPUT_TYPE_NUMBER, SDL_TEXTINPUT_TYPE_NUMBER);
        SDL_SetBooleanProperty(properties, "XODK.textinput.ipv4", true);
        SDL_SetTextInputArea(window, &ADDRESS_AREA, static_cast<int>(notebook.address.size()));
    } else {
        SDL_SetTextInputArea(window, &NOTES_AREA, 0);
    }
    SDL_StartTextInputWithProperties(window, properties);
    SDL_DestroyProperties(properties);
}

// Enter: a new line in the notes; in the address field, a toast with the address (or why it is none), and the keyboard
// closes.
void Enter(SDL_Window *window, Notebook &notebook)
{
    if (notebook.field == Field::NOTES) {
        NewLine(notebook);
        return;
    }
    std::optional<xodk::network::Ipv4Address> address = xodk::network::ParseAddress(notebook.address);
    std::string message = address ? "Address " + xodk::network::FormatAddress(*address) : "\"" + notebook.address + "\" is not an IPv4 address";
    SDL_SetHint("XODK_TOAST", message.c_str());
    SDL_StopTextInput(window);
}

// The largest of 1280 x 720 and 640 x 480 the console offers (720p when its video settings and AV pack allow it).
SDL_Point PickWindowSize()
{
    int count = 0;
    SDL_DisplayMode **modes = SDL_GetFullscreenDisplayModes(SDL_GetPrimaryDisplay(), &count);
    SDL_Point size{640, 480};
    for (int index = 0; index < count; index++) {
        if (modes[index]->w == 1280 && modes[index]->h == 720)
            size = SDL_Point{1280, 720};
    }
    SDL_free(modes);
    return size;
}

// The text of a field with a blinking cursor when it is being edited.
std::string Shown(const std::string &text, bool editing, Uint64 frame)
{
    if (editing && (frame / 30) % 2 == 0)
        return text + "_";
    return text;
}

// What the pad does now: type on the keyboard, show it again, or start typing.
const char *Instructions(bool typing, bool keyboardShown)
{
    if (keyboardShown)
        return "Type with the pad on the keyboard below; BLACK or BACK hides it.";
    if (typing)
        return "BLACK: keyboard   A: type notes   Y: type an IPv4 address   BACK: end";
    return "A: type notes   Y: type an IPv4 address   BACK: end";
}

void Draw(SDL_Renderer *renderer, const Notebook &notebook, bool typing, bool keyboardShown, Uint64 frame)
{
    SDL_SetRenderDrawColor(renderer, 24, 32, 56, 255);
    SDL_RenderClear(renderer);
    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
    SDL_SetRenderScale(renderer, 2.0f, 2.0f);
    SDL_RenderDebugText(renderer, 10.0f, 8.0f, "XODK text input");
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
    SDL_RenderDebugText(renderer, 20.0f, 44.0f, Instructions(typing, keyboardShown));

    bool editingAddress = typing && notebook.field == Field::ADDRESS;
    SDL_SetRenderDrawColor(renderer, editingAddress ? 255 : 160, editingAddress ? 255 : 170, editingAddress ? 120 : 190, 255);
    std::string address = "IPv4 address: " + Shown(notebook.address, editingAddress, frame);
    SDL_RenderDebugText(renderer, static_cast<float>(ADDRESS_AREA.x), static_cast<float>(ADDRESS_AREA.y), address.c_str());

    for (int index = 0; index < NOTE_LINES; index++) {
        float y = static_cast<float>(NOTES_AREA.y) + static_cast<float>(index) * 16.0f;
        bool current = index == notebook.current && notebook.field == Field::NOTES;
        SDL_SetRenderDrawColor(renderer, current ? 255 : 160, current ? 255 : 170, current ? 120 : 190, 255);
        std::string shown = Shown(notebook.lines[index], current && typing, frame);
        SDL_RenderDebugText(renderer, static_cast<float>(NOTES_AREA.x), y, shown.c_str());
    }
    SDL_RenderPresent(renderer);
}

}  // namespace

int main()
{
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    SDL_Point size = PickWindowSize();
    if (!SDL_CreateWindowAndRenderer("Text Input", size.x, size.y, 0, &window, &renderer)) {
        SDL_Log("Window or renderer failed: %s", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_SetRenderVSync(renderer, 1);
    // Draws in 640 x 480 units at any mode: SDL scales the frame to the window.
    SDL_SetRenderLogicalPresentation(renderer, 640, 480, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    SDL_Log("text_input: %d x %d", size.x, size.y);

    Notebook notebook;
    StartTyping(window, notebook, Field::NOTES);
    bool running = true;
    Uint64 frame = 0;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) {
                running = false;
            } else if (event.type == SDL_EVENT_TEXT_INPUT) {
                AddText(notebook, event.text.text);
            } else if (event.type == SDL_EVENT_KEY_DOWN) {
                if (event.key.key == SDLK_BACKSPACE)
                    Backspace(notebook);
                else if (event.key.key == SDLK_RETURN)
                    Enter(window, notebook);
            } else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && !SDL_ScreenKeyboardShown(window)) {
                // The gamepad gets the pad's buttons while the keyboard is hidden: after BLACK or BACK hid it (the text
                // input stays active, and BLACK shows it again), or after the address was entered (the text input
                // stopped).
                if (event.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH)
                    StartTyping(window, notebook, Field::NOTES);
                else if (event.gbutton.button == SDL_GAMEPAD_BUTTON_NORTH)
                    StartTyping(window, notebook, Field::ADDRESS);
                else if (event.gbutton.button == SDL_GAMEPAD_BUTTON_BACK)
                    running = false;
            } else if (event.type == SDL_EVENT_GAMEPAD_ADDED) {
                SDL_OpenGamepad(event.gdevice.which);
            }
        }
        Draw(renderer, notebook, SDL_TextInputActive(window), SDL_ScreenKeyboardShown(window), frame);
        frame++;
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
