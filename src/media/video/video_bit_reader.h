// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The bits of one unit of an MPEG video stream (a sequence header, or a picture and its slices), read most significant
// bit first (ISO/IEC 11172-2 §2.2.5). The unit's bytes are in memory with zero bytes after them, so a read never
// checks where it is: past the end it reads zeros, which the decoder takes for a start code's prefix and stops.

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace xodk::media::video {

// The zero bytes a unit must be followed by: a peek reads 4 bytes from the byte it is in.
inline constexpr size_t BIT_READER_PADDING = 8;

class BitReader {
public:
    BitReader() = default;

    // Reads the size bytes at bytes, which BIT_READER_PADDING zero bytes follow.
    BitReader(const uint8_t *bytes, size_t size) : bytes(bytes), position(0), size(static_cast<uint32_t>(size)) {}

    // The next 32 bits, the first of them in the top bit; at least 25 of them are the stream's (the rest are zero).
    [[nodiscard]] uint32_t PeekWord() const
    {
        uint32_t word;
        std::memcpy(&word, bytes + (position >> 3), sizeof(word));
        return __builtin_bswap32(word) << (position & 7);
    }

    // The next count bits (1 to 25) as a number.
    [[nodiscard]] uint32_t Peek(uint32_t count) const
    {
        return PeekWord() >> (32 - count);
    }

    void Skip(uint32_t count)
    {
        position += count;
    }

    // Reads count bits (1 to 25).
    uint32_t Read(uint32_t count)
    {
        uint32_t value = Peek(count);
        position += count;
        return value;
    }

    bool ReadBit()
    {
        return Read(1) != 0;
    }

    // Moves to the next byte boundary (where it is when it is on one).
    void AlignToByte()
    {
        position = (position + 7) & ~7u;
    }

    // Moves past the next start code (00 00 01 xx, on a byte boundary) and returns its last byte, or -1 when the unit
    // has no more of them (the reader is then at its end).
    int NextStartCode()
    {
        AlignToByte();
        for (uint32_t index = position >> 3; index + 4 <= size; index++) {
            if (bytes[index] == 0 && bytes[index + 1] == 0 && bytes[index + 2] == 1) {
                position = (index + 4) << 3;
                return bytes[index + 3];
            }
        }
        position = size << 3;
        return -1;
    }

    // Whether the next count bits (1 to 25) are not all zero: a run of 23 zero bits begins a start code.
    [[nodiscard]] bool PeekNonZero(uint32_t count) const
    {
        return Peek(count) != 0;
    }

    [[nodiscard]] uint32_t GetPosition() const
    {
        return position;
    }

    void SetPosition(uint32_t bitPosition)
    {
        position = bitPosition;
    }

private:
    const uint8_t *bytes = nullptr;
    uint32_t position = 0;  // in bits
    uint32_t size = 0;      // in bytes
};

}  // namespace xodk::media::video
