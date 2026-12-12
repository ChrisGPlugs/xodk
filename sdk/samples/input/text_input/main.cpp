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
// ends the title. The heading, the fields and the buttons are XODK UI's widgets drawn over SDL's frame
// (ui::OpenOverlay); SDL's keyboard goes over them.

#include <SDL3/SDL.h>
#include <optional>
#include <string>
#include <vector>
#include <xodk.hpp>

namespace {

namespace ui = xodk::ui;
using xodk::input::gamepad::Button;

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

// The layout in XODK UI's logical units (ui::GetScreenArea, 480 tall): the panel with the address and the notes, and
// both fields in the top half, so the keyboard goes below them.
constexpr float MARGIN = 24;
constexpr float PANEL_TOP = 56;
constexpr float ADDRESS_TOP = 66;
constexpr float ADDRESS_BOX_HEIGHT = 22;
constexpr float NOTES_TOP = 96;
constexpr float NOTE_HEIGHT = 16;
constexpr float LABEL_WIDTH = 120;
constexpr float ADDRESS_BOX_WIDTH = 160;
constexpr float LOGICAL_HEIGHT = 480;

// The window's height in pixels: SDL's text input area is in the window's pixels.
float windowHeight = LOGICAL_HEIGHT;

// A field's rows (logical units, 480 tall) as the window's pixels, for SDL_SetTextInputArea.
SDL_Rect TextInputArea(float top, float height)
{
    float scale = windowHeight / LOGICAL_HEIGHT;
    ui::Rect screen = ui::GetScreenArea();
    return SDL_Rect{0, static_cast<int>(top * scale), static_cast<int>(screen.w * scale), static_cast<int>(height * scale)};
}

// Opens the keyboard for field: letters for the notes, the IPv4 keypad for the address.
void StartTyping(SDL_Window *window, Notebook &notebook, Field field)
{
    notebook.field = field;
    SDL_PropertiesID properties = SDL_CreateProperties();
    if (field == Field::ADDRESS) {
        SDL_SetNumberProperty(properties, SDL_PROP_TEXTINPUT_TYPE_NUMBER, SDL_TEXTINPUT_TYPE_NUMBER);
        SDL_SetBooleanProperty(properties, "XODK.textinput.ipv4", true);
        SDL_Rect area = TextInputArea(ADDRESS_TOP, ADDRESS_BOX_HEIGHT);
        SDL_SetTextInputArea(window, &area, static_cast<int>(notebook.address.size()));
    } else {
        SDL_Rect area = TextInputArea(NOTES_TOP, NOTE_LINES * NOTE_HEIGHT);
        SDL_SetTextInputArea(window, &area, 0);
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

// SDL's frame (cleared), then XODK UI's widgets over it: the heading, the address in a text box, the notes in a list
// with the line being typed under the selection bar, and the buttons. SDL's keyboard goes over everything.
void Draw(SDL_Renderer *renderer, const Notebook &notebook, bool typing, bool keyboardShown, Uint64 frame, ui::ListState &list)
{
    SDL_SetRenderDrawColor(renderer, 24, 32, 56, 255);
    SDL_RenderClear(renderer);
    // SDL's renderer holds its draws until it presents: they go first, under the widgets.
    SDL_FlushRenderer(renderer);

    const ui::Theme &theme = ui::GetTheme();
    ui::Rect screen = ui::GetScreenArea();
    ui::BeginFrame();
    ui::DrawText(MARGIN, 14, "XODK text input", theme.accentPale, 2);
    if (keyboardShown)
        ui::DrawText(MARGIN, 38, "Type with the pad on the keyboard below; BLACK or BACK hides it.", theme.dimText);

    ui::Panel panel = ui::DrawPanel(ui::Rect{MARGIN - 12, PANEL_TOP, screen.w - 2 * MARGIN + 24, NOTES_TOP + NOTE_LINES * NOTE_HEIGHT + 10 - PANEL_TOP}, 10);
    bool editingAddress = typing && notebook.field == Field::ADDRESS;
    ui::DrawText(panel.x, ADDRESS_TOP + 7, "IPv4 address:", editingAddress ? theme.accentPale : theme.text);
    ui::TextBoxState address{notebook.address, notebook.address.size(), MAXIMUM_ADDRESS};
    ui::DrawTextBox(ui::Rect{panel.x + LABEL_WIDTH, ADDRESS_TOP, ADDRESS_BOX_WIDTH, ADDRESS_BOX_HEIGHT}, address, editingAddress);

    bool editingNotes = notebook.field == Field::NOTES;
    ui::ListView view = ui::BeginList(ui::Rect{panel.x, NOTES_TOP, panel.width, NOTE_LINES * NOTE_HEIGHT}, NOTE_LINES, NOTE_HEIGHT,
                                      editingNotes ? notebook.current : -1, list);
    for (int index = 0; index < NOTE_LINES; index++) {
        bool current = index == notebook.current && editingNotes;
        ui::Rect row = ui::ListRow(view, index);
        ui::DrawTextAsWritten(row.x + 16, row.y + 4, Shown(notebook.lines[index], current && typing, frame), current ? theme.accentPale : theme.text);
    }
    ui::EndList(view);

    // What the pad does now: start typing, or show the keyboard again; the keyboard shows its own buttons.
    if (!keyboardShown) {
        std::vector<ui::Hint> hints;
        if (typing)
            hints.push_back({ui::GamepadGlyph(Button::BLACK), "KEYBOARD"});
        hints.push_back({ui::GamepadGlyph(Button::A), "TYPE NOTES"});
        hints.push_back({ui::GamepadGlyph(Button::Y), "TYPE AN IPV4 ADDRESS"});
        hints.push_back({ui::GamepadGlyph(Button::BACK), "END"});
        ui::DrawHints(MARGIN, screen.h - 32, hints);
    }
    ui::EndFrame();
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
    SDL_Log("text_input: %d x %d", size.x, size.y);
    windowHeight = static_cast<float>(size.y);
    // The heading, the fields and the buttons are XODK UI's widgets over SDL's frame (854 or 640 x 480 units).
    if (!ui::OpenOverlay())
        SDL_Log("text_input: the widgets did not open");
    ui::ListState list;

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
        Draw(renderer, notebook, SDL_TextInputActive(window), SDL_ScreenKeyboardShown(window), frame, list);
        frame++;
    }
    ui::Close();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
