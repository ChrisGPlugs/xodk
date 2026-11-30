// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Hello World: sets a video mode, prints one line on the screen and waits until the console is switched off.

#include <chrono>
#include <thread>
#include <xodk.hpp>

int main()
{
    if (!xodk::graphics::video::SetMode(640, 480, 32, xodk::graphics::video::DEFAULT_REFRESH_HZ))
        return 1;
    xodk::debug::screen::Print("Hello World\n");
    for (;;) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
}
