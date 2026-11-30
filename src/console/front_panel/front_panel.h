// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of <xodk/console/front_panel.hpp>: the front panel's LED. Each function calls its C++ twin.

#pragma once

#ifndef __cplusplus
#include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum xodk_console_led_color {
    XODK_CONSOLE_LED_COLOR_OFF = 0x00,
    XODK_CONSOLE_LED_COLOR_GREEN = 0x01,
    XODK_CONSOLE_LED_COLOR_RED = 0x10,
    XODK_CONSOLE_LED_COLOR_ORANGE = 0x11,
} xodk_console_led_color;

bool xodk_console_set_led(xodk_console_led_color step1, xodk_console_led_color step2, xodk_console_led_color step3, xodk_console_led_color step4);
bool xodk_console_reset_led(void);

#ifdef __cplusplus
}
#endif
