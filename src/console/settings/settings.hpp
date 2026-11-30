// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The console's settings that say where and for whom it is set up: the language the user chose in the dashboard, the
// region the console was made for, its TV standard, the locale name these make ("en_US"), the time zone and the audio
// settings the dashboard set. The kernel keeps them in the EEPROM (ExQueryNonVolatileSetting); their values are described at
// https://xboxdevwiki.net/EEPROM.
// The C API is <xodk/console/settings.h>.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

namespace xodk::console::settings {

// The dashboard's language setting.
enum class Language : uint32_t {
    UNKNOWN = 0, // not set, or the EEPROM could not be read
    ENGLISH = 1,
    JAPANESE = 2,
    GERMAN = 3,
    FRENCH = 4,
    SPANISH = 5,
    ITALIAN = 6,
    KOREAN = 7,
    TRADITIONAL_CHINESE = 8,
    PORTUGUESE = 9,
};

// The region the console was made for: which titles it runs.
enum class GameRegion : uint32_t {
    UNKNOWN = 0,
    NORTH_AMERICA = 0x00000001,
    JAPAN = 0x00000002,
    REST_OF_WORLD = 0x00000004,
    MANUFACTURING = 0x80000000,
};

// The TV standard the console was made for (its AV region).
enum class TvStandard : uint32_t {
    UNKNOWN = 0,
    NTSC_M = 0x00400100, // North America
    NTSC_J = 0x00400200, // Japan
    PAL_I = 0x00800300,  // Europe, Australia
    PAL_M = 0x00400400,  // Brazil
};

// The settings, read from the EEPROM at each call; UNKNOWN when it cannot be read.
[[nodiscard]] Language GetLanguage();
[[nodiscard]] GameRegion GetGameRegion();
[[nodiscard]] TvStandard GetTvStandard();

// The locale the language and the TV standard make, as an ISO 639 language and an ISO 3166 country joined by "_".
// English is "en_GB" on a PAL console and "en_US" on the others; French and Spanish are "fr_CA" and "es_MX" on an
// NTSC-M console, "fr_FR" and "es_ES" on the others; Portuguese is "pt_BR" on an NTSC-M or PAL-M console, "pt_PT" on
// the others; the others are "ja_JP", "de_DE", "it_IT", "ko_KR" and "zh_TW". A console with no language set is English.
[[nodiscard]] const char *GetLocaleName();

// The name of a language in English ("English", "Japanese", ...; "Unknown").
[[nodiscard]] const char *DescribeLanguage(Language language);

// The name of a region ("North America", "Japan", "Rest of the world", "Manufacturing"; "Unknown") and of a TV standard
// ("NTSC-M", "NTSC-J", "PAL-I", "PAL-M"; "Unknown").
[[nodiscard]] const char *DescribeGameRegion(GameRegion region);
[[nodiscard]] const char *DescribeTvStandard(TvStandard standard);

// The characters the EEPROM keeps of a time zone's name.
inline constexpr size_t TIME_ZONE_NAME_CHARACTERS = 4;

// The time zone the dashboard set, as the EEPROM keeps it. The names are the dashboard's short ones ("PST" and "PDT"; at
// most four characters, empty when not set); the offsets are from UTC in minutes, east positive (-480 and -420 for
// Pacific time).
struct TimeZone {
    char standardName[TIME_ZONE_NAME_CHARACTERS + 1];
    char daylightName[TIME_ZONE_NAME_CHARACTERS + 1];
    int32_t standardOffsetMinutes;
    int32_t daylightOffsetMinutes;
    bool daylightSaving;  // the zone has daylight saving and the dashboard's setting leaves it on
};

// The dashboard's audio settings (EEPROM setting 9): the speakers, and whether
// the digital output may carry Dolby Digital or DTS.
enum class SpeakerSetting : uint32_t {
    STEREO = 0,
    MONO = 1,
    SURROUND = 2,
};

struct AudioSettings {
    SpeakerSetting speakers;
    bool dolbyDigital;
    bool dts;
};

// The audio settings, read from the EEPROM: stereo with neither format when they cannot be read (as a new console has
// them).
[[nodiscard]] AudioSettings GetAudioSettings();

// The time zone, read from the EEPROM; empty when it cannot be read. Whether daylight saving is in effect now is the
// C library's (localtime's tm_isdst) and SDL's (SDL_TimeToDateTime's utc_offset) to say.
[[nodiscard]] std::optional<TimeZone> GetTimeZone();

}  // namespace xodk::console::settings
