// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2019-2025 Stefan Schmidt
// SPDX-FileCopyrightText: 2019 Samuel Cuella
// SPDX-FileCopyrightText: 2020 Jannik Vogel
// SPDX-FileCopyrightText: 2023 Ryan Wendland
// SPDX-FileCopyrightText: 2026 XODK contributors

// The clocks: the performance counter (the processor's time-stamp counter, at the processor's measured clock), the
// system time in UTC and local time, the millisecond tick count, and the multimedia timer's time.

#include <cassert>
#include <cstdint>
#include <intrin.h>
#include <mmsystem.h>
#include "runtime/kernel/kernel.h"
#include <windows.h>

namespace {

// --- The performance counter's frequency

// The retail console's processor clock, used when the processor's clock multiplier is not one known below.
constexpr int64_t DEFAULT_PROCESSOR_HZ = 733333333;

// The processor's EBL_CR_POWERON register: bits 22-27 hold the clock multiplier's strapping (Intel's Software Developer's
// Manual, volume 4, chapter 2.22).
constexpr unsigned long POWER_ON_CONFIGURATION_REGISTER = 0x2A;

// The front-side bus clock comes from the north bridge's 16.6667 MHz crystal through its PLL; the PLL's divider and
// multiplier are in PCI configuration register 0x6C of device 0x60 (bus 0).
constexpr uint64_t CRYSTAL_MILLIHERTZ = 16666666666;
constexpr ULONG NORTH_BRIDGE_SLOT = 0x60;
constexpr ULONG BUS_CLOCK_REGISTER = 0x6C;

int64_t processorHz = DEFAULT_PROCESSOR_HZ;

// The processor's clock multiplier, in tenths, from its strapping (the mobile Pentium III's datasheet), or 0 when the
// strapping is not one listed (some Celeron processors).
uint64_t ProcessorMultiplierTenths()
{
    uint64_t strapping = (__readmsr(POWER_ON_CONFIGURATION_REGISTER) >> 22) & 0b101111;
    switch (strapping) {
    case 0b000001:
        return 30;
    case 0b000101:
        return 35;
    case 0b000010:
        return 40;
    case 0b000110:
        return 45;
    case 0b000000:
        return 50;
    case 0b000100:
        return 55;
    case 0b001011:
        return 60;
    case 0b001111:
        return 65;
    case 0b001001:
        return 70;
    case 0b001101:
        return 75;
    case 0b001010:
        return 80;
    case 0b100110:
        return 85;
    case 0b100000:
        return 90;
    case 0b100100:
        return 95;
    case 0b101011:
        return 100;
    case 0b101111:
        return 105;
    case 0b101010:
        return 130;
    case 0b101100:
        return 140;
    default:
        return 0;
    }
}

// Measures the processor's clock from the bus clock and the multiplier: an early initializer (start_up.cpp).
void MeasureProcessorClock()
{
    uint64_t multiplierTenths = ProcessorMultiplierTenths();
    if (multiplierTenths == 0)
        return;
    uint32_t busClock = 0;
    HalReadWritePCISpace(0, NORTH_BRIDGE_SLOT, BUS_CLOCK_REGISTER, &busClock, sizeof(busClock), FALSE);
    uint64_t divider = busClock & 0xFF;
    uint64_t multiplier = (busClock >> 8) & 0xFF;
    if (divider == 0 || multiplier == 0)
        return;
    uint64_t busMillihertz = CRYSTAL_MILLIHERTZ / divider * multiplier;
    processorHz = static_cast<int64_t>(busMillihertz * multiplierTenths / 10 / 1000);
}

__attribute__((section(".CRT$XXT"), used)) void (*const measureProcessorClock)() = MeasureProcessorClock;

// --- System time

void FillSystemTime(const LARGE_INTEGER &time, LPSYSTEMTIME systemTime)
{
    TIME_FIELDS fields;
    RtlTimeToTimeFields(const_cast<LARGE_INTEGER *>(&time), &fields);
    systemTime->wYear = fields.Year;
    systemTime->wMonth = fields.Month;
    systemTime->wDay = fields.Day;
    systemTime->wHour = fields.Hour;
    systemTime->wMinute = fields.Minute;
    systemTime->wSecond = fields.Second;
    systemTime->wMilliseconds = fields.Milliseconds;
    systemTime->wDayOfWeek = fields.Weekday;
}

// The minutes local time is behind UTC now.
LONG LocalBiasMinutes()
{
    TIME_ZONE_INFORMATION zone;
    switch (GetTimeZoneInformation(&zone)) {
    case TIME_ZONE_ID_UNKNOWN:
        return zone.Bias;
    case TIME_ZONE_ID_STANDARD:
        return zone.Bias + zone.StandardBias;
    case TIME_ZONE_ID_DAYLIGHT:
        return zone.Bias + zone.DaylightBias;
    default:
        return 0;
    }
}

constexpr int64_t TICKS_PER_MINUTE = 60LL * 10000000LL;

}  // namespace

extern "C" BOOL QueryPerformanceCounter(LARGE_INTEGER *count)
{
    assert(count != nullptr);
    count->QuadPart = static_cast<LONGLONG>(__rdtsc());
    return TRUE;
}

extern "C" BOOL QueryPerformanceFrequency(LARGE_INTEGER *frequency)
{
    assert(frequency != nullptr);
    frequency->QuadPart = processorHz;
    return TRUE;
}

extern "C" void GetSystemTime(LPSYSTEMTIME systemTime)
{
    assert(systemTime != nullptr);
    LARGE_INTEGER now;
    KeQuerySystemTime(&now);
    FillSystemTime(now, systemTime);
}

extern "C" void GetLocalTime(LPSYSTEMTIME systemTime)
{
    assert(systemTime != nullptr);
    LARGE_INTEGER now;
    KeQuerySystemTime(&now);
    now.QuadPart -= LocalBiasMinutes() * TICKS_PER_MINUTE;
    FillSystemTime(now, systemTime);
}

extern "C" void GetSystemTimePreciseAsFileTime(LPFILETIME fileTime)
{
    assert(fileTime != nullptr);
    LARGE_INTEGER now;
    KeQuerySystemTime(&now);
    fileTime->dwLowDateTime = now.LowPart;
    fileTime->dwHighDateTime = now.HighPart;
}

extern "C" void GetSystemTimeAsFileTime(LPFILETIME fileTime)
{
    GetSystemTimePreciseAsFileTime(fileTime);
}

extern "C" DWORD GetTickCount(void)
{
    return KeTickCount;
}

// The multimedia timer: the tick count, at the kernel's fixed 1 ms resolution, which a period request cannot change.
extern "C" DWORD timeGetTime()
{
    return KeTickCount;
}

extern "C" MMRESULT timeBeginPeriod(UINT)
{
    return TIMERR_NOERROR;
}

extern "C" MMRESULT timeEndPeriod(UINT)
{
    return TIMERR_NOERROR;
}
