// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of <xodk/console/settings.hpp>: the console's language, region, TV standard, locale name and time zone.
// Each function calls its C++ twin.

#pragma once

#include <stdint.h>

#ifndef __cplusplus
#include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum xodk_console_language {
    XODK_CONSOLE_LANGUAGE_UNKNOWN = 0,
    XODK_CONSOLE_LANGUAGE_ENGLISH = 1,
    XODK_CONSOLE_LANGUAGE_JAPANESE = 2,
    XODK_CONSOLE_LANGUAGE_GERMAN = 3,
    XODK_CONSOLE_LANGUAGE_FRENCH = 4,
    XODK_CONSOLE_LANGUAGE_SPANISH = 5,
    XODK_CONSOLE_LANGUAGE_ITALIAN = 6,
    XODK_CONSOLE_LANGUAGE_KOREAN = 7,
    XODK_CONSOLE_LANGUAGE_TRADITIONAL_CHINESE = 8,
    XODK_CONSOLE_LANGUAGE_PORTUGUESE = 9,
} xodk_console_language;

typedef enum xodk_console_game_region {
    XODK_CONSOLE_GAME_REGION_UNKNOWN = 0,
    XODK_CONSOLE_GAME_REGION_NORTH_AMERICA = 0x00000001,
    XODK_CONSOLE_GAME_REGION_JAPAN = 0x00000002,
    XODK_CONSOLE_GAME_REGION_REST_OF_WORLD = 0x00000004,
    XODK_CONSOLE_GAME_REGION_MANUFACTURING = (int)0x80000000u,
} xodk_console_game_region;

typedef enum xodk_console_tv_standard {
    XODK_CONSOLE_TV_STANDARD_UNKNOWN = 0,
    XODK_CONSOLE_TV_STANDARD_NTSC_M = 0x00400100,
    XODK_CONSOLE_TV_STANDARD_NTSC_J = 0x00400200,
    XODK_CONSOLE_TV_STANDARD_PAL_I = 0x00800300,
    XODK_CONSOLE_TV_STANDARD_PAL_M = 0x00400400,
} xodk_console_tv_standard;

#define XODK_CONSOLE_TIME_ZONE_NAME_CHARACTERS 4

// The time zone the dashboard set (xodk::console::settings::TimeZone).
typedef struct xodk_console_time_zone {
    char standard_name[XODK_CONSOLE_TIME_ZONE_NAME_CHARACTERS + 1];
    char daylight_name[XODK_CONSOLE_TIME_ZONE_NAME_CHARACTERS + 1];
    int32_t standard_offset_minutes;
    int32_t daylight_offset_minutes;
    bool daylight_saving;
} xodk_console_time_zone;

xodk_console_language xodk_console_get_language(void);
xodk_console_game_region xodk_console_get_game_region(void);
xodk_console_tv_standard xodk_console_get_tv_standard(void);
const char *xodk_console_get_locale_name(void);
const char *xodk_console_describe_language(xodk_console_language language);
const char *xodk_console_describe_game_region(xodk_console_game_region region);
const char *xodk_console_describe_tv_standard(xodk_console_tv_standard standard);
// False, leaving zone as it was, when the EEPROM cannot be read.
bool xodk_console_get_time_zone(xodk_console_time_zone *zone);

// The dashboard's audio settings (xodk::console::settings::AudioSettings).
typedef enum xodk_console_speaker_setting {
    XODK_CONSOLE_SPEAKERS_STEREO = 0,
    XODK_CONSOLE_SPEAKERS_MONO = 1,
    XODK_CONSOLE_SPEAKERS_SURROUND = 2,
} xodk_console_speaker_setting;

typedef struct xodk_console_audio_settings {
    xodk_console_speaker_setting speakers;
    bool dolby_digital;
    bool dts;
} xodk_console_audio_settings;

xodk_console_audio_settings xodk_console_get_audio_settings(void);

#ifdef __cplusplus
}
#endif
