// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2025 Ryan Wendland
// SPDX-FileCopyrightText: 2026 XODK contributors

// SDL's wall clock: the system time as a file time, calendar dates in UTC or in the console's time zone, and the date
// and time formats of the console's locale (xodk::console::settings).

extern "C" {
#include "SDL_internal.h"
#include <../src/time/SDL_time_c.h>
}

#include <cstring>
#include <initializer_list>
#include <xodk/console/settings.hpp>
#include <windows.h>

#ifdef SDL_TIME_XODK

// The console keeps no date or time format of its own, so they follow its locale: month first and a 12-hour clock in
// the United States; year first in Japan, Korea, Taiwan and French Canada; day first elsewhere. Korea, Taiwan and
// Mexico use a 12-hour clock, the others a 24-hour one.
extern "C" void SDL_GetSystemTimeLocalePreferences(SDL_DateFormat *dateFormat, SDL_TimeFormat *timeFormat)
{
    const char *locale = xodk::console::settings::GetLocaleName();
    auto isOneOf = [locale](std::initializer_list<const char *> names) {
        for (const char *name : names) {
            if (std::strcmp(locale, name) == 0)
                return true;
        }
        return false;
    };
    SDL_DateFormat date = SDL_DATE_FORMAT_DDMMYYYY;
    if (isOneOf({"en_US"}))
        date = SDL_DATE_FORMAT_MMDDYYYY;
    else if (isOneOf({"ja_JP", "ko_KR", "zh_TW", "fr_CA"}))
        date = SDL_DATE_FORMAT_YYYYMMDD;
    SDL_TimeFormat time = isOneOf({"en_US", "ko_KR", "zh_TW", "es_MX"}) ? SDL_TIME_FORMAT_12HR : SDL_TIME_FORMAT_24HR;
    if (dateFormat != nullptr)
        *dateFormat = date;
    if (timeFormat != nullptr)
        *timeFormat = time;
}

extern "C" bool SDL_GetCurrentTime(SDL_Time *ticks)
{
    if (ticks == nullptr)
        return SDL_InvalidParamError("ticks");
    FILETIME now;
    GetSystemTimePreciseAsFileTime(&now);
    *ticks = SDL_TimeFromWindows(now.dwLowDateTime, now.dwHighDateTime);
    return true;
}

extern "C" bool SDL_TimeToDateTime(SDL_Time ticks, SDL_DateTime *dateTime, bool localTime)
{
    if (dateTime == nullptr)
        return SDL_InvalidParamError("dt");
    dateTime->utc_offset = 0;
    if (localTime) {
        // The offset in seconds: the zone's bias, less the standard or daylight bias in effect.
        TIME_ZONE_INFORMATION zone;
        DWORD zoneState = GetTimeZoneInformation(&zone);
        int offsetMinutes = -zone.Bias;
        if (zoneState == TIME_ZONE_ID_STANDARD)
            offsetMinutes -= zone.StandardBias;
        else if (zoneState == TIME_ZONE_ID_DAYLIGHT)
            offsetMinutes -= zone.DaylightBias;
        dateTime->utc_offset = offsetMinutes * 60;
        ticks += SDL_NS_PER_SECOND * dateTime->utc_offset;
    }
    // The calendar is taken at the whole second at or before ticks (dates before 1970 are negative), and the
    // nanoseconds counted from it.
    int nanoseconds = static_cast<int>(ticks % SDL_NS_PER_SECOND);
    if (nanoseconds < 0)
        nanoseconds += SDL_NS_PER_SECOND;
    ticks -= nanoseconds;
    Uint32 low;
    Uint32 high;
    SDL_TimeToWindows(ticks, &low, &high);
    FILETIME fileTime;
    fileTime.dwLowDateTime = low;
    fileTime.dwHighDateTime = high;
    SYSTEMTIME calendar;
    FileTimeToSystemTime(&fileTime, &calendar);
    dateTime->year = calendar.wYear;
    dateTime->month = calendar.wMonth;
    dateTime->day = calendar.wDay;
    dateTime->hour = calendar.wHour;
    dateTime->minute = calendar.wMinute;
    dateTime->second = calendar.wSecond;
    dateTime->nanosecond = nanoseconds;
    dateTime->day_of_week = calendar.wDayOfWeek;
    return true;
}

#endif  // SDL_TIME_XODK
