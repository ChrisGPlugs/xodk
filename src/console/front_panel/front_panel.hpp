// SPDX-License-Identifier: CC0-1.0
// SPDX-FileCopyrightText: Lucas Eriksson
// SPDX-FileCopyrightText: 2026 XODK contributors

// The front panel's LED ring (the power button's light), driven through the system management controller. The C API is
// <xodk/console/front_panel.h>. The LED's behaviour is described at https://xboxdevwiki.net/LED.

#pragma once

#include <cstdint>

namespace xodk::console::front_panel {

// A colour of the LED for one step of its cycle: the red and green halves of the LED on or off.
enum class LedColor : uint8_t {
    OFF = 0x00,
    GREEN = 0x01,
    RED = 0x10,
    ORANGE = 0x11,
};

// Makes the LED cycle through four colours, one step each quarter of its period.
[[nodiscard]] bool SetLed(LedColor step1, LedColor step2, LedColor step3, LedColor step4);

// Gives the LED back to the system (green, or what an error or the tray calls for).
[[nodiscard]] bool ResetLed();

}  // namespace xodk::console::front_panel
