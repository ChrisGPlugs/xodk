// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2023 Ryan Wendland
// SPDX-FileCopyrightText: 2025 Stefan Schmidt
// SPDX-FileCopyrightText: 2026 XODK contributors

// The time zone from the console's settings (the EEPROM the dashboard writes): its bias, its daylight saving rule and
// whether daylight saving is in effect now, and conversions between file times and calendar times.

#include "runtime/win32/win32.h"

#include <cassert>
#include <cstdint>
#include <cstring>
#include "runtime/kernel/kernel.h"
#include <windows.h>

using xodk::runtime::win32::SetLastErrorFromStatus;

namespace {

// A daylight saving transition as the EEPROM stores it: the day-th dayOfWeek of month (5: the last one), at hour local
// time. A month of 0 means the zone has no daylight saving.
struct EepromTransition {
    uint8_t month;
    uint8_t day;
    uint8_t dayOfWeek;
    uint8_t hour;
};

static_assert(sizeof(EepromTransition) == 4);

// The EEPROM keeps four characters of each zone name.
constexpr size_t ZONE_NAME_CHARACTERS = 4;

constexpr int64_t TICKS_PER_MINUTE = 60LL * 10000000LL;
constexpr LONG MINUTES_PER_DAY = 24 * 60;
// A month counted as 31 days: enough to order two dates, which is all the minutes below are used for.
constexpr LONG MINUTES_PER_MONTH = 31 * MINUTES_PER_DAY;

// Reads one EEPROM setting into value; false with the last error set when it cannot be read.
template <typename Value>
bool ReadSetting(ULONG setting, Value *value)
{
    ULONG type;
    NTSTATUS status = ExQueryNonVolatileSetting(setting, &type, value, sizeof(*value), nullptr);
    if (!NT_SUCCESS(status)) {
        SetLastErrorFromStatus(status);
        return false;
    }
    return true;
}

bool IsLeapYear(int year)
{
    return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

// The day of the week (0 Sunday to 6 Saturday) of a date: Keith's method.
int DayOfWeek(int year, int month, int day)
{
    if (month < 3) {
        day += year;
        year--;
    } else {
        day += year - 2;
    }
    return (day + 23 * month / 9 + 4 + year / 4 - year / 100 + year / 400) % 7;
}

int DaysInMonth(int year, int month)
{
    static constexpr int DAYS[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    assert(month >= 1 && month <= 12);
    if (month == 2 && IsLeapYear(year))
        return 29;
    return DAYS[month - 1];
}

// The day of the month a transition falls on in year: the 2nd Wednesday of November 2023 is the 8th.
int DayOfTransition(int year, const EepromTransition &transition)
{
    int firstWeekday = DayOfWeek(year, transition.month, 1);
    int day = 1 + (transition.dayOfWeek - firstWeekday + 7) % 7;
    day += (transition.day - 1) * 7;
    int daysInMonth = DaysInMonth(year, transition.month);
    while (day > daysInMonth)
        day -= 7;
    return day;
}

bool IsValid(const EepromTransition &transition)
{
    return transition.month <= 12 && transition.dayOfWeek <= 6 && transition.hour <= 23;
}

// The Win32 form of a transition: a month, the day-th dayOfWeek, and the hour.
void FillTransition(SYSTEMTIME &date, const EepromTransition &transition)
{
    date.wMonth = transition.month;
    date.wDayOfWeek = transition.dayOfWeek;
    date.wDay = transition.day;
    date.wHour = transition.hour;
}

}  // namespace

extern "C" DWORD GetTimeZoneInformation(LPTIME_ZONE_INFORMATION zone)
{
    assert(zone != nullptr);
    memset(zone, 0, sizeof(*zone));

    LONG bias;
    if (!ReadSetting(XC_TIMEZONE_BIAS, &bias))
        return TIME_ZONE_ID_INVALID;
    zone->Bias = bias;
    LONG flags;
    if (!ReadSetting(XC_MISC, &flags))
        return TIME_ZONE_ID_INVALID;
    if ((flags & XC_MISC_FLAG_DISABLE_DST) != 0)
        return TIME_ZONE_ID_UNKNOWN;

    EepromTransition daylightStart;
    EepromTransition daylightEnd;
    LONG daylightBias;
    LONG standardBias;
    char daylightName[ZONE_NAME_CHARACTERS];
    char standardName[ZONE_NAME_CHARACTERS];
    if (!ReadSetting(XC_TZ_DLT_DATE, &daylightStart) || !ReadSetting(XC_TZ_STD_DATE, &daylightEnd) || !ReadSetting(XC_TZ_DLT_BIAS, &daylightBias)
        || !ReadSetting(XC_TZ_STD_BIAS, &standardBias) || !ReadSetting(XC_TZ_DLT_NAME, &daylightName) || !ReadSetting(XC_TZ_STD_NAME, &standardName))
        return TIME_ZONE_ID_INVALID;
    if (!IsValid(daylightStart) || !IsValid(daylightEnd))
        return TIME_ZONE_ID_INVALID;
    for (size_t index = 0; index < ZONE_NAME_CHARACTERS; index++) {
        zone->StandardName[index] = standardName[index];
        zone->DaylightName[index] = daylightName[index];
    }
    if (daylightStart.month == 0 || daylightEnd.month == 0)
        return TIME_ZONE_ID_UNKNOWN;
    FillTransition(zone->DaylightDate, daylightStart);
    FillTransition(zone->StandardDate, daylightEnd);
    zone->DaylightBias = daylightBias;
    zone->StandardBias = standardBias;

    // Whether now is between this year's two transitions.
    LARGE_INTEGER now;
    KeQuerySystemTime(&now);
    TIME_FIELDS today;
    RtlTimeToTimeFields(&now, &today);
    int startDay = DayOfTransition(today.Year, daylightStart);
    int endDay = DayOfTransition(today.Year, daylightEnd);
    // Daylight saving across the new year (October to February): the months after the new year count as 13, 14, ...
    LONG todayMonth = today.Month;
    LONG endMonth = daylightEnd.month;
    if (endMonth < daylightStart.month) {
        if (todayMonth <= endMonth)
            todayMonth += 12;
        endMonth += 12;
    }
    // Transitions happen in local time, so each gets the bias in effect before it.
    LONG nowMinutes = todayMonth * MINUTES_PER_MONTH + today.Day * MINUTES_PER_DAY + today.Hour * 60 + today.Minute;
    LONG startMinutes = daylightStart.month * MINUTES_PER_MONTH + startDay * MINUTES_PER_DAY + daylightStart.hour * 60 + bias + standardBias;
    LONG endMinutes = endMonth * MINUTES_PER_MONTH + endDay * MINUTES_PER_DAY + daylightEnd.hour * 60 + bias + daylightBias;
    if (nowMinutes >= startMinutes && nowMinutes < endMinutes)
        return TIME_ZONE_ID_DAYLIGHT;
    return TIME_ZONE_ID_STANDARD;
}

extern "C" BOOL FileTimeToSystemTime(const FILETIME *fileTime, LPSYSTEMTIME systemTime)
{
    if (fileTime == nullptr || systemTime == nullptr) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    LARGE_INTEGER time;
    time.LowPart = fileTime->dwLowDateTime;
    time.HighPart = fileTime->dwHighDateTime;
    if (time.QuadPart < 0) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    TIME_FIELDS fields;
    RtlTimeToTimeFields(&time, &fields);
    systemTime->wYear = fields.Year;
    systemTime->wMonth = fields.Month;
    systemTime->wDay = fields.Day;
    systemTime->wDayOfWeek = fields.Weekday;
    systemTime->wHour = fields.Hour;
    systemTime->wMinute = fields.Minute;
    systemTime->wSecond = fields.Second;
    systemTime->wMilliseconds = fields.Milliseconds;
    return TRUE;
}

extern "C" BOOL SystemTimeToFileTime(const SYSTEMTIME *systemTime, LPFILETIME fileTime)
{
    if (systemTime == nullptr || fileTime == nullptr) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    TIME_FIELDS fields;
    fields.Year = systemTime->wYear;
    fields.Month = systemTime->wMonth;
    fields.Day = systemTime->wDay;
    fields.Hour = systemTime->wHour;
    fields.Minute = systemTime->wMinute;
    fields.Second = systemTime->wSecond;
    fields.Milliseconds = systemTime->wMilliseconds;
    LARGE_INTEGER time;
    if (!RtlTimeFieldsToTime(&fields, &time)) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    fileTime->dwLowDateTime = time.LowPart;
    fileTime->dwHighDateTime = time.HighPart;
    return TRUE;
}

// Applies the zone's bias only, without daylight saving, as Windows does.
extern "C" BOOL FileTimeToLocalFileTime(const FILETIME *fileTime, LPFILETIME localFileTime)
{
    if (fileTime == nullptr || localFileTime == nullptr) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    TIME_ZONE_INFORMATION zone;
    GetTimeZoneInformation(&zone);
    LARGE_INTEGER time;
    time.LowPart = fileTime->dwLowDateTime;
    time.HighPart = fileTime->dwHighDateTime;
    time.QuadPart -= zone.Bias * TICKS_PER_MINUTE;
    localFileTime->dwLowDateTime = time.LowPart;
    localFileTime->dwHighDateTime = time.HighPart;
    return TRUE;
}
