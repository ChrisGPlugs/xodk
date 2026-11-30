// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2016 Matt Borgerson
// SPDX-FileCopyrightText: 2017-2020 Jannik Vogel
// SPDX-FileCopyrightText: 2019 Stefan Schmidt
// SPDX-FileCopyrightText: 2019 Lucas Eriksson
// SPDX-FileCopyrightText: 2026 XODK contributors

// Hello: sets a video mode and prints a line on the debug screen every two seconds.

#include <chrono>
#include <xodk.hpp>
#include <thread>

using namespace xodk;

int main()
{
    if (!graphics::video::SetMode(640, 480, 32, graphics::video::DEFAULT_REFRESH_HZ))
        return 1;
    for (;;) {
        debug::screen::Print("Hello XODK!\n");
        std::this_thread::sleep_for(std::chrono::seconds(2));
    }
}
