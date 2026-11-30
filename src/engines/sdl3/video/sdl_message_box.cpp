// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// SDL's message boxes on the console (SDL_ShowMessageBox, SDL_ShowSimpleMessageBox, SDL's assertion prompt): a modal
// box drawn over whatever is on screen (a frame of SDL's renderer, the window's surface, the debug screen), answered
// with any pad: the D-pad (or the left stick) chooses a button, A presses it, B presses the escape button. It works
// before SDL's video starts, as SDL allows, and restores the pixels under it when it closes. While it is up it takes
// the pads' reports from SDL's joysticks, which catch up with the pads when it closes without seeing its input: the
// press that answered it and every control still held from its time stay up for SDL until they are let go
// (joystick/sdl_joystick.h). The hint XODK_MESSAGEBOX_TIMEOUT (milliseconds) answers it with the escape button when
// nobody does, for unattended runs.

#include "video/sdl_video.h"

#include "joystick/sdl_joystick.h"

#include <algorithm>
#include <cstdlib>
#include <xodk/graphics/video.hpp>
#include <xodk/debug/output.hpp>
#include <string>
#include <vector>

namespace xodk::graphics::sdl {

namespace {

// --- Layout

// The hint naming the milliseconds after which an unanswered box returns its escape button.
constexpr const char *TIMEOUT_HINT = "XODK_MESSAGEBOX_TIMEOUT";

constexpr int SCREEN_MARGIN = 40;
constexpr int MAXIMUM_BOX_WIDTH = 720;
constexpr int PADDING = 16;
constexpr int LINE_GAP = 4;
constexpr int BUTTON_PADDING = 12;
constexpr int BUTTON_GAP = 16;
constexpr int TEXT_SCALE = 2;

// Input is ignored this long after the box appears, so a button held when it opened does not answer it.
constexpr Uint64 OPENING_GRACE_MS = 300;
constexpr Uint32 POLL_INTERVAL_MS = 10;

constexpr const char *CONTROLS_TEXT = "D-pad: choose   A: press   B: cancel";

// SDL's default colours for message boxes, in the order of SDL_MessageBoxColorType.
constexpr SDL_MessageBoxColorScheme DEFAULT_COLORS = {{
    {56, 54, 53},
    {209, 207, 205},
    {140, 135, 129},
    {105, 102, 99},
    {205, 202, 53},
}};

// The box with its text wrapped, its buttons in screen order and where each part goes.
struct Layout {
    SDL_Rect box;
    int messageScale;
    int buttonScale;
    std::vector<std::string> messageLines;
    std::vector<const SDL_MessageBoxButtonData *> buttons;
    std::vector<SDL_Rect> buttonRectangles;
    int titleY;
    int messageY;
    int controlsY;
};

// Splits text into lines of at most columns characters, at spaces where it can and at each '\n'.
std::vector<std::string> WrapText(const char *text, int columns)
{
    std::vector<std::string> lines;
    std::string line;
    std::string word;
    auto endWord = [&]() {
        if (word.empty())
            return;
        if (!line.empty() && static_cast<int>(line.size() + 1 + word.size()) > columns) {
            lines.push_back(line);
            line.clear();
        }
        while (static_cast<int>(word.size()) > columns) {
            lines.push_back(word.substr(0, columns));
            word.erase(0, columns);
        }
        if (!line.empty())
            line += ' ';
        line += word;
        word.clear();
    };
    for (const char *next = text; *next != '\0'; next++) {
        if (*next == '\n') {
            endWord();
            lines.push_back(line);
            line.clear();
        } else if (*next == ' ' || *next == '\t') {
            endWord();
        } else if (*next != '\r') {
            word += *next;
        }
    }
    endWord();
    if (!line.empty() || lines.empty())
        lines.push_back(line);
    return lines;
}

int LineHeight(int scale)
{
    return GLYPH_SIZE * scale + LINE_GAP;
}

// Lays out the buttons in a row centred under the message, at buttonScale.
int LayOutButtons(Layout &layout, int buttonScale, int y)
{
    layout.buttonScale = buttonScale;
    layout.buttonRectangles.clear();
    int height = GLYPH_SIZE * buttonScale + 2 * BUTTON_PADDING;
    int total = 0;
    for (const SDL_MessageBoxButtonData *button : layout.buttons)
        total += TextWidth(button->text, buttonScale) + 2 * BUTTON_PADDING;
    total += BUTTON_GAP * (static_cast<int>(layout.buttons.size()) - 1);
    int x = layout.box.x + (layout.box.w - total) / 2;
    for (const SDL_MessageBoxButtonData *button : layout.buttons) {
        int width = TextWidth(button->text, buttonScale) + 2 * BUTTON_PADDING;
        layout.buttonRectangles.push_back(SDL_Rect{x, y, width, height});
        x += width + BUTTON_GAP;
    }
    return total;
}

Layout LayOut(const SDL_MessageBoxData &data, const std::vector<const SDL_MessageBoxButtonData *> &buttons, int screenWidth, int screenHeight)
{
    Layout layout{};
    layout.buttons = buttons;
    int boxWidth = std::min(screenWidth - 2 * SCREEN_MARGIN, MAXIMUM_BOX_WIDTH);
    int innerWidth = boxWidth - 2 * PADDING;
    int titleHeight = LineHeight(TEXT_SCALE) + PADDING;
    int buttonHeight = GLYPH_SIZE * TEXT_SCALE + 2 * BUTTON_PADDING;
    int controlsHeight = LineHeight(1);
    int fixedHeight = 2 * PADDING + titleHeight + PADDING + buttonHeight + PADDING + controlsHeight;
    int messageRoom = screenHeight - 2 * SCREEN_MARGIN - fixedHeight;

    // The message at the large scale if it fits, else at the small one, cut to the lines that fit.
    layout.messageScale = TEXT_SCALE;
    layout.messageLines = WrapText(data.message, innerWidth / (GLYPH_SIZE * TEXT_SCALE));
    if (static_cast<int>(layout.messageLines.size()) * LineHeight(TEXT_SCALE) > messageRoom) {
        layout.messageScale = 1;
        layout.messageLines = WrapText(data.message, innerWidth / GLYPH_SIZE);
    }
    auto fittingLines = static_cast<size_t>(std::max(1, messageRoom / LineHeight(layout.messageScale)));
    if (layout.messageLines.size() > fittingLines) {
        layout.messageLines.resize(fittingLines);
        layout.messageLines.back() = "...";
    }

    int messageHeight = static_cast<int>(layout.messageLines.size()) * LineHeight(layout.messageScale);
    int boxHeight = fixedHeight + messageHeight;
    layout.box = SDL_Rect{(screenWidth - boxWidth) / 2, (screenHeight - boxHeight) / 2, boxWidth, boxHeight};
    layout.titleY = layout.box.y + PADDING;
    layout.messageY = layout.titleY + titleHeight;
    int buttonY = layout.messageY + messageHeight + PADDING;
    if (LayOutButtons(layout, TEXT_SCALE, buttonY) > innerWidth)
        LayOutButtons(layout, 1, buttonY + (buttonHeight - (GLYPH_SIZE + 2 * BUTTON_PADDING)) / 2);
    layout.controlsY = buttonY + buttonHeight + PADDING;
    return layout;
}

// --- Drawing

Uint32 MapColor(SDL_Surface *surface, const SDL_MessageBoxColor &color)
{
    return SDL_MapSurfaceRGB(surface, color.r, color.g, color.b);
}

void DrawButton(SDL_Surface *screen, const Layout &layout, const SDL_MessageBoxColorScheme &colors, size_t index, bool selected)
{
    const SDL_Rect &rectangle = layout.buttonRectangles[index];
    const SDL_MessageBoxColor &border = colors.colors[selected ? SDL_MESSAGEBOX_COLOR_BUTTON_SELECTED : SDL_MESSAGEBOX_COLOR_BUTTON_BORDER];
    const SDL_MessageBoxColor &text = colors.colors[selected ? SDL_MESSAGEBOX_COLOR_BUTTON_SELECTED : SDL_MESSAGEBOX_COLOR_TEXT];
    DrawFrame(screen, rectangle, MapColor(screen, colors.colors[SDL_MESSAGEBOX_COLOR_BUTTON_BACKGROUND]), MapColor(screen, border), selected ? 3 : 1);
    DrawText(screen, rectangle.x + BUTTON_PADDING, rectangle.y + BUTTON_PADDING, layout.buttons[index]->text, layout.buttonScale,
             MapColor(screen, text));
}

void DrawBox(SDL_Surface *screen, const SDL_MessageBoxData &data, const Layout &layout, const SDL_MessageBoxColorScheme &colors, size_t selected)
{
    Uint32 textColor = MapColor(screen, colors.colors[SDL_MESSAGEBOX_COLOR_TEXT]);
    Uint32 borderColor = MapColor(screen, colors.colors[SDL_MESSAGEBOX_COLOR_BUTTON_BORDER]);
    DrawFrame(screen, layout.box, MapColor(screen, colors.colors[SDL_MESSAGEBOX_COLOR_BACKGROUND]), borderColor, 2);
    int x = layout.box.x + PADDING;
    DrawText(screen, x, layout.titleY, data.title, TEXT_SCALE, textColor);
    SDL_Rect rule{x, layout.messageY - PADDING / 2, layout.box.w - 2 * PADDING, 1};
    SDL_FillSurfaceRect(screen, &rule, borderColor);
    int y = layout.messageY;
    for (const std::string &line : layout.messageLines) {
        DrawText(screen, x, y, line.c_str(), layout.messageScale, textColor);
        y += LineHeight(layout.messageScale);
    }
    for (size_t index = 0; index < layout.buttons.size(); index++)
        DrawButton(screen, layout, colors, index, index == selected);
    DrawText(screen, layout.box.x + (layout.box.w - TextWidth(CONTROLS_TEXT, 1)) / 2, layout.controlsY, CONTROLS_TEXT, 1, borderColor);
}

// Describes the box on the debug output, so a log shows what was asked and answered.
void LogBox(const SDL_MessageBoxData &data, const Layout &layout, size_t selected)
{
    std::string buttons;
    for (size_t index = 0; index < layout.buttons.size(); index++) {
        buttons += index == selected ? " [" : " ";
        buttons += layout.buttons[index]->text;
        buttons += index == selected ? "]" : "";
    }
    debug::output::Print("SDL message box \"%s\" at %d,%d %dx%d, %d message lines:%s\n", data.title, layout.box.x, layout.box.y, layout.box.w,
                                layout.box.h, static_cast<int>(layout.messageLines.size()), buttons.c_str());
}

// --- Answering

// Sets a video mode for a box shown before any: the console's default 640 x 480, or else its first mode.
bool EnsureVideoMode()
{
    if (video::GetMode().width != 0)
        return true;
    if (video::SetMode(640, 480, video::DEFAULT_BITS_PER_PIXEL, video::DEFAULT_REFRESH_HZ))
        return true;
    video::ModeListPosition position;
    video::VideoMode mode;
    if (!video::NextMode(position, video::DEFAULT_BITS_PER_PIXEL, video::DEFAULT_REFRESH_HZ, &mode))
        return false;
    return video::SetMode(mode.width, mode.height, mode.bitsPerPixel, mode.refreshHz);
}

// The buttons in the order they are shown.
std::vector<const SDL_MessageBoxButtonData *> ButtonsInScreenOrder(const SDL_MessageBoxData &data)
{
    std::vector<const SDL_MessageBoxButtonData *> buttons;
    for (int index = 0; index < data.numbuttons; index++)
        buttons.push_back(&data.buttons[index]);
    if ((data.flags & SDL_MESSAGEBOX_BUTTONS_RIGHT_TO_LEFT) != 0)
        std::reverse(buttons.begin(), buttons.end());
    return buttons;
}

// The index of the first button with flag, or count when there is none.
size_t FindButton(const std::vector<const SDL_MessageBoxButtonData *> &buttons, SDL_MessageBoxButtonFlags flag)
{
    for (size_t index = 0; index < buttons.size(); index++) {
        if ((buttons[index]->flags & flag) != 0)
            return index;
    }
    return buttons.size();
}

// The milliseconds the hint gives, or 0 for no timeout.
Uint64 TimeoutMilliseconds()
{
    const char *hint = SDL_GetHint(TIMEOUT_HINT);
    if (hint == nullptr)
        return 0;
    return SDL_strtoull(hint, nullptr, 10);
}

}  // namespace

bool ShowMessageBox(const SDL_MessageBoxData *data, int *buttonId)
{
    if (!EnsureVideoMode())
        return SDL_SetError("No video mode for the message box");
    SettleScreen();
    SDL_Surface *screen = WrapScreen();
    if (screen == nullptr)
        return SDL_SetError("No screen for the message box");

    // A box without buttons gets an OK that answers "no button" (-1), as closing the box would.
    SDL_MessageBoxButtonData okButton{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, -1, "OK"};
    SDL_MessageBoxData shown = *data;
    if (shown.numbuttons == 0) {
        shown.numbuttons = 1;
        shown.buttons = &okButton;
    }
    std::vector<const SDL_MessageBoxButtonData *> buttons = ButtonsInScreenOrder(shown);
    const SDL_MessageBoxColorScheme &colors = shown.colorScheme != nullptr ? *shown.colorScheme : DEFAULT_COLORS;
    Layout layout = LayOut(shown, buttons, screen->w, screen->h);
    size_t selected = FindButton(buttons, SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT);
    if (selected == buttons.size())
        selected = 0;
    size_t escape = FindButton(buttons, SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT);
    int escapeId = escape < buttons.size() ? buttons[escape]->buttonID : -1;

    // What was under the box, put back when it closes.
    SDL_Surface *under = SDL_CreateSurface(layout.box.w, layout.box.h, screen->format);
    if (under != nullptr)
        SDL_BlitSurface(screen, &layout.box, under, nullptr);
    DrawBox(screen, shown, layout, colors, selected);
    FlushScreen();
    LogBox(shown, layout, selected);

    input::sdl::HoldGameControllerReports(input::sdl::ReportHolder::MESSAGE_BOX, true);
    StartPads();
    ForgetHeldButtons();
    PadPresses presses;
    Uint64 opened = SDL_GetTicks();
    Uint64 timeout = TimeoutMilliseconds();
    bool answered = false;
    int answer = escapeId;
    while (!answered) {
        Uint64 now = SDL_GetTicks();
        uint32_t held = ReadPads();
        if (now - opened < OPENING_GRACE_MS) {
            presses.Ignore(held);
        } else {
            uint32_t pressed = presses.Update(held, now);
            size_t previous = selected;
            if ((pressed & (PAD_LEFT | PAD_UP)) != 0 && selected > 0)
                selected--;
            if ((pressed & (PAD_RIGHT | PAD_DOWN)) != 0 && selected + 1 < buttons.size())
                selected++;
            if (selected != previous) {
                DrawButton(screen, layout, colors, previous, false);
                DrawButton(screen, layout, colors, selected, true);
                FlushScreen();
            }
            if ((pressed & PAD_A) != 0) {
                answer = buttons[selected]->buttonID;
                answered = true;
            } else if ((pressed & PAD_B) != 0) {
                answered = true;
            }
        }
        if (timeout != 0 && now - opened >= timeout) {
            debug::output::Print("SDL message box: no answer after %u ms\n", static_cast<unsigned int>(timeout));
            answered = true;
        }
        if (!answered)
            SDL_Delay(POLL_INTERVAL_MS);
    }

    input::sdl::HoldGameControllerReports(input::sdl::ReportHolder::MESSAGE_BOX, false);
    if (under != nullptr) {
        SDL_BlitSurface(under, nullptr, screen, &layout.box);
        SDL_DestroySurface(under);
    }
    FlushScreen();
    SDL_DestroySurface(screen);
    debug::output::Print("SDL message box answered: button %d\n", answer);
    *buttonId = answer;
    return true;
}

}  // namespace xodk::graphics::sdl
