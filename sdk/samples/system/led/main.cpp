// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2018 Jannik Vogel
// SPDX-FileCopyrightText: 2019 Stefan Schmidt
// SPDX-FileCopyrightText: 2019 Lucas Eriksson
// SPDX-FileCopyrightText: 2026 XODK contributors

// LED: makes the front panel's LED cycle green, red, off, off. front_panel::ResetLed gives it back to the system.

#include <chrono>
#include <xodk.hpp>
#include <thread>

using xodk::console::front_panel::LedColor;

int main()
{
    if (!xodk::console::front_panel::SetLed(LedColor::GREEN, LedColor::RED, LedColor::OFF, LedColor::OFF))
        return 1;
    // The LED is reset when the title ends, so the title keeps running.
    for (;;)
        std::this_thread::sleep_for(std::chrono::seconds(1));
}
