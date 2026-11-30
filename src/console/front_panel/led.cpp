// SPDX-License-Identifier: CC0-1.0
// SPDX-FileCopyrightText: Lucas Eriksson
// SPDX-FileCopyrightText: 2026 XODK contributors

// The front panel's LED, through the system management controller's registers on the SMBus: a mode register (the system
// drives the LED, or the sequence register does) and a sequence register (four steps, a green bit and a red bit each).
// See https://xboxdevwiki.net/PIC.

#include <cstdint>
#include <xodk/console/front_panel.hpp>
#include "runtime/kernel/kernel.h"

namespace xodk::console::front_panel {

namespace {

constexpr UCHAR SMC_WRITE_ADDRESS = 0x20;
constexpr UCHAR SMC_LED_MODE_REGISTER = 0x07;
constexpr UCHAR SMC_LED_SEQUENCE_REGISTER = 0x08;
constexpr ULONG LED_MODE_SYSTEM = 0x00;
constexpr ULONG LED_MODE_SEQUENCE = 0x01;

bool WriteSmcRegister(UCHAR smcRegister, ULONG value)
{
    return NT_SUCCESS(HalWriteSMBusValue(SMC_WRITE_ADDRESS, smcRegister, FALSE, value));
}

// A colour's bits in the sequence register for step (0 to 3): green in bits 0-3, red in bits 4-7, step 0 highest.
ULONG SequenceBitsOf(LedColor color, int step)
{
    return (static_cast<ULONG>(color) & 0x11) << (3 - step);
}

}  // namespace

bool SetLed(LedColor step1, LedColor step2, LedColor step3, LedColor step4)
{
    ULONG sequence = SequenceBitsOf(step1, 0) | SequenceBitsOf(step2, 1) | SequenceBitsOf(step3, 2) | SequenceBitsOf(step4, 3);
    if (!WriteSmcRegister(SMC_LED_MODE_REGISTER, LED_MODE_SEQUENCE))
        return false;
    return WriteSmcRegister(SMC_LED_SEQUENCE_REGISTER, sequence);
}

bool ResetLed()
{
    return WriteSmcRegister(SMC_LED_MODE_REGISTER, LED_MODE_SYSTEM);
}

}  // namespace xodk::console::front_panel
