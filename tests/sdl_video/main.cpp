// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The tests of SDL's video driver: the display and its modes, a window made and destroyed 100 times, a change to each
// mode and back, mode changes refused while the renderer runs, a message box and SDL's assertion prompt (answered by
// XODK_MESSAGEBOX_TIMEOUT, as nobody presses the pad), and the on-screen keyboard over the window's surface and over
// the renderer (in each frame it presents), its layouts for each text input type, its toggle button (the
// XODK_KEYBOARD_TOGGLE_BUTTON hint, and what a press does) and the pads' reports it leaves to SDL while hidden, and
// toasts (the XODK_TOAST hint) over the window's surface and in the renderer's frames. Each check prints
// "sdl_video: PASS ..." or "sdl_video: FAIL ..." to the debug output; the title then keeps drawing frames under the
// keyboard for a screenshot, printing what the pad types on it ("sdl_video: typed ...", "sdl_video: key ..."). A run
// that presses BLACK, A, BLACK, A, BACK, A, BLACK on the pad (xemu_screenshot.py's steps) also checks the toggle with
// the pad and the title's gamepad input around it ("sdl_video: pad: ..."). SDL's renderer owns the display while the
// checks run; the frames presented afterwards carry the status's name, counts and verdict at the top
// (tests/common/test_status.hpp).

#include <SDL3/SDL.h>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <xodk.hpp>

#include "test_status.hpp"

// The on-screen keyboard's toggle button, inside XODK's SDL video driver (src/engines/sdl3/video/sdl_video.h). Not part
// of the SDK's API: declared here so the test presses the toggle the way the button does, and reads which button the
// XODK_KEYBOARD_TOGGLE_BUTTON hint chose.
namespace status = tests::status;
namespace xodk::graphics::sdl {
bool PressScreenKeyboardToggle();
const char *ScreenKeyboardToggleName();
}  // namespace xodk::graphics::sdl

namespace {

int failures = 0;

void Report(bool passed, const char *check, const char *detail)
{
    if (!passed)
        failures++;
    status::Report(passed ? status::Verdict::PASS : status::Verdict::FAIL, "sdl_video: %s %s %s\n", passed ? "PASS" : "FAIL", check, detail);
}

const char *DescribeMode(const SDL_DisplayMode *mode)
{
    static char text[64];
    if (mode == nullptr)
        return "(none)";
    std::snprintf(text, sizeof(text), "%dx%d %s %.2f Hz", mode->w, mode->h, SDL_GetPixelFormatName(mode->format), static_cast<double>(mode->refresh_rate));
    return text;
}

// Drains the event queue, counting the events of type.
int CountEvents(SDL_EventType type)
{
    int count = 0;
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == type)
            count++;
    }
    return count;
}

// Fills the window's surface with one colour and shows it; true when the surface is the window's size.
bool ShowSurface(SDL_Window *window, Uint8 red, Uint8 green, Uint8 blue)
{
    SDL_Surface *surface = SDL_GetWindowSurface(window);
    if (surface == nullptr)
        return false;
    SDL_FillSurfaceRect(surface, nullptr, SDL_MapSurfaceRGB(surface, red, green, blue));
    int width;
    int height;
    SDL_GetWindowSize(window, &width, &height);
    return SDL_UpdateWindowSurface(window) && surface->w == width && surface->h == height;
}

// A 32-bit pixel of the video output's framebuffer.
uint32_t FramebufferPixel(int x, int y)
{
    xodk::graphics::video::VideoMode mode = xodk::graphics::video::GetMode();
    const auto *pixels = reinterpret_cast<const volatile uint32_t *>(xodk::graphics::video::GetFramebuffer());
    return pixels[y * mode.width + x];
}

// --- The display

SDL_DisplayID TestDisplay()
{
    int count = 0;
    SDL_DisplayID *displays = SDL_GetDisplays(&count);
    Report(count == 1, "one display", SDL_GetDisplayName(displays != nullptr ? displays[0] : 0));
    SDL_DisplayID display = displays != nullptr ? displays[0] : 0;
    SDL_free(displays);
    SDL_PropertiesID properties = SDL_GetDisplayProperties(display);
    std::printf("sdl_video: display: av pack %s, widescreen %d, letterbox %d, interlaced %d\n",
                SDL_GetStringProperty(properties, "XODK.display.av_pack", "?"), SDL_GetBooleanProperty(properties, "XODK.display.widescreen", false),
                SDL_GetBooleanProperty(properties, "XODK.display.letterbox", false), SDL_GetBooleanProperty(properties, "XODK.display.interlaced", false));

    int modeCount = 0;
    SDL_DisplayMode **modes = SDL_GetFullscreenDisplayModes(display, &modeCount);
    bool refreshesSet = modeCount > 0;
    for (int index = 0; index < modeCount; index++) {
        std::printf("sdl_video: mode %d: %s\n", index, DescribeMode(modes[index]));
        if (modes[index]->refresh_rate <= 0.0f)
            refreshesSet = false;
    }
    SDL_free(modes);
    char detail[32];
    std::snprintf(detail, sizeof(detail), "%d modes", modeCount);
    Report(refreshesSet, "modes with refresh rates", detail);
    const SDL_DisplayMode *desktop = SDL_GetDesktopDisplayMode(display);
    const SDL_DisplayMode *current = SDL_GetCurrentDisplayMode(display);
    std::printf("sdl_video: desktop %s\n", DescribeMode(desktop));
    Report(desktop != nullptr && current != nullptr && desktop->w == current->w && desktop->h == current->h, "desktop mode is the current mode",
           DescribeMode(current));
    return display;
}

// --- Windows

void TestWindowRecreation()
{
    int made = 0;
    for (int round = 0; round < 100; round++) {
        SDL_Window *window = SDL_CreateWindow("sdl_video", 640, 480, 0);
        if (window == nullptr) {
            std::printf("sdl_video: round %d: %s\n", round, SDL_GetError());
            break;
        }
        if (ShowSurface(window, static_cast<Uint8>(round * 2), 0, 64))
            made++;
        SDL_DestroyWindow(window);
    }
    char detail[32];
    std::snprintf(detail, sizeof(detail), "%d of 100", made);
    Report(made == 100, "window made and destroyed 100 times", detail);
}

// --- Mode changes

void TestModeChanges(SDL_DisplayID display)
{
    SDL_Window *window = SDL_CreateWindow("sdl_video", 640, 480, 0);
    if (window == nullptr) {
        Report(false, "window for mode changes", SDL_GetError());
        return;
    }
    const SDL_DisplayMode desktop = *SDL_GetDesktopDisplayMode(display);
    int modeCount = 0;
    SDL_DisplayMode **modes = SDL_GetFullscreenDisplayModes(display, &modeCount);
    int changed = 0;
    for (int index = 0; index < modeCount; index++) {
        const SDL_DisplayMode *mode = modes[index];
        SDL_SetWindowFullscreenMode(window, mode);
        CountEvents(SDL_EVENT_WINDOW_RESIZED);
        int width;
        int height;
        SDL_GetWindowSize(window, &width, &height);
        const SDL_DisplayMode *current = SDL_GetCurrentDisplayMode(display);
        xodk::graphics::video::VideoMode output = xodk::graphics::video::GetMode();
        bool passed = width == mode->w && height == mode->h && current->w == mode->w && current->format == mode->format && output.width == mode->w &&
                      output.height == mode->h && ShowSurface(window, 0, 128, static_cast<Uint8>(index * 20));
        if (passed)
            changed++;
        else
            std::printf("sdl_video: mode %s: window %dx%d, output %dx%dx%d\n", DescribeMode(mode), width, height, output.width, output.height,
                        output.bitsPerPixel);
        SDL_SetWindowFullscreenMode(window, nullptr);
        CountEvents(SDL_EVENT_WINDOW_RESIZED);
        SDL_GetWindowSize(window, &width, &height);
        if (width != desktop.w || height != desktop.h)
            std::printf("sdl_video: back from %s: window %dx%d\n", DescribeMode(mode), width, height);
    }
    SDL_free(modes);
    char detail[32];
    std::snprintf(detail, sizeof(detail), "%d of %d", changed, modeCount);
    Report(changed == modeCount, "change to each mode", detail);
    int width;
    int height;
    SDL_GetWindowSize(window, &width, &height);
    Report(width == desktop.w && height == desktop.h && SDL_GetCurrentDisplayMode(display)->w == desktop.w, "back to the desktop mode",
           DescribeMode(SDL_GetCurrentDisplayMode(display)));

    // SDL_SetWindowSize picks the mode of that size, if the console has one.
    const SDL_DisplayMode *large = nullptr;
    modes = SDL_GetFullscreenDisplayModes(display, &modeCount);
    for (int index = 0; index < modeCount && large == nullptr; index++) {
        if (modes[index]->w != desktop.w && modes[index]->format == desktop.format)
            large = modes[index];
    }
    if (large != nullptr) {
        SDL_SetWindowSize(window, large->w, large->h);
        SDL_GetWindowSize(window, &width, &height);
        bool resized = width == large->w && xodk::graphics::video::GetMode().width == large->w && ShowSurface(window, 128, 0, 0);
        Report(SDL_SyncWindow(window), "SDL_SyncWindow after a size change that took", SDL_GetError());
        SDL_SetWindowSize(window, desktop.w, desktop.h);
        int backWidth;
        SDL_GetWindowSize(window, &backWidth, &height);
        Report(resized && backWidth == desktop.w && xodk::graphics::video::GetMode().width == desktop.w, "SDL_SetWindowSize changes the mode",
               DescribeMode(large));
    } else {
        Report(true, "SDL_SetWindowSize changes the mode", "skipped: one size only");
    }
    SDL_free(modes);
    SDL_DestroyWindow(window);
}

// The renderer owns the GPU's framebuffers, made for the mode: the mode stays until the renderer is gone.
void TestModeChangeWithRenderer(SDL_DisplayID display)
{
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    if (!SDL_CreateWindowAndRenderer("sdl_video", 640, 480, 0, &window, &renderer)) {
        Report(false, "window and renderer", SDL_GetError());
        return;
    }
    const SDL_DisplayMode before = *SDL_GetCurrentDisplayMode(display);
    int modeCount = 0;
    SDL_DisplayMode **modes = SDL_GetFullscreenDisplayModes(display, &modeCount);
    const SDL_DisplayMode *other = nullptr;
    for (int index = 0; index < modeCount && other == nullptr; index++) {
        if (modes[index]->w != before.w || modes[index]->format != before.format)
            other = modes[index];
    }
    if (other != nullptr) {
        SDL_SetWindowFullscreenMode(window, other);
        CountEvents(SDL_EVENT_WINDOW_RESIZED);
        Report(xodk::graphics::video::GetMode().width == before.w && SDL_GetCurrentDisplayMode(display)->w == before.w, "mode kept while the renderer runs",
               DescribeMode(other));
        SDL_SetWindowFullscreenMode(window, nullptr);
    }
    // SDL_SetWindowSize returns true whatever the driver does: the window keeps its size, and SDL_SyncWindow says why.
    const SDL_DisplayMode *otherSize = nullptr;
    for (int index = 0; index < modeCount && otherSize == nullptr; index++) {
        if (modes[index]->w != before.w)
            otherSize = modes[index];
    }
    if (otherSize != nullptr) {
        SDL_SetWindowSize(window, otherSize->w, otherSize->h);
        CountEvents(SDL_EVENT_WINDOW_RESIZED);
        int width = 0;
        int height = 0;
        SDL_GetWindowSize(window, &width, &height);
        bool synced = SDL_SyncWindow(window);
        const char *reason = SDL_GetError();
        Report(width == before.w && xodk::graphics::video::GetMode().width == before.w, "SDL_SetWindowSize keeps the size while the renderer runs",
               DescribeMode(otherSize));
        Report(!synced && SDL_strstr(reason, "SDL_SetWindowSize") != nullptr && SDL_strstr(reason, "GPU") != nullptr,
               "SDL_SyncWindow says why the size did not change", reason);
    }
    SDL_DestroyRenderer(renderer);
    if (other != nullptr) {
        SDL_SetWindowFullscreenMode(window, other);
        CountEvents(SDL_EVENT_WINDOW_RESIZED);
        Report(xodk::graphics::video::GetMode().width == other->w, "mode changes once the renderer is gone", DescribeMode(other));
        SDL_SetWindowFullscreenMode(window, nullptr);
    }
    SDL_free(modes);
    SDL_DestroyWindow(window);
}

// --- Hints

// XODK_VIDEO_MODE picks every window's mode when the driver starts; a mode the console does not allow is ignored.
void TestVideoModeHint()
{
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    SDL_SetHint("XODK_VIDEO_MODE", "720x480");
    SDL_SetHint("XODK_FLICKER_FILTER", "3");
    SDL_InitSubSystem(SDL_INIT_VIDEO);
    SDL_Window *window = SDL_CreateWindow("sdl_video", 640, 480, 0);
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(window, &width, &height);
    bool desktopFollows = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay())->w == 720;
    SDL_DestroyWindow(window);
    char detail[48];
    std::snprintf(detail, sizeof(detail), "window %dx%d", width, height);
    Report(width == 720 && height == 480 && desktopFollows, "XODK_VIDEO_MODE=720x480 for a 640x480 window", detail);

    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    SDL_SetHint("XODK_VIDEO_MODE", "1080i@50");
    SDL_InitSubSystem(SDL_INIT_VIDEO);
    window = SDL_CreateWindow("sdl_video", 640, 480, 0);
    SDL_GetWindowSize(window, &width, &height);
    SDL_DestroyWindow(window);
    std::snprintf(detail, sizeof(detail), "window %dx%d", width, height);
    Report(width == 640 && height == 480, "a mode the console does not allow is ignored", detail);
    SDL_ResetHint("XODK_VIDEO_MODE");
    SDL_ResetHint("XODK_FLICKER_FILTER");
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    SDL_InitSubSystem(SDL_INIT_VIDEO);
}

// --- Message boxes

void TestMessageBox()
{
    SDL_SetHint("XODK_MESSAGEBOX_TIMEOUT", "1500");
    const SDL_MessageBoxButtonData buttons[] = {
        {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Save"},
        {0, 2, "Discard"},
        {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 3, "Cancel"},
    };
    SDL_MessageBoxData data{};
    data.flags = SDL_MESSAGEBOX_INFORMATION;
    data.title = "sdl_video";
    data.message = "A message box drawn over the screen, answered with the pad: the D-pad chooses, A presses, B cancels. "
                   "This line is long enough to wrap onto a second line.";
    data.numbuttons = 3;
    data.buttons = buttons;
    int answer = 0;
    bool shown = SDL_ShowMessageBox(&data, &answer);
    char detail[32];
    std::snprintf(detail, sizeof(detail), "answer %d", answer);
    Report(shown && answer == 3, "message box answered by its timeout with the escape button", detail);

    shown = SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "sdl_video", "A simple message box.", nullptr);
    Report(shown, "simple message box", shown ? "" : SDL_GetError());

    // SDL's assertion prompt shows a message box; its escape button is "Ignore", so the title goes on.
    volatile bool never = false;
    SDL_assert_release(never);
    Report(true, "assertion prompt answered", "Ignore");
    SDL_ResetHint("XODK_MESSAGEBOX_TIMEOUT");
}

// --- The on-screen keyboard

void TestKeyboardOverSurface()
{
    SDL_Window *window = SDL_CreateWindow("sdl_video", 640, 480, 0);
    if (window == nullptr) {
        Report(false, "window for the keyboard", SDL_GetError());
        return;
    }
    CountEvents(SDL_EVENT_SCREEN_KEYBOARD_SHOWN);
    Report(SDL_HasScreenKeyboardSupport(), "screen keyboard support", "");
    SDL_StartTextInput(window);
    int shownEvents = CountEvents(SDL_EVENT_SCREEN_KEYBOARD_SHOWN);
    Report(SDL_ScreenKeyboardShown(window) && shownEvents == 1, "SDL_StartTextInput shows the keyboard", "");
    ShowSurface(window, 0, 0, 255);
    uint32_t keyboardPixel = FramebufferPixel(320, 400) & 0x00FFFFFF;
    uint32_t abovePixel = FramebufferPixel(320, 100) & 0x00FFFFFF;
    char detail[48];
    std::snprintf(detail, sizeof(detail), "pixel %06X under it, %06X above", keyboardPixel, abovePixel);
    Report(keyboardPixel != 0x0000FF && abovePixel == 0x0000FF, "keyboard drawn over the window's surface", detail);
    SDL_StopTextInput(window);
    int hiddenEvents = CountEvents(SDL_EVENT_SCREEN_KEYBOARD_HIDDEN);
    keyboardPixel = FramebufferPixel(320, 400) & 0x00FFFFFF;
    std::snprintf(detail, sizeof(detail), "pixel %06X", keyboardPixel);
    Report(!SDL_ScreenKeyboardShown(window) && hiddenEvents == 1 && keyboardPixel == 0x0000FF, "SDL_StopTextInput hides and erases it", detail);
    SDL_DestroyWindow(window);
}

// A checksum (FNV-1a) of the bottom half of the video output's framebuffer, where the keyboard is drawn.
uint32_t KeyboardRegionChecksum()
{
    xodk::graphics::video::VideoMode mode = xodk::graphics::video::GetMode();
    uint32_t checksum = 2166136261u;
    for (int y = mode.height / 2; y < mode.height; y++) {
        for (int x = 0; x < mode.width; x++) {
            checksum ^= FramebufferPixel(x, y) & 0x00FFFFFF;
            checksum *= 16777619u;
        }
    }
    return checksum;
}

// A text input type, the XODK property that refines it, and the keyboard's layout for it.
struct LayoutCase {
    const char *name;
    SDL_TextInputType type;
    const char *xodkProperty;
    // The index of the case with the same layout, or -1 for a layout of its own.
    int sameAs;
};

// Each layout, drawn over the window's surface: the keyboard region of the screen differs between them, the same
// layout looks the same (a PIN and a number), and a change of layout while the keyboard is shown takes the old one off
// (the number keypad is narrower than the text keyboard). Typing on it needs the pad: see the keyboard over the
// renderer below.
void TestKeyboardLayouts()
{
    constexpr std::array<LayoutCase, 8> CASES = {{
        {"text", SDL_TEXTINPUT_TYPE_TEXT, nullptr, -1},
        {"e-mail", SDL_TEXTINPUT_TYPE_TEXT_EMAIL, nullptr, -1},
        {"web address", SDL_TEXTINPUT_TYPE_TEXT, "XODK.textinput.url", -1},
        {"number", SDL_TEXTINPUT_TYPE_NUMBER, nullptr, -1},
        {"IPv4 address", SDL_TEXTINPUT_TYPE_NUMBER, "XODK.textinput.ipv4", -1},
        {"hidden PIN", SDL_TEXTINPUT_TYPE_NUMBER_PASSWORD_HIDDEN, nullptr, 3},
        {"user name", SDL_TEXTINPUT_TYPE_TEXT_USERNAME, nullptr, 1},
        {"hidden password", SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_HIDDEN, nullptr, 0},
    }};
    SDL_Window *window = SDL_CreateWindow("sdl_video", 640, 480, 0);
    if (window == nullptr) {
        Report(false, "window for the keyboard's layouts", SDL_GetError());
        return;
    }
    ShowSurface(window, 0, 0, 255);
    std::array<uint32_t, CASES.size()> checksums{};
    bool numberLeavesTextArea = false;
    for (size_t index = 0; index < CASES.size(); index++) {
        const LayoutCase &layoutCase = CASES[index];
        SDL_PropertiesID properties = SDL_CreateProperties();
        SDL_SetNumberProperty(properties, SDL_PROP_TEXTINPUT_TYPE_NUMBER, layoutCase.type);
        if (layoutCase.xodkProperty != nullptr)
            SDL_SetBooleanProperty(properties, layoutCase.xodkProperty, true);
        // The IPv4 keypad comes after a fresh start (SDL_ShowScreenKeyboard's properties), the others replace the
        // layout shown (SDL's SetTextInputProperties).
        if (index == 4)
            SDL_StopTextInput(window);
        SDL_StartTextInputWithProperties(window, properties);
        SDL_DestroyProperties(properties);
        CountEvents(SDL_EVENT_SCREEN_KEYBOARD_SHOWN);
        checksums[index] = KeyboardRegionChecksum();
        std::printf("sdl_video: layout %s: checksum %08X, pixel %06X at (40, 440), %06X at (320, 440)\n", layoutCase.name, checksums[index],
                    FramebufferPixel(40, 440) & 0x00FFFFFF, FramebufferPixel(320, 440) & 0x00FFFFFF);
        // The text keyboard covers (40, 440); the number keypad, which replaced it, does not.
        if (index == 3)
            numberLeavesTextArea = (FramebufferPixel(40, 440) & 0x00FFFFFF) == 0x0000FF && (FramebufferPixel(320, 440) & 0x00FFFFFF) != 0x0000FF;
    }
    int distinct = 0;
    int expectedDistinct = 0;
    bool sameAsExpected = true;
    for (size_t index = 0; index < CASES.size(); index++) {
        if (CASES[index].sameAs >= 0) {
            sameAsExpected = sameAsExpected && checksums[index] == checksums[static_cast<size_t>(CASES[index].sameAs)];
            continue;
        }
        expectedDistinct++;
        bool unique = true;
        for (size_t other = 0; other < CASES.size(); other++) {
            if (other != index && CASES[other].sameAs < 0 && checksums[other] == checksums[index])
                unique = false;
        }
        if (unique)
            distinct++;
    }
    char detail[64];
    std::snprintf(detail, sizeof(detail), "%d of %d layouts distinct", distinct, expectedDistinct);
    Report(distinct == expectedDistinct, "each text input type has its own layout", detail);
    Report(sameAsExpected, "a PIN, a user name and a password take the number, e-mail and text layouts", "");
    Report(numberLeavesTextArea, "a layout change takes the old layout off the screen", "text to number keypad");
    SDL_StopTextInput(window);
    CountEvents(SDL_EVENT_SCREEN_KEYBOARD_HIDDEN);
    SDL_DestroyWindow(window);
}

// --- The keyboard's toggle button

constexpr const char *TOGGLE_HINT = "XODK_KEYBOARD_TOGGLE_BUTTON";

// The keyboard's shown and hidden events in the queue, which is drained.
struct KeyboardEvents {
    int shown = 0;
    int hidden = 0;
};

KeyboardEvents TakeKeyboardEvents()
{
    KeyboardEvents events;
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_SCREEN_KEYBOARD_SHOWN)
            events.shown++;
        else if (event.type == SDL_EVENT_SCREEN_KEYBOARD_HIDDEN)
            events.hidden++;
    }
    return events;
}

// The hint picks the toggle button: BLACK when unset, each name in any case, "none", and BLACK for a name it does not
// know.
void TestToggleHint()
{
    struct HintCase {
        const char *value;
        const char *name;
    };
    constexpr std::array<HintCase, 9> CASES = {{
        {nullptr, "BLACK"},
        {"white", "WHITE"},
        {"back", "BACK"},
        {"START", "START"},
        {"left_thumb", "LEFT STICK"},
        {"Right_Thumb", "RIGHT STICK"},
        {"none", ""},
        {"black", "BLACK"},
        {"select", "BLACK"},
    }};
    int matched = 0;
    for (const HintCase &hintCase : CASES) {
        if (hintCase.value == nullptr)
            SDL_ResetHint(TOGGLE_HINT);
        else
            SDL_SetHint(TOGGLE_HINT, hintCase.value);
        const char *name = xodk::graphics::sdl::ScreenKeyboardToggleName();
        if (std::strcmp(name, hintCase.name) == 0)
            matched++;
        else
            std::printf("sdl_video: toggle hint \"%s\" gave \"%s\"\n", hintCase.value != nullptr ? hintCase.value : "(unset)", name);
    }
    SDL_ResetHint(TOGGLE_HINT);
    char detail[32];
    std::snprintf(detail, sizeof(detail), "%d of %d values", matched, static_cast<int>(CASES.size()));
    Report(matched == static_cast<int>(CASES.size()) && std::strcmp(xodk::graphics::sdl::ScreenKeyboardToggleName(), "BLACK") == 0,
           "XODK_KEYBOARD_TOGGLE_BUTTON picks the toggle button", detail);
}

// What a press of the toggle button does (pressed as the button presses it): nothing without text input; with it, hides
// the keyboard and shows it again with the same layout while the text input stays active; nothing with the hint
// "none", shown or hidden. The keyboard's line of buttons names the toggle.
void TestKeyboardToggle()
{
    SDL_Window *window = SDL_CreateWindow("sdl_video", 640, 480, 0);
    if (window == nullptr) {
        Report(false, "window for the keyboard's toggle", SDL_GetError());
        return;
    }
    ShowSurface(window, 0, 0, 255);
    TakeKeyboardEvents();
    bool acted = xodk::graphics::sdl::PressScreenKeyboardToggle();
    KeyboardEvents events = TakeKeyboardEvents();
    Report(!acted && events.shown == 0 && !SDL_ScreenKeyboardShown(window), "the toggle does nothing without text input", "");

    SDL_PropertiesID properties = SDL_CreateProperties();
    SDL_SetNumberProperty(properties, SDL_PROP_TEXTINPUT_TYPE_NUMBER, SDL_TEXTINPUT_TYPE_NUMBER);
    SDL_SetBooleanProperty(properties, "XODK.textinput.ipv4", true);
    SDL_StartTextInputWithProperties(window, properties);
    SDL_DestroyProperties(properties);
    TakeKeyboardEvents();
    uint32_t keypad = KeyboardRegionChecksum();

    acted = xodk::graphics::sdl::PressScreenKeyboardToggle();
    events = TakeKeyboardEvents();
    uint32_t underKeyboard = FramebufferPixel(320, 400) & 0x00FFFFFF;
    char detail[80];
    std::snprintf(detail, sizeof(detail), "%d hidden events, pixel %06X", events.hidden, underKeyboard);
    Report(acted && events.hidden == 1 && !SDL_ScreenKeyboardShown(window) && SDL_TextInputActive(window) && underKeyboard == 0x0000FF,
           "the toggle hides the keyboard, the text input stays active", detail);

    acted = xodk::graphics::sdl::PressScreenKeyboardToggle();
    events = TakeKeyboardEvents();
    uint32_t again = KeyboardRegionChecksum();
    std::snprintf(detail, sizeof(detail), "%d shown events, checksum %08X, before %08X", events.shown, again, keypad);
    Report(acted && events.shown == 1 && SDL_ScreenKeyboardShown(window) && SDL_TextInputActive(window) && again == keypad,
           "the toggle shows it again with the same layout", detail);

    // "none": the pump draws the keyboard again without the toggle's line, and the toggle does nothing shown or hidden.
    SDL_SetHint(TOGGLE_HINT, "none");
    SDL_PumpEvents();
    uint32_t withoutToggle = KeyboardRegionChecksum();
    bool shownKept = !xodk::graphics::sdl::PressScreenKeyboardToggle() && SDL_ScreenKeyboardShown(window);
    SDL_ResetHint(TOGGLE_HINT);
    SDL_PumpEvents();
    uint32_t withToggle = KeyboardRegionChecksum();
    acted = xodk::graphics::sdl::PressScreenKeyboardToggle();
    SDL_SetHint(TOGGLE_HINT, "none");
    bool hiddenKept = acted && !xodk::graphics::sdl::PressScreenKeyboardToggle() && !SDL_ScreenKeyboardShown(window);
    SDL_ResetHint(TOGGLE_HINT);
    Report(shownKept && hiddenKept, "with \"none\" the toggle does nothing, shown or hidden", "");
    std::snprintf(detail, sizeof(detail), "checksum %08X with BLACK, %08X without", withToggle, withoutToggle);
    Report(withToggle == keypad && withoutToggle != keypad, "the keyboard names its toggle button", detail);

    // Without text input the toggle leaves the hidden keyboard alone.
    SDL_StopTextInput(window);
    acted = xodk::graphics::sdl::PressScreenKeyboardToggle();
    events = TakeKeyboardEvents();
    Report(!acted && !SDL_ScreenKeyboardShown(window), "the toggle does nothing once the text input stops", "");
    SDL_DestroyWindow(window);
}

// The first game controller, or null.
xodk::input::xid::Device *FirstPad()
{
    for (xodk::input::xid::Device *device = xodk::input::xid::FirstDevice(); device != nullptr; device = xodk::input::xid::NextDevice(device)) {
        if (xodk::input::xid::GetClass(device) == xodk::input::xid::DeviceClass::GAME_CONTROLLER)
            return device;
    }
    return nullptr;
}

// While the keyboard is hidden, its watch for the toggle takes none of the pads' reports, so SDL's joystick driver (or
// a title reading the pads itself) gets each of them; while it is shown it takes them. Each round lets the pad's next
// report come, pumps the events and takes the report as SDL's joystick driver does: hidden, every round finds a new
// one; shown, the keyboard took it first. No gamepad is opened, so SDL takes no report itself.
void TestReportsWhileHidden()
{
    constexpr int ROUNDS = 20;
    SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    xodk::input::xid::Device *pad = FirstPad();
    if (pad == nullptr) {
        Report(true, "the hidden keyboard leaves the pads' reports to SDL", "skipped: no pad plugged in");
        return;
    }
    SDL_Window *window = SDL_CreateWindow("sdl_video", 640, 480, 0);
    if (window == nullptr) {
        Report(false, "window for the pads' reports", SDL_GetError());
        return;
    }
    ShowSurface(window, 0, 0, 255);
    SDL_StartTextInput(window);
    auto countNewReports = [pad]() {
        int found = 0;
        std::array<uint8_t, xodk::input::xid::MAX_REPORT_BYTES> report{};
        for (int round = 0; round < ROUNDS; round++) {
            // The take starts the pad's next read.
            static_cast<void>(xodk::input::xid::TakeReport(pad, report.data(), report.size()));
            SDL_Delay(20);
            SDL_PumpEvents();
            if (xodk::input::xid::TakeReport(pad, report.data(), report.size()) > 0)
                found++;
        }
        return found;
    };
    int whileShown = countNewReports();
    bool hidden = xodk::graphics::sdl::PressScreenKeyboardToggle();
    int whileHidden = countNewReports();
    bool stillHidden = !SDL_ScreenKeyboardShown(window) && SDL_TextInputActive(window);
    char detail[96];
    std::snprintf(detail, sizeof(detail), "%d of %d new reports reached the reader while hidden, %d while shown", whileHidden, ROUNDS, whileShown);
    Report(hidden && stillHidden && whileHidden == ROUNDS && whileShown < ROUNDS / 2, "the hidden keyboard leaves the pads' reports to SDL", detail);
    SDL_StopTextInput(window);
    TakeKeyboardEvents();
    SDL_DestroyWindow(window);
}

// --- Toasts

// Where a toast's box is on a 640 x 480 screen (inside its border, above its text), and the box's colour.
constexpr int TOAST_X = 320;
constexpr int TOAST_Y = 36;
constexpr uint32_t TOAST_COLOR = 0x28282C;

// A toast over the window's surface: drawn with the next pump, kept over each copy of the surface, gone (the surface
// copied again) once its time is up; the hint is reset when the driver took it.
void TestToastOverSurface()
{
    SDL_Window *window = SDL_CreateWindow("sdl_video", 640, 480, 0);
    if (window == nullptr) {
        Report(false, "window for the toast", SDL_GetError());
        return;
    }
    ShowSurface(window, 0, 0, 255);
    SDL_SetHint("XODK_TOAST_DURATION", "600");
    SDL_SetHint("XODK_TOAST", "Saved");
    SDL_PumpEvents();
    uint32_t drawn = FramebufferPixel(TOAST_X, TOAST_Y) & 0x00FFFFFF;
    ShowSurface(window, 0, 0, 255);
    uint32_t kept = FramebufferPixel(TOAST_X, TOAST_Y) & 0x00FFFFFF;
    uint32_t below = FramebufferPixel(TOAST_X, 200) & 0x00FFFFFF;
    bool hintReset = SDL_GetHint("XODK_TOAST") == nullptr;
    char detail[80];
    std::snprintf(detail, sizeof(detail), "pixel %06X, %06X after a copy, %06X below", drawn, kept, below);
    Report(drawn == TOAST_COLOR && kept == TOAST_COLOR && below == 0x0000FF, "toast drawn over the window's surface", detail);
    Report(hintReset, "XODK_TOAST reset once the toast was taken", "");
    Uint64 end = SDL_GetTicks() + 800;
    while (SDL_GetTicks() < end) {
        SDL_PumpEvents();
        SDL_Delay(20);
    }
    uint32_t gone = FramebufferPixel(TOAST_X, TOAST_Y) & 0x00FFFFFF;
    std::snprintf(detail, sizeof(detail), "pixel %06X", gone);
    Report(gone == 0x0000FF, "toast taken off the window's surface after its time", detail);
    SDL_ResetHint("XODK_TOAST_DURATION");
    SDL_DestroyWindow(window);
}

// The pixel at (x, y) of the frame on screen, or 0 when the GPU shows none.
uint32_t FrontBufferPixel(int x, int y)
{
    const auto *front = reinterpret_cast<const volatile uint32_t *>(xodk::graphics::gpu::GetFrontBuffer());
    if (front == nullptr)
        return 0;
    uint32_t pitch = xodk::graphics::gpu::GetFramebufferPitch() / 4;
    return front[static_cast<uint32_t>(y) * pitch + static_cast<uint32_t>(x)] & 0x00FFFFFF;
}

// Draws frames under the keyboard (a new background colour each, through a render target when asked) and reads the
// frame on screen after each present, before any event pump: the keyboard must be in every frame shown, as the renderer
// draws it into each frame it presents.
void CheckKeyboardInPresentedFrames(SDL_Renderer *renderer, int vsync, bool throughRenderTarget)
{
    constexpr int WARM_UP_FRAMES = 4;
    constexpr int CHECKED_FRAMES = 12;
    SDL_SetRenderVSync(renderer, vsync);
    SDL_Texture *target = nullptr;
    if (throughRenderTarget)
        target = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_TARGET, 640, 480);
    int framesWithKeyboard = 0;
    int framesOfRenderer = 0;
    uint32_t firstMissing = 0;
    for (int frame = 0; frame < WARM_UP_FRAMES + CHECKED_FRAMES; frame++) {
        if (target != nullptr)
            SDL_SetRenderTarget(renderer, target);
        SDL_SetRenderDrawColor(renderer, 0, 96, static_cast<Uint8>(frame * 16), 255);
        SDL_RenderClear(renderer);
        SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
        SDL_RenderDebugText(renderer, 40, 40, "sdl_video: frames under the keyboard");
        if (target != nullptr) {
            SDL_SetRenderTarget(renderer, nullptr);
            SDL_RenderTexture(renderer, target, nullptr, nullptr);
        }
        SDL_RenderPresent(renderer);
        if (frame < WARM_UP_FRAMES)
            continue;
        uint32_t keyboardPixel = FrontBufferPixel(320, 400);
        uint32_t abovePixel = FrontBufferPixel(320, 100);
        if ((abovePixel & 0xFFFF00) == 0x006000)
            framesOfRenderer++;
        if ((keyboardPixel & 0xFFFF00) != 0x006000 && keyboardPixel != 0)
            framesWithKeyboard++;
        else if (firstMissing == 0)
            firstMissing = keyboardPixel | 0x01000000;
    }
    SDL_DestroyTexture(target);
    char check[80];
    std::snprintf(check, sizeof(check), "keyboard in each presented frame (vsync %d%s)", vsync, throughRenderTarget ? ", render target" : "");
    char detail[80];
    std::snprintf(detail, sizeof(detail), "%d of %d frames, %d of them the renderer's, first miss %06X", framesWithKeyboard, CHECKED_FRAMES,
                  framesOfRenderer, firstMissing & 0x00FFFFFF);
    Report(framesWithKeyboard == CHECKED_FRAMES && framesOfRenderer == CHECKED_FRAMES, check, detail);
}

// A toast in the renderer's frames (over the keyboard's frames too): in each frame presented while it is shown, read
// before any event pump, and in none once its time is up.
void CheckToastInPresentedFrames(SDL_Renderer *renderer)
{
    constexpr int CHECKED_FRAMES = 12;
    constexpr Uint64 DURATION_MS = 1000;
    SDL_SetRenderVSync(renderer, 1);
    SDL_SetHint("XODK_TOAST_DURATION", "1000");
    SDL_SetHint("XODK_TOAST", "Controller disconnected");
    Uint64 start = SDL_GetTicks();
    int framesWithToast = 0;
    int framesAfter = 0;
    int framesStillWithToast = 0;
    for (int frame = 0;; frame++) {
        SDL_SetRenderDrawColor(renderer, 0, 96, static_cast<Uint8>(frame * 16), 255);
        SDL_RenderClear(renderer);
        SDL_RenderPresent(renderer);
        bool shown = FrontBufferPixel(TOAST_X, TOAST_Y) == TOAST_COLOR;
        Uint64 elapsed = SDL_GetTicks() - start;
        if (frame < CHECKED_FRAMES && shown)
            framesWithToast++;
        if (elapsed > DURATION_MS + 100) {
            framesAfter++;
            if (shown)
                framesStillWithToast++;
        }
        if (framesAfter == CHECKED_FRAMES || elapsed > 3 * DURATION_MS)
            break;
    }
    char detail[64];
    std::snprintf(detail, sizeof(detail), "%d of %d frames", framesWithToast, CHECKED_FRAMES);
    Report(framesWithToast == CHECKED_FRAMES, "toast in each presented frame", detail);
    std::snprintf(detail, sizeof(detail), "%d of %d frames still show it", framesStillWithToast, framesAfter);
    Report(framesAfter == CHECKED_FRAMES && framesStillWithToast == 0, "toast gone from the frames after its time", detail);
    SDL_ResetHint("XODK_TOAST_DURATION");
}

// What the pad did once the checks were done, for a run that presses buttons (xemu_screenshot.py's steps BLACK, A,
// BLACK, A, BACK, A, BLACK): the toggle hides the keyboard and shows it again with the text input active, the title's
// gamepads see A while it is hidden and nothing while it is shown, and neither the toggle's presses nor BACK's reach
// the title. Reported at the second time the toggle shows the keyboard again.
struct PadRun {
    int hiddenEvents = 0;
    int shownEvents = 0;
    bool textInputActiveThroughout = true;
    int pressesWhileHidden = 0;
    int pressesWhileShown = 0;
    int closingPressesSeen = 0;
    int typed = 0;
};

void FollowPadRun(PadRun &run, SDL_Window *window, const SDL_Event &event)
{
    switch (event.type) {
    case SDL_EVENT_SCREEN_KEYBOARD_HIDDEN:
    case SDL_EVENT_SCREEN_KEYBOARD_SHOWN: {
        bool shown = event.type == SDL_EVENT_SCREEN_KEYBOARD_SHOWN;
        if (shown)
            run.shownEvents++;
        else
            run.hiddenEvents++;
        run.textInputActiveThroughout = run.textInputActiveThroughout && SDL_TextInputActive(window);
        std::printf("sdl_video: pad: keyboard %s at %u ms, text input %s\n", shown ? "shown" : "hidden", static_cast<unsigned int>(SDL_GetTicks()),
                    SDL_TextInputActive(window) ? "active" : "stopped");
        if (shown && run.shownEvents == 2) {
            Report(run.hiddenEvents == 2 && run.textInputActiveThroughout, "the pad's toggle hides and shows the keyboard, the text input stays active", "");
            char detail[48];
            std::snprintf(detail, sizeof(detail), "%d presses of A", run.pressesWhileHidden);
            Report(run.pressesWhileHidden >= 2, "the title's gamepad gets the pad's presses while the keyboard is hidden", detail);
            std::snprintf(detail, sizeof(detail), "%d presses seen, %d keys typed", run.pressesWhileShown, run.typed);
            Report(run.pressesWhileShown == 0 && run.typed >= 1, "the shown keyboard keeps the pad's presses from the title", detail);
            std::snprintf(detail, sizeof(detail), "%d seen", run.closingPressesSeen);
            Report(run.closingPressesSeen == 0, "the title sees no press of the toggle or of BACK", detail);
            std::printf("sdl_video: pad run done, %d failed\n", failures);
        }
        break;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
        auto button = static_cast<SDL_GamepadButton>(event.gbutton.button);
        bool shown = SDL_ScreenKeyboardShown(window);
        std::printf("sdl_video: pad: gamepad %s down, keyboard %s\n", SDL_GetGamepadStringForButton(button), shown ? "shown" : "hidden");
        if (button == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER || button == SDL_GAMEPAD_BUTTON_BACK)
            run.closingPressesSeen++;
        else if (shown)
            run.pressesWhileShown++;
        else
            run.pressesWhileHidden++;
        break;
    }
    case SDL_EVENT_TEXT_INPUT:
        run.typed++;
        break;
    default:
        break;
    }
}

// Shows the keyboard over the renderer and keeps drawing frames under it, following what the pad does; does not
// return.
void ShowKeyboardOverRenderer()
{
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    if (!SDL_CreateWindowAndRenderer("sdl_video", 640, 480, 0, &window, &renderer)) {
        Report(false, "window and renderer for the keyboard", SDL_GetError());
        return;
    }
    // The checks before were counted already; the status shows over the frames below once the test is done.
    status::Start("sdl_video", 0, status::Display::SDL_RENDERER);
    SDL_StartTextInput(window);
    CheckKeyboardInPresentedFrames(renderer, 1, false);
    CheckKeyboardInPresentedFrames(renderer, 0, false);
    CheckKeyboardInPresentedFrames(renderer, 1, true);
    CheckKeyboardInPresentedFrames(renderer, 0, true);
    CheckToastInPresentedFrames(renderer);
    SDL_SetRenderVSync(renderer, 1);
    int gamepadCount = 0;
    SDL_JoystickID *gamepads = SDL_GetGamepads(&gamepadCount);
    for (int index = 0; index < gamepadCount; index++)
        SDL_OpenGamepad(gamepads[index]);
    SDL_free(gamepads);
    // The pad run counts from here: the shown event of SDL_StartTextInput above is not the toggle's.
    TakeKeyboardEvents();
    PadRun padRun;
    for (int frame = 0;; frame++) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            FollowPadRun(padRun, window, event);
            if (event.type == SDL_EVENT_TEXT_INPUT)
                std::printf("sdl_video: typed \"%s\"\n", event.text.text);
            else if (event.type == SDL_EVENT_KEY_DOWN)
                std::printf("sdl_video: key %s\n", SDL_GetScancodeName(event.key.scancode));
        }
        SDL_SetRenderDrawColor(renderer, 0, 96, static_cast<Uint8>(frame % 256), 255);
        SDL_RenderClear(renderer);
        SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
        SDL_RenderDebugText(renderer, 40, 40, "sdl_video: on-screen keyboard over the renderer");
        status::RenderOverFrame(renderer);
        SDL_RenderPresent(renderer);
        if (frame == 30) {
            SDL_PumpEvents();
            uint32_t keyboardPixel = FrontBufferPixel(320, 400);
            uint32_t abovePixel = FrontBufferPixel(320, 100);
            char detail[48];
            std::snprintf(detail, sizeof(detail), "pixel %06X under it, %06X above", keyboardPixel, abovePixel);
            Report(SDL_ScreenKeyboardShown(window) && (keyboardPixel & 0xFF00) != 0x6000, "keyboard drawn over the renderer's frame", detail);
            std::printf("sdl_video: done at %u ms, %d failed; %d gamepad(s) open for the pad run\n", static_cast<unsigned int>(SDL_GetTicks()), failures,
                        gamepadCount);
            status::Finish();
            SDL_SetHint("XODK_TOAST", "sdl_video: done");
        }
    }
}

}  // namespace

int main(int, char **)
{
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        Report(false, "SDL_Init", SDL_GetError());
        return 1;
    }
    std::printf("sdl_video: driver %s\n", SDL_GetCurrentVideoDriver());
    SDL_DisplayID display = TestDisplay();
    TestWindowRecreation();
    TestModeChanges(display);
    TestModeChangeWithRenderer(display);
    TestVideoModeHint();
    TestMessageBox();
    TestKeyboardOverSurface();
    TestKeyboardLayouts();
    TestToggleHint();
    TestKeyboardToggle();
    TestReportsWhileHidden();
    TestToastOverSurface();
    ShowKeyboardOverRenderer();
    SDL_Quit();
    return 0;
}
