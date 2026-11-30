// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The nForce MCPX ethernet controller's registers (at NIC_REGISTERS) and descriptor flags that the NIC driver uses,
// with the values the hardware takes.

#pragma once

#include <cstdint>

namespace xodk::network::nic {

inline constexpr uintptr_t NIC_REGISTERS = 0xFEF00000;

// --- Register offsets

inline constexpr uint32_t REGISTER_INTERRUPT_STATUS = 0x000;
inline constexpr uint32_t REGISTER_INTERRUPT_MASK = 0x004;
inline constexpr uint32_t REGISTER_POLLING_CONTROL = 0x008;
inline constexpr uint32_t REGISTER_DUPLEX_MODE = 0x080;
inline constexpr uint32_t REGISTER_TRANSMITTER_CONTROL = 0x084;
inline constexpr uint32_t REGISTER_TRANSMITTER_STATUS = 0x088;
inline constexpr uint32_t REGISTER_PACKET_FILTER = 0x08C;
inline constexpr uint32_t REGISTER_OFFLOAD_CONFIGURATION = 0x090;
inline constexpr uint32_t REGISTER_RECEIVER_CONTROL = 0x094;
inline constexpr uint32_t REGISTER_RECEIVER_STATUS = 0x098;
inline constexpr uint32_t REGISTER_SLOT_TIME = 0x09C;
inline constexpr uint32_t REGISTER_TRANSMIT_DEFERRAL = 0x0A0;
inline constexpr uint32_t REGISTER_RECEIVE_DEFERRAL = 0x0A4;
inline constexpr uint32_t REGISTER_MAC_ADDRESS_LOW = 0x0A8;
inline constexpr uint32_t REGISTER_MAC_ADDRESS_HIGH = 0x0AC;
inline constexpr uint32_t REGISTER_MULTICAST_ADDRESS_LOW = 0x0B0;
inline constexpr uint32_t REGISTER_MULTICAST_ADDRESS_HIGH = 0x0B4;
inline constexpr uint32_t REGISTER_MULTICAST_MASK_LOW = 0x0B8;
inline constexpr uint32_t REGISTER_MULTICAST_MASK_HIGH = 0x0BC;
inline constexpr uint32_t REGISTER_TRANSMIT_RING_ADDRESS = 0x100;
inline constexpr uint32_t REGISTER_RECEIVE_RING_ADDRESS = 0x104;
inline constexpr uint32_t REGISTER_RING_SIZES = 0x108;
inline constexpr uint32_t REGISTER_TRANSMIT_POLL = 0x10C;
inline constexpr uint32_t REGISTER_LINK_SPEED = 0x110;
inline constexpr uint32_t REGISTER_TRANSMIT_WATERMARK = 0x13C;
inline constexpr uint32_t REGISTER_RECEIVE_WATERMARK = 0x140;
inline constexpr uint32_t REGISTER_TRANSFER_CONTROL = 0x144;
inline constexpr uint32_t REGISTER_MII_STATUS = 0x180;
inline constexpr uint32_t REGISTER_MII_MASK = 0x184;
inline constexpr uint32_t REGISTER_ADAPTER_CONTROL = 0x188;
inline constexpr uint32_t REGISTER_MII_SPEED = 0x18C;
inline constexpr uint32_t REGISTER_WAKE_UP_FLAGS = 0x200;

// --- Interrupt status and mask bits

inline constexpr uint32_t INTERRUPT_RECEIVE_ERROR = 0x0001;
inline constexpr uint32_t INTERRUPT_RECEIVE = 0x0002;
inline constexpr uint32_t INTERRUPT_RECEIVE_NO_BUFFER = 0x0004;
inline constexpr uint32_t INTERRUPT_TRANSMIT_ERROR = 0x0008;
inline constexpr uint32_t INTERRUPT_TRANSMIT_DONE = 0x0010;
inline constexpr uint32_t INTERRUPT_LINK = 0x0040;
inline constexpr uint32_t INTERRUPT_RECEIVE_FORCED = 0x0080;
inline constexpr uint32_t INTERRUPT_TRANSMIT_FORCED = 0x0100;
inline constexpr uint32_t INTERRUPT_ALL = 0x01FF;
inline constexpr uint32_t INTERRUPT_RECEIVE_ANY =
    INTERRUPT_RECEIVE_ERROR | INTERRUPT_RECEIVE | INTERRUPT_RECEIVE_NO_BUFFER | INTERRUPT_RECEIVE_FORCED;
inline constexpr uint32_t INTERRUPT_TRANSMIT_ANY = INTERRUPT_TRANSMIT_ERROR | INTERRUPT_TRANSMIT_DONE | INTERRUPT_TRANSMIT_FORCED;
// The interrupts the driver takes: transfers, missing receive buffers and link changes.
inline constexpr uint32_t INTERRUPTS_ENABLED = INTERRUPT_RECEIVE_ANY | INTERRUPT_TRANSMIT_ERROR | INTERRUPT_TRANSMIT_DONE | INTERRUPT_LINK;

// --- Register values

inline constexpr uint32_t TRANSMITTER_START = 0x01;
inline constexpr uint32_t TRANSMITTER_BUSY = 0x01;
inline constexpr uint32_t RECEIVER_START = 0x01;
inline constexpr uint32_t RECEIVER_BUSY = 0x01;

// The transfer control register: kick the transmitter, fetch receive descriptors, stop DMA (and whether it is idle),
// reset.
inline constexpr uint32_t TRANSFER_KICK = 0x0001;
inline constexpr uint32_t TRANSFER_GET = 0x0002;
inline constexpr uint32_t TRANSFER_DISABLE = 0x0004;
inline constexpr uint32_t TRANSFER_IDLE = 0x0008;
inline constexpr uint32_t TRANSFER_RESET = 0x0010;

inline constexpr uint32_t DUPLEX_MODE_FORCE_HALF = 0x003B0F3E;
inline constexpr uint32_t DUPLEX_MODE_HALF = 0x00000002;

inline constexpr uint32_t LINK_SPEED_FORCE = 0x10000;
inline constexpr uint32_t LINK_SPEED_10MBPS = 1000;
inline constexpr uint32_t LINK_SPEED_100MBPS = 100;

inline constexpr uint32_t MULTICAST_MASK_LOW_NONE = 0xFFFFFFFF;
inline constexpr uint32_t MULTICAST_MASK_HIGH_NONE = 0xFFFF;
inline constexpr uint32_t OFFLOAD_NORMAL = 0x5EE;
inline constexpr uint32_t PACKET_FILTER_OWN_ADDRESS = 0x7F0020;
inline constexpr uint32_t SLOT_TIME_RANDOM_MASK = 0xFF;
inline constexpr uint32_t SLOT_TIME_10_100_FULL = 0x7F00;
inline constexpr uint32_t TRANSMIT_DEFERRAL_10_100 = 0x16070F;
inline constexpr uint32_t RECEIVE_DEFERRAL_DEFAULT = 0x16;
inline constexpr uint32_t WATERMARK_DEFAULT = 0x300010;

inline constexpr uint32_t RING_SIZES_RECEIVE_SHIFT = 16;

inline constexpr uint32_t ADAPTER_PHY_SHIFT = 24;
inline constexpr uint32_t ADAPTER_PHY_VALID = 0x40000;
inline constexpr uint32_t ADAPTER_RUNNING = 0x100000;

inline constexpr uint32_t MII_SPEED_BIT8 = 1 << 8;
inline constexpr uint32_t MII_DELAY = 5;
inline constexpr uint32_t MII_LINK_CHANGE = 0x0008;

// --- Descriptor flags

inline constexpr uint16_t TRANSMIT_LAST_PACKET = 1 << 0;
inline constexpr uint16_t TRANSMIT_VALID = 1 << 15;

inline constexpr uint16_t RECEIVE_DESCRIPTOR_VALID = 1 << 0;
inline constexpr uint16_t RECEIVE_SUBTRACT_ONE = 1 << 2;
inline constexpr uint16_t RECEIVE_ERROR1 = 1 << 7;
inline constexpr uint16_t RECEIVE_ERROR2 = 1 << 8;
inline constexpr uint16_t RECEIVE_ERROR3 = 1 << 9;
inline constexpr uint16_t RECEIVE_ERROR4 = 1 << 10;
inline constexpr uint16_t RECEIVE_CRC_ERROR = 1 << 11;
inline constexpr uint16_t RECEIVE_OVERFLOW = 1 << 12;
inline constexpr uint16_t RECEIVE_AVAILABLE = 1 << 15;
// A frame with one of these errors is dropped (a framing error alone is not).
inline constexpr uint16_t RECEIVE_ERRORS =
    RECEIVE_ERROR1 | RECEIVE_ERROR2 | RECEIVE_ERROR3 | RECEIVE_ERROR4 | RECEIVE_CRC_ERROR | RECEIVE_OVERFLOW;

}  // namespace xodk::network::nic
