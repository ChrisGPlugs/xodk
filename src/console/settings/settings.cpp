// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The console's language, region, TV standard, time zone and audio settings from the EEPROM through the kernel
// (ExQueryNonVolatileSetting), and the locale name they make. The settings' values are described at
// https://xboxdevwiki.net/EEPROM.

#include <xodk/console/settings.hpp>
#include "runtime/kernel/kernel.h"
#include <cstring>

namespace xodk::console::settings {

namespace {

// One 32-bit EEPROM setting, or 0 when it cannot be read.
uint32_t ReadSetting(ULONG setting)
{
    ULONG type = 0;
    ULONG value = 0;
    ULONG length = 0;
    if (!NT_SUCCESS(ExQueryNonVolatileSetting(setting, &type, &value, sizeof(value), &length)))
        return 0;
    return value;
}

// An EEPROM setting of any size into value; false when it cannot be read.
template <typename Value>
bool ReadSettingInto(ULONG setting, Value *value)
{
    ULONG type = 0;
    ULONG length = 0;
    return NT_SUCCESS(ExQueryNonVolatileSetting(setting, &type, value, sizeof(*value), &length));
}

// A daylight saving transition as the EEPROM keeps it: the day-th dayOfWeek of month, at hour (a month of 0: none).
struct Transition {
    uint8_t month;
    uint8_t day;
    uint8_t dayOfWeek;
    uint8_t hour;
};

static_assert(sizeof(Transition) == 4);

// Copies a zone name of at most TIME_ZONE_NAME_CHARACTERS characters, which the EEPROM does not terminate.
void CopyZoneName(const char (&name)[TIME_ZONE_NAME_CHARACTERS], char (&copy)[TIME_ZONE_NAME_CHARACTERS + 1])
{
    std::memcpy(copy, name, TIME_ZONE_NAME_CHARACTERS);
    copy[TIME_ZONE_NAME_CHARACTERS] = '\0';
}

}  // namespace

Language GetLanguage()
{
    uint32_t value = ReadSetting(XC_LANGUAGE);
    if (value > static_cast<uint32_t>(Language::PORTUGUESE))
        return Language::UNKNOWN;
    return static_cast<Language>(value);
}

GameRegion GetGameRegion()
{
    auto region = static_cast<GameRegion>(ReadSetting(XC_FACTORY_GAME_REGION));
    switch (region) {
    case GameRegion::NORTH_AMERICA:
    case GameRegion::JAPAN:
    case GameRegion::REST_OF_WORLD:
    case GameRegion::MANUFACTURING:
        return region;
    default:
        return GameRegion::UNKNOWN;
    }
}

TvStandard GetTvStandard()
{
    auto standard = static_cast<TvStandard>(ReadSetting(XC_FACTORY_AV_REGION));
    switch (standard) {
    case TvStandard::NTSC_M:
    case TvStandard::NTSC_J:
    case TvStandard::PAL_I:
    case TvStandard::PAL_M:
        return standard;
    default:
        return TvStandard::UNKNOWN;
    }
}

const char *GetLocaleName()
{
    TvStandard standard = GetTvStandard();
    switch (GetLanguage()) {
    case Language::JAPANESE:
        return "ja_JP";
    case Language::GERMAN:
        return "de_DE";
    case Language::FRENCH:
        return standard == TvStandard::NTSC_M ? "fr_CA" : "fr_FR";
    case Language::SPANISH:
        return standard == TvStandard::NTSC_M ? "es_MX" : "es_ES";
    case Language::ITALIAN:
        return "it_IT";
    case Language::KOREAN:
        return "ko_KR";
    case Language::TRADITIONAL_CHINESE:
        return "zh_TW";
    case Language::PORTUGUESE:
        return standard == TvStandard::NTSC_M || standard == TvStandard::PAL_M ? "pt_BR" : "pt_PT";
    case Language::ENGLISH:
    case Language::UNKNOWN:
        break;
    }
    return standard == TvStandard::PAL_I ? "en_GB" : "en_US";
}

const char *DescribeLanguage(Language language)
{
    switch (language) {
    case Language::ENGLISH:
        return "English";
    case Language::JAPANESE:
        return "Japanese";
    case Language::GERMAN:
        return "German";
    case Language::FRENCH:
        return "French";
    case Language::SPANISH:
        return "Spanish";
    case Language::ITALIAN:
        return "Italian";
    case Language::KOREAN:
        return "Korean";
    case Language::TRADITIONAL_CHINESE:
        return "Traditional Chinese";
    case Language::PORTUGUESE:
        return "Portuguese";
    case Language::UNKNOWN:
        break;
    }
    return "Unknown";
}

const char *DescribeGameRegion(GameRegion region)
{
    switch (region) {
    case GameRegion::NORTH_AMERICA:
        return "North America";
    case GameRegion::JAPAN:
        return "Japan";
    case GameRegion::REST_OF_WORLD:
        return "Rest of the world";
    case GameRegion::MANUFACTURING:
        return "Manufacturing";
    case GameRegion::UNKNOWN:
        break;
    }
    return "Unknown";
}

const char *DescribeTvStandard(TvStandard standard)
{
    switch (standard) {
    case TvStandard::NTSC_M:
        return "NTSC-M";
    case TvStandard::NTSC_J:
        return "NTSC-J";
    case TvStandard::PAL_I:
        return "PAL-I";
    case TvStandard::PAL_M:
        return "PAL-M";
    case TvStandard::UNKNOWN:
        break;
    }
    return "Unknown";
}

AudioSettings GetAudioSettings()
{
    uint32_t value = ReadSetting(XC_AUDIO);
    AudioSettings settings{};
    uint32_t speakers = value & 3;
    settings.speakers = speakers <= static_cast<uint32_t>(SpeakerSetting::SURROUND) ? static_cast<SpeakerSetting>(speakers) : SpeakerSetting::STEREO;
    settings.dolbyDigital = (value & 0x00010000) != 0;
    settings.dts = (value & 0x00020000) != 0;
    return settings;
}

std::optional<TimeZone> GetTimeZone()
{
    // The biases are Win32's: UTC = local time + bias (+ the standard or daylight bias), in minutes.
    LONG bias = 0;
    LONG standardBias = 0;
    LONG daylightBias = 0;
    ULONG flags = 0;
    Transition daylightStart{};
    Transition daylightEnd{};
    char standardName[TIME_ZONE_NAME_CHARACTERS];
    char daylightName[TIME_ZONE_NAME_CHARACTERS];
    if (!ReadSettingInto(XC_TIMEZONE_BIAS, &bias) || !ReadSettingInto(XC_TZ_STD_BIAS, &standardBias) || !ReadSettingInto(XC_TZ_DLT_BIAS, &daylightBias)
        || !ReadSettingInto(XC_MISC, &flags) || !ReadSettingInto(XC_TZ_DLT_DATE, &daylightStart) || !ReadSettingInto(XC_TZ_STD_DATE, &daylightEnd)
        || !ReadSettingInto(XC_TZ_STD_NAME, &standardName) || !ReadSettingInto(XC_TZ_DLT_NAME, &daylightName))
        return std::nullopt;
    TimeZone zone{};
    CopyZoneName(standardName, zone.standardName);
    CopyZoneName(daylightName, zone.daylightName);
    zone.standardOffsetMinutes = -(bias + standardBias);
    zone.daylightOffsetMinutes = -(bias + daylightBias);
    zone.daylightSaving = (flags & XC_MISC_FLAG_DISABLE_DST) == 0 && daylightStart.month != 0 && daylightEnd.month != 0;
    return zone;
}

}  // namespace xodk::console::settings
