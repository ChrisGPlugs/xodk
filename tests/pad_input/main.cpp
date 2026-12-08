// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The pad input test: every control of the gamepad on any port reaches the title through SDL's gamepad API. In xemu the
// virtual pad of `xodk xemu start --pad` drives it (tests/pad_input/run_pad_test.py plays drive.pad through `xodk pad`);
// on a console a person presses the same controls by hand. The title prints "pad_input: ready" once a gamepad is open,
// every input event as "pad_input: event ...", and once START and Y are held together (or after three minutes) one
// "pad_input: PASS/FAIL" line per control and "pad_input: done, N passed, M failed".
//
// What the checks expect: A, B, X, Y, BACK and both stick buttons pressed and let go; the black and white buttons pressed
// (their pressure axes, joystick axes 10 and 11: src/engines/sdl3/joystick); the d-pad in all four directions; the left
// stick right and up, the right stick left and down, each back in the centre at the end; the left trigger half way, the
// right trigger fully.

#include <SDL3/SDL.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <xodk.hpp>

#include "test_status.hpp"

namespace status = tests::status;
namespace xid = xodk::input::xid;

namespace {

constexpr Uint64 WAIT_FOR_GAMEPAD_MILLISECONDS = 60000;
constexpr Uint64 WAIT_FOR_END_MILLISECONDS = 180000;
// Joystick axes 6 to 11 are the analog buttons' pressures (A, B, X, Y, black, white), -32768 to 32767.
constexpr int FIRST_PRESSURE_AXIS = 6;
constexpr const char *PRESSURE_NAMES[] = {"a", "b", "x", "y", "black", "white"};
constexpr int PRESSURE_AXES = 6;
constexpr int BLACK_PRESSURE = 4;
constexpr int WHITE_PRESSURE = 5;
// A stick or trigger counts as all the way at this much of 32767, as centred under this much.
constexpr int FULL = 30000;
constexpr int CENTRED = 2000;

// What the gamepad did since it was opened.
struct Seen {
    int presses[SDL_GAMEPAD_BUTTON_COUNT] = {};
    int releases[SDL_GAMEPAD_BUTTON_COUNT] = {};
    int lowest[SDL_GAMEPAD_AXIS_COUNT] = {};
    int highest[SDL_GAMEPAD_AXIS_COUNT] = {};
    int last[SDL_GAMEPAD_AXIS_COUNT] = {};
    int highestPressure[PRESSURE_AXES] = {-32768, -32768, -32768, -32768, -32768, -32768};
};

Seen seen;
int passed = 0;
int failed = 0;

void Check(bool condition, const char *what, const char *detail)
{
    if (condition)
        passed++;
    else
        failed++;
    status::Report(condition ? status::Verdict::PASS : status::Verdict::FAIL, "pad_input: %s %s (%s)\n", condition ? "PASS" : "FAIL", what, detail);
}

// --- The events

// Opens the first gamepad that comes; returns it, or nullptr when none came in time.
SDL_Gamepad *WaitForGamepad()
{
    Uint64 start = SDL_GetTicks();
    while (SDL_GetTicks() - start < WAIT_FOR_GAMEPAD_MILLISECONDS) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type != SDL_EVENT_GAMEPAD_ADDED)
                continue;
            SDL_Gamepad *gamepad = SDL_OpenGamepad(event.gdevice.which);
            if (gamepad != nullptr)
                return gamepad;
        }
        SDL_Delay(5);
    }
    return nullptr;
}

void Record(const SDL_Event &event)
{
    if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || event.type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
        bool down = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        int button = event.gbutton.button;
        if (down)
            seen.presses[button]++;
        else
            seen.releases[button]++;
        std::printf("pad_input: event button %s %s\n", SDL_GetGamepadStringForButton(static_cast<SDL_GamepadButton>(button)), down ? "down" : "up");
    } else if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
        int axis = event.gaxis.axis;
        int value = event.gaxis.value;
        seen.lowest[axis] = SDL_min(seen.lowest[axis], value);
        seen.highest[axis] = SDL_max(seen.highest[axis], value);
        seen.last[axis] = value;
        std::printf("pad_input: event axis %s %d\n", SDL_GetGamepadStringForAxis(static_cast<SDL_GamepadAxis>(axis)), value);
    } else if (event.type == SDL_EVENT_JOYSTICK_AXIS_MOTION && event.jaxis.axis >= FIRST_PRESSURE_AXIS &&
               event.jaxis.axis < FIRST_PRESSURE_AXIS + PRESSURE_AXES) {
        int pressure = event.jaxis.axis - FIRST_PRESSURE_AXIS;
        seen.highestPressure[pressure] = SDL_max(seen.highestPressure[pressure], static_cast<int>(event.jaxis.value));
        std::printf("pad_input: event pressure %s %d\n", PRESSURE_NAMES[pressure], event.jaxis.value);
    }
}

// Prints the newest raw XID report of the pad on port 1 when it differs from the one printed before, so a control that
// SDL did not show can be told apart from one the pad never sent.
void RecordXidReport()
{
    static xid::GamepadReport printed{};
    xid::Device *device = xid::FirstDevice();
    while (device != nullptr && xid::GetPort(device) != 1)
        device = xid::NextDevice(device);
    xid::GamepadReport report{};
    if (device == nullptr || xid::PeekReport(device, &report, sizeof(report)) < sizeof(report))
        return;
    if (std::memcmp(&report, &printed, sizeof(report)) == 0)
        return;
    printed = report;
    std::printf("pad_input: xid buttons %04x a %u b %u x %u y %u black %u white %u triggers %u %u sticks %d %d %d %d\n", report.buttons, report.a,
                report.b, report.x, report.y, report.black, report.white, report.leftTrigger, report.rightTrigger, report.leftStickX,
                report.leftStickY, report.rightStickX, report.rightStickY);
}

// Records events until START and Y are held together, or the time is up. Not BACK and START: in xemu, with OXOS's
// release kernel, a BACK and START chord at the end of drive.pad missed the title's XID reports in about a third of the
// runs (2026-12-07), so the end does not depend on BACK; BACK is checked as a button of its own.
void RecordUntilEnd(SDL_Gamepad *gamepad)
{
    Uint64 start = SDL_GetTicks();
    while (SDL_GetTicks() - start < WAIT_FOR_END_MILLISECONDS) {
        RecordXidReport();
        SDL_Event event;
        while (SDL_PollEvent(&event))
            Record(event);
        if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_START) && SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_NORTH))
            return;
        SDL_Delay(2);
    }
    std::printf("pad_input: START and Y did not come within %llu s\n", static_cast<unsigned long long>(WAIT_FOR_END_MILLISECONDS / 1000));
}

// --- The checks

void CheckButton(SDL_GamepadButton button)
{
    char detail[64];
    std::snprintf(detail, sizeof(detail), "%d down, %d up", seen.presses[button], seen.releases[button]);
    char what[64];
    std::snprintf(what, sizeof(what), "button %s", SDL_GetGamepadStringForButton(button));
    Check(seen.presses[button] > 0 && seen.releases[button] > 0, what, detail);
}

void CheckStick(const char *what, SDL_GamepadAxis axis, bool positive)
{
    int reached = positive ? seen.highest[axis] : seen.lowest[axis];
    char detail[64];
    std::snprintf(detail, sizeof(detail), "reached %d, ended at %d", reached, seen.last[axis]);
    Check((positive ? reached >= FULL : reached <= -FULL) && std::abs(seen.last[axis]) < CENTRED, what, detail);
}

void CheckAll()
{
    for (SDL_GamepadButton button : {SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH,
                                     SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK, SDL_GAMEPAD_BUTTON_DPAD_UP,
                                     SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_BACK})
        CheckButton(button);
    char detail[64];
    std::snprintf(detail, sizeof(detail), "pressure %d", seen.highestPressure[BLACK_PRESSURE]);
    Check(seen.highestPressure[BLACK_PRESSURE] >= FULL, "black button", detail);
    std::snprintf(detail, sizeof(detail), "pressure %d", seen.highestPressure[WHITE_PRESSURE]);
    Check(seen.highestPressure[WHITE_PRESSURE] >= FULL, "white button", detail);
    CheckStick("left stick right", SDL_GAMEPAD_AXIS_LEFTX, true);
    CheckStick("left stick up (SDL's y negative)", SDL_GAMEPAD_AXIS_LEFTY, false);
    CheckStick("right stick left", SDL_GAMEPAD_AXIS_RIGHTX, false);
    CheckStick("right stick down (SDL's y positive)", SDL_GAMEPAD_AXIS_RIGHTY, true);
    int leftTrigger = seen.highest[SDL_GAMEPAD_AXIS_LEFT_TRIGGER];
    std::snprintf(detail, sizeof(detail), "reached %d, ended at %d", leftTrigger, seen.last[SDL_GAMEPAD_AXIS_LEFT_TRIGGER]);
    Check(leftTrigger > 14000 && leftTrigger < 19000 && seen.last[SDL_GAMEPAD_AXIS_LEFT_TRIGGER] < CENTRED, "left trigger half way", detail);
    std::snprintf(detail, sizeof(detail), "reached %d, ended at %d", seen.highest[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER], seen.last[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER]);
    Check(seen.highest[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] >= FULL && seen.last[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] < CENTRED, "right trigger fully", detail);
}

}  // namespace

int main(int, char **)
{
    status::Start("pad_input", 2);
    status::Begin("waiting for a gamepad");
    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        Check(false, "SDL_Init", SDL_GetError());
        std::printf("pad_input: done, %d passed, %d failed\n", passed, failed);
        status::Finish();
        return 1;
    }
    SDL_Gamepad *gamepad = WaitForGamepad();
    if (gamepad == nullptr) {
        Check(false, "a gamepad", "none came within 60 s");
    } else {
        std::printf("pad_input: ready: %s on port %d\n", SDL_GetGamepadName(gamepad), SDL_GetGamepadPlayerIndex(gamepad) + 1);
        status::Begin("press every control, then START and Y together");
        RecordUntilEnd(gamepad);
        CheckAll();
        SDL_CloseGamepad(gamepad);
    }
    std::printf("pad_input: done, %d passed, %d failed\n", passed, failed);
    status::Finish();
    SDL_Quit();
    for (;;)
        SDL_Delay(1000);
}
