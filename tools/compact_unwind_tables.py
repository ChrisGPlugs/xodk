#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 XODK contributors
"""Take the unwind tables of code the linker left out out of a linked title, in place.

usage: compact_unwind_tables.py MAIN_EXE [--verbose]

Every object puts the unwind tables of all its functions (DWARF call frame information for C++ exceptions) into one
.eh_frame section, and their language-specific data (the catch and clean-up tables) into one .gcc_except_table
section, neither a COMDAT one: lld-link's -opt:ref drops the functions nothing reaches but keeps both sections whole,
and the frame descriptions (FDEs) of the dropped functions then point at address 0. This tool:
  - drops the frame descriptions that point outside the image's code, and the language-specific data only they used;
  - merges identical common entries (CIEs, one per object) that follow each other;
  - moves what is left to the start of each section (the zero word that ends the frame descriptions after them:
    start_up.cpp hands them to libunwind, which reads up to it) and shrinks the sections' sizes to match.
The sections after them keep their addresses (the image is fixed at 0x10000 without relocations): the space freed is
left out of the file and of the title's memory. A pointer encoded relative to where it is (DW_EH_PE_pcrel) is moved
with it. The language-specific data is moved only when every block of it is a 4-byte aligned run that frame
descriptions point at with absolute pointers and whose own type pointers are absolute (as clang writes it for this
target); otherwise it stays as it is.
"""
import struct
import sys

EH_FRAME_NAMES = (b".eh_frame", b".eh_fram")
EXCEPT_TABLE_NAMES = (b".gcc_except_table", b".gcc_exc")
DW_EH_PE_ABSOLUTE = 0x00
DW_EH_PE_OMIT = 0xFF
DW_EH_PE_PCREL = 0x10
DW_EH_PE_APPLICATION = 0x70


class Reader:
    """Reads DWARF's fields from a bytes object, from position on."""

    def __init__(self, data, position):
        self.data = data
        self.position = position

    def byte(self):
        value = self.data[self.position]
        self.position += 1
        return value

    def unsigned_leb128(self):
        value = 0
        shift = 0
        while True:
            byte = self.byte()
            value |= (byte & 0x7F) << shift
            shift += 7
            if byte & 0x80 == 0:
                return value

    def signed_leb128(self):
        value = 0
        shift = 0
        while True:
            byte = self.byte()
            value |= (byte & 0x7F) << shift
            shift += 7
            if byte & 0x80 == 0:
                if byte & 0x40:
                    value -= 1 << shift
                return value

    def string(self):
        end = self.data.index(b"\0", self.position)
        value = self.data[self.position:end]
        self.position = end + 1
        return value


def pointer_size(encoding):
    """The size in bytes of a pointer in encoding (its low four bits), for a 32-bit image."""
    sizes = {0x00: 4, 0x02: 2, 0x03: 4, 0x04: 8, 0x0A: 2, 0x0B: 4, 0x0C: 8}
    form = encoding & 0x0F
    if form not in sizes:
        raise ValueError(f"unwind tables: pointer encoding {encoding:#x} is not supported")
    return sizes[form]


def read_pointer(data, position, encoding):
    """The pointer at position as it is stored (before a relative one is made absolute)."""
    size = pointer_size(encoding)
    return int.from_bytes(data[position:position + size], "little", signed=encoding & 0x08 != 0)


def write_pointer(record, position, encoding, value):
    size = pointer_size(encoding)
    signed = encoding & 0x08 != 0
    if not signed:
        value &= (1 << (8 * size)) - 1
    record[position:position + size] = value.to_bytes(size, "little", signed=signed)


def is_relative(encoding):
    return encoding != DW_EH_PE_OMIT and encoding & DW_EH_PE_APPLICATION == DW_EH_PE_PCREL


class CommonEntry:
    """A CIE: its bytes, its relative personality pointer if it has one, and the encodings its FDEs use."""

    def __init__(self, data, start, end):
        self.start = start
        self.bytes = bytes(data[start:end])
        self.pointer_encoding = DW_EH_PE_ABSOLUTE
        self.lsda_encoding = DW_EH_PE_OMIT
        self.has_augmentation_data = False
        self.relative_pointers = []  # (offset in the record, encoding)
        reader = Reader(data, start + 8)
        version = reader.byte()
        augmentation = reader.string()
        reader.unsigned_leb128()
        reader.signed_leb128()
        if version == 1:
            reader.byte()
        else:
            reader.unsigned_leb128()
        if not augmentation.startswith(b"z"):
            return
        self.has_augmentation_data = True
        reader.unsigned_leb128()
        for letter in augmentation[1:]:
            if letter == ord("R"):
                self.pointer_encoding = reader.byte()
            elif letter == ord("L"):
                self.lsda_encoding = reader.byte()
            elif letter == ord("P"):
                encoding = reader.byte()
                if is_relative(encoding):
                    self.relative_pointers.append((reader.position - start, encoding))
                reader.position += pointer_size(encoding)
            elif letter not in (ord("S"), ord("B")):
                raise ValueError(f"unwind tables: CIE augmentation {augmentation!r} is not supported")


class FrameDescription:
    """An FDE: where it was, its bytes, its CIE, the function it describes and its language-specific data's address."""

    def __init__(self, data, start, end, entry, address):
        self.start = start
        self.bytes = bytes(data[start:end])
        self.entry = entry
        stored = read_pointer(data, start + 8, entry.pointer_encoding)
        relative = is_relative(entry.pointer_encoding)
        self.function = (stored + (address + start + 8 if relative else 0)) & 0xFFFFFFFF
        self.lsda_offset = None
        self.lsda = None
        if entry.has_augmentation_data and entry.lsda_encoding != DW_EH_PE_OMIT:
            reader = Reader(data, start + 8 + 2 * pointer_size(entry.pointer_encoding))
            reader.unsigned_leb128()
            self.lsda_offset = reader.position - start
            stored = read_pointer(data, reader.position, entry.lsda_encoding)
            if stored != 0:
                relative = is_relative(entry.lsda_encoding)
                self.lsda = (stored + (address + reader.position if relative else 0)) & 0xFFFFFFFF


def parse(section, address):
    """The CIEs (by position) and FDEs of the tables in section, which is loaded at address."""
    entries = {}
    descriptions = []
    position = 0
    while position + 4 <= len(section):
        length = struct.unpack_from("<I", section, position)[0]
        if length == 0:
            break
        if length == 0xFFFFFFFF:
            raise ValueError("unwind tables: 64-bit records are not supported")
        end = position + 4 + length
        identifier = struct.unpack_from("<I", section, position + 4)[0]
        if identifier == 0:
            entries[position] = CommonEntry(section, position, end)
        else:
            descriptions.append(FrameDescription(section, position, end, entries[position + 4 - identifier], address))
        position = end
    return entries, descriptions


def lsda_moves(table, table_address, descriptions, live):
    """The language-specific data compacted to the live FDEs' blocks: (new bytes, {old address: new address}), or None
    when the table is not laid out as this tool expects (see the description at the top)."""
    starts = sorted({description.lsda for description in descriptions if description.lsda is not None})
    if not starts or starts[0] != table_address:
        return None
    for description in descriptions:
        if description.lsda is not None and description.entry.lsda_encoding & 0x7F != DW_EH_PE_ABSOLUTE:
            return None
    end = table_address + len(table)
    wanted = {description.lsda for description in live if description.lsda is not None}
    output = bytearray()
    moves = {}
    for index, start in enumerate(starts):
        if start % 4 != 0 or start >= end:
            return None
        block = table[start - table_address:(starts[index + 1] if index + 1 < len(starts) else end) - table_address]
        # The type pointers must be absolute: a type table encoding other than absptr or omit leaves the table alone.
        reader = Reader(block, 0)
        if reader.byte() != DW_EH_PE_OMIT:
            return None
        if reader.byte() not in (DW_EH_PE_ABSOLUTE, DW_EH_PE_OMIT):
            return None
        if start in wanted:
            moves[start] = table_address + len(output)
            output += block
    return bytes(output), moves


def compact(section, address, code_start, code_end, moved_lsdas):
    """section's tables without the FDEs of code outside [code_start, code_end), ending with the zero word, and the
    counts of FDEs kept and dropped and CIEs merged."""
    entries, descriptions = parse(section, address)
    live = [description for description in descriptions if code_start <= description.function < code_end]
    output = bytearray()
    # Each FDE refers to the CIE written last before it: libunwind's registration of a section reads the tables in
    # order and stops at an FDE whose CIE is not the one it read last. So a CIE is shared only by a run of FDEs.
    last_key = None
    last_position = 0
    written = 0
    for description in live:
        entry = description.entry
        key = entry.start if entry.relative_pointers else entry.bytes
        if key != last_key:
            last_key = key
            last_position = len(output)
            written += 1
            record = bytearray(entry.bytes)
            for offset, encoding in entry.relative_pointers:
                write_pointer(record, offset, encoding, read_pointer(entry.bytes, offset, encoding) + entry.start - len(output))
            output += record
        record = bytearray(description.bytes)
        moved = description.start - len(output)
        struct.pack_into("<I", record, 4, len(output) + 4 - last_position)
        if is_relative(entry.pointer_encoding):
            write_pointer(record, 8, entry.pointer_encoding, read_pointer(record, 8, entry.pointer_encoding) + moved)
        if description.lsda is not None:
            offset = description.lsda_offset
            if description.lsda in moved_lsdas:
                write_pointer(record, offset, entry.lsda_encoding, moved_lsdas[description.lsda])
            elif is_relative(entry.lsda_encoding):
                write_pointer(record, offset, entry.lsda_encoding, read_pointer(record, offset, entry.lsda_encoding) + moved)
        output += record
    output += b"\0\0\0\0"
    return bytes(output), len(live), len(descriptions) - len(live), len(entries) - written


def check_registration_order(tables, kept):
    """Walks the tables as libunwind's __unw_add_dynamic_eh_frame_section does (each FDE after the CIE it refers to);
    raises unless it reaches the zero word having registered every one of the kept FDEs."""
    position = 0
    last_entry = None
    registered = 0
    while True:
        length = struct.unpack_from("<I", tables, position)[0]
        if length == 0:
            break
        identifier = struct.unpack_from("<I", tables, position + 4)[0]
        if identifier == 0:
            last_entry = position
        elif position + 4 - identifier != last_entry:
            raise ValueError(f"unwind tables: the FDE at {position:#x} does not follow its CIE")
        else:
            registered += 1
        position += 4 + length
    if registered != kept or position + 4 != len(tables):
        raise ValueError(f"unwind tables: {registered} of {kept} FDEs would be registered")


class Image:
    """A PE image's bytes and its section headers by name."""

    def __init__(self, data):
        self.data = data
        pe = struct.unpack_from("<I", data, 0x3C)[0]
        if data[pe:pe + 4] != b"PE\0\0":
            raise ValueError("not a PE image")
        coff = pe + 4
        section_count, symbol_table, symbol_count, optional_size = struct.unpack_from("<HxxxxIIH", data, coff + 2)
        optional = coff + 20
        self.base = struct.unpack_from("<I", data, optional + 28)[0]
        self.file_alignment = struct.unpack_from("<I", data, optional + 36)[0]
        strings = symbol_table + symbol_count * 18 if symbol_table else None
        self.headers = {}
        for index in range(section_count):
            header = optional + optional_size + index * 40
            name = data[header:header + 8].rstrip(b"\0")
            if name.startswith(b"/") and strings is not None:
                offset = strings + int(name[1:])
                name = data[offset:data.index(b"\0", offset)]
            self.headers[bytes(name)] = header

    def find(self, names):
        return next((self.headers[name] for name in names if name in self.headers), None)

    def section(self, header):
        """(address, contents) of the section whose header is at header."""
        virtual_size, virtual_address, raw_size, raw_position = struct.unpack_from("<IIII", self.data, header + 8)
        return self.base + virtual_address, bytes(self.data[raw_position:raw_position + min(virtual_size, raw_size)])

    def replace(self, header, contents):
        """Puts contents at the start of the section, zeroes the rest and shrinks its sizes to contents'."""
        virtual_size, virtual_address, raw_size, raw_position = struct.unpack_from("<IIII", self.data, header + 8)
        self.data[raw_position:raw_position + raw_size] = contents + bytes(raw_size - len(contents))
        aligned = (len(contents) + self.file_alignment - 1) // self.file_alignment * self.file_alignment
        struct.pack_into("<II", self.data, header + 8, len(contents), virtual_address)
        struct.pack_into("<I", self.data, header + 16, min(raw_size, aligned))


def main():
    arguments = [argument for argument in sys.argv[1:] if not argument.startswith("--")]
    if len(arguments) != 1:
        sys.exit(__doc__.split("\n\n")[1])
    path = arguments[0]
    image = Image(bytearray(open(path, "rb").read()))
    eh_frame = image.find(EH_FRAME_NAMES)
    text = image.find((b".text",))
    if eh_frame is None or text is None:
        return 0
    code_start, code = image.section(text)
    address, section = image.section(eh_frame)
    _, descriptions = parse(section, address)
    live = [description for description in descriptions if code_start <= description.function < code_start + len(code)]
    except_table = image.find(EXCEPT_TABLE_NAMES)
    moves = None
    if except_table is not None:
        table_address, table = image.section(except_table)
        moves = lsda_moves(table, table_address, descriptions, live)
    tables, kept, dropped, merged = compact(section, address, code_start, code_start + len(code), moves[1] if moves else {})
    check_registration_order(tables, kept)
    image.replace(eh_frame, tables)
    if moves:
        image.replace(except_table, moves[0])
    open(path, "wb").write(image.data)
    if "--verbose" in sys.argv:
        language = f", language-specific data {len(table)} -> {len(moves[0])} bytes" if moves else ""
        print(f"unwind tables: {kept} frames kept, {dropped} dropped, {merged} common entries merged, "
              f"{len(section)} -> {len(tables)} bytes{language}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
