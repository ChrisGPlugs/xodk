// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// What SDL's haptic driver (src/engines/sdl3/haptic) needs from the joystick driver: the joysticks with rumble motors
// (game controllers: pads, wheels, arcade sticks), by SDL instance ID. And what the on-screen keyboard and the message
// box (video/) need.

#pragma once

#include <../src/SDL_internal.h>

namespace xodk::input::sdl {

// The announced joysticks that can rumble, and the index-th of them (0 when there is none).
[[nodiscard]] int CountRumbleJoysticks();
[[nodiscard]] SDL_JoystickID RumbleJoystickAt(int index);

// Whether instanceId is an announced joystick of this driver that can rumble.
[[nodiscard]] bool CanRumble(SDL_JoystickID instanceId);

// The joystick's name, or null when instanceId is not one of this driver's.
[[nodiscard]] const char *NameOf(SDL_JoystickID instanceId);

// What reads the pads itself, holding the game controllers' reports back from SDL's joysticks.
enum class ReportHolder : uint8_t { SCREEN_KEYBOARD, MESSAGE_BOX };

// Holds the game controllers' input reports back from SDL's joysticks while holder reads the pads itself, so no report
// reaches both: the joysticks keep their state until every holder lets go. Then each joystick takes the pad's state as it
// is: a button the joystick has down that is up now is let go, and a control held now that the joystick has up (pressed
// while the holder read the pads, such as the press that answered a message box) stays up for SDL until it is let go,
// so the holder's input never reaches the title as a press.
void HoldGameControllerReports(ReportHolder holder, bool hold);

}  // namespace xodk::input::sdl
