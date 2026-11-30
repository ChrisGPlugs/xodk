// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The program of a session without symbols: cppdbg needs one, and gdb takes the architecture (i386) from it. An ELF
// header and nothing else: 32-bit, little-endian, an executable for the 80386, no sections, no segments.

export function emptyI386Elf(): Buffer {
    const header = Buffer.alloc(52);
    header.write('\x7fELF', 0, 'latin1');
    header[4] = 1;  // 32-bit
    header[5] = 1;  // little-endian
    header[6] = 1;  // ELF version 1
    header.writeUInt16LE(2, 16);   // an executable
    header.writeUInt16LE(3, 18);   // the 80386
    header.writeUInt32LE(1, 20);   // ELF version 1
    header.writeUInt16LE(52, 40);  // the header's size
    header.writeUInt16LE(32, 42);  // a program header's size (there are none)
    header.writeUInt16LE(40, 46);  // a section header's size (there are none)
    return header;
}
