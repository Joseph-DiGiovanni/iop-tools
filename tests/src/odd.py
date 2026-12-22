#!/usr/bin/env python3
"""Write objects no assembler makes to the current directory.

fix-many.o      more than 1000 strings in .mdebug
fix-tables.o    two symbol tables, one for the relocations of each section
fix-self.o      relocations that change relocations
fix-twice.o     two sections .reginfo and two .mdebug
fix-absolute.rel  a module's symbols with special section indexes
fix-linker.o    two symbols that the program is to define
fix-away.o      relocations that enlarge a table of .mdebug and move it
                out of memory
fix-chain.o     relocations that take their symbols from other relocations
fix-order.o     a local symbol after global ones, all without an address
"""

import struct
from pathlib import Path

PROGBITS, SYMTAB, STRTAB, REL, MDEBUG = 1, 2, 3, 9, 0x70000005
NOTYPE, OBJECT, FUNC, SECTION, GLOBAL = 0, 1, 2, 3, 16


def symbols(*rows):
    """A symbol table and its strings; ROWS are name, value, info, section."""
    table, names = bytes(16), b"\0"
    for name, value, info, section in rows:
        table += struct.pack("<IIIBBH", len(names) if name else 0, value, 0, info, 0, section)
        names += name.encode() + b"\0" if name else b""
    return table, names


def relocs(*rows):
    """Relocations; ROWS are offset, type, symbol."""
    return b"".join(struct.pack("<II", at, symbol << 8 | kind) for at, kind, symbol in rows)


def write(name, sections, file_type=1):
    """SECTIONS are name, type, flags, contents, link, info and entry size."""
    names, body, heads = b"\0", b"", bytes(40)
    sections = sections + [(".shstrtab", STRTAB, 0, None, 0, 0, 0)]
    for s in sections:
        data = s[3]
        if data is None:
            data = names + s[0].encode() + b"\0"
        heads += struct.pack("<10I", len(names), s[1], s[2], 0, 52 + len(body), len(data),
                             s[4], s[5], 4, s[6])
        names += s[0].encode() + b"\0"
        body += data + bytes(-len(data) % 4)
    head = b"\x7fELF\1\1\1" + bytes(9) + struct.pack(
        "<HHIIIIIHHHHHH", file_type, 8, 1, 0, 0, 52 + len(body), 1, 52, 0, 0, 40,
        len(sections) + 1, len(sections))
    Path(name).write_bytes(head + body + heads)


TEXT = (".text", PROGBITS, 6, struct.pack("<8I", *range(0x100, 0x108)), 0, 0, 0)
DATA = (".data", PROGBITS, 3, struct.pack("<8I", *range(0x200, 0x208)), 0, 0, 0)
BOTH = (("", 0, SECTION, 1), ("", 0, SECTION, 2), ("start", 4, GLOBAL | FUNC, 1))

table, strings = symbols(*BOTH)
header = bytearray(96)
struct.pack_into("<HH", header, 0, 0x7009, 0x20A)
struct.pack_into("<II", header, 56, 1002, 52 + 64 + 96)
write("fix-many.o", [TEXT, DATA, (".mdebug", MDEBUG, 0, bytes(header) + bytes(1002), 0, 0, 1),
                     (".symtab", SYMTAB, 0, table, 5, 3, 16),
                     (".strtab", STRTAB, 0, strings, 0, 0, 0)])

other, others = symbols(("", 0, SECTION, 2), ("here", 8, GLOBAL | OBJECT, 2),
                        ("there", 12, GLOBAL | OBJECT, 1))
write("fix-tables.o", [TEXT, DATA,
                       (".rel.text", REL, 0, relocs((0, 2, 2), (4, 4, 3)), 5, 1, 8),
                       (".rel.data", REL, 0, relocs((0, 2, 2), (8, 2, 3)), 7, 2, 8),
                       (".symtab", SYMTAB, 0, table, 6, 3, 16),
                       (".strtab", STRTAB, 0, strings, 0, 0, 0),
                       (".othertab", SYMTAB, 0, other, 8, 2, 16),
                       (".others", STRTAB, 0, others, 0, 0, 0)])

table, strings = symbols(*BOTH, ("four", 4, GLOBAL | OBJECT, 0xFFF1))
write("fix-self.o", [TEXT, DATA,
                     (".rel.text", REL, 0, relocs((8, 2, 4), (8, 2, 2), (12, 2, 2)), 5, 1, 8),
                     (".rel.data", REL, 0, relocs((16, 2, 4)), 5, 3, 8),
                     (".symtab", SYMTAB, 0, table, 6, 3, 16),
                     (".strtab", STRTAB, 0, strings, 0, 0, 0)])

table, strings = symbols(*BOTH)
debug = struct.pack("<HH", 0x7009, 0x20A) + bytes(92)
write("fix-twice.o", [TEXT, DATA,
                      (".reginfo", 0x70000006, 2, bytes(24), 0, 0, 1),
                      (".reginfo", 0x70000006, 2, bytes(24), 0, 0, 1),
                      (".mdebug", MDEBUG, 0, debug, 0, 0, 1),
                      (".mdebug", MDEBUG, 0, debug, 0, 0, 1),
                      (".symtab", SYMTAB, 0, table, 8, 3, 16),
                      (".strtab", STRTAB, 0, strings, 0, 0, 0)])

table, strings = symbols(*BOTH, ("absolute", 0x24, GLOBAL | OBJECT, 0xFFF1),
                         ("relative", 0x28, GLOBAL | OBJECT, 0xFF1F),
                         ("_end", 0x40, GLOBAL | OBJECT, 0xFF1F))
write("fix-absolute.rel", [TEXT, DATA, (".symtab", SYMTAB, 0, table, 4, 3, 16),
                           (".strtab", STRTAB, 0, strings, 0, 0, 0)], 0xFF80)

table, strings = symbols(*BOTH, ("_gp", 4, GLOBAL | OBJECT, 0xFFF1),
                         ("etext", 8, GLOBAL | OBJECT, 2))
write("fix-linker.o", [TEXT, DATA, (".symtab", SYMTAB, 0, table, 4, 3, 16),
                       (".strtab", STRTAB, 0, strings, 0, 0, 0)])

table, strings = symbols(*BOTH, ("far", 0x10000000, GLOBAL | OBJECT, 0xFFF1),
                         ("more", 4200, GLOBAL | OBJECT, 0xFFF1))
header = bytearray(96)
struct.pack_into("<HH", header, 0, 0x7009, 0x20A)
struct.pack_into("<II", header, 56, 8, 52 + 64 + 96)
struct.pack_into("<II", header, 64, 8, 52 + 64 + 104)
debug = bytes(header) + b"\0local\0\0\0other\0\0" + bytes(28)
write("fix-away.o", [TEXT, DATA, (".mdebug", MDEBUG, 0, debug, 0, 0, 1),
                     (".rel.mdebug", REL, 0, relocs((56, 2, 5), (96 + 6 * 4, 2, 4)), 5, 3, 8),
                     (".symtab", SYMTAB, 0, table, 6, 3, 16),
                     (".strtab", STRTAB, 0, strings, 0, 0, 0)])

table, strings = symbols(*BOTH)
write("fix-chain.o", [TEXT, DATA, (".init", PROGBITS, 6, bytes(16), 0, 0, 0),
                      (".rel.text", REL, 0, relocs((0, 2, 3), (4, 2, 3)), 6, 1, 8),
                      (".rel.data", REL, 0, relocs((8, 2, 2), (12, 2, 6)), 4, 2, 8),
                      (".symtab", SYMTAB, 0, table, 7, 3, 16),
                      (".strtab", STRTAB, 0, strings, 0, 0, 0)])

table, strings = symbols(*BOTH, ("common", 4, GLOBAL | OBJECT, 0xFFF2),
                         ("local", 4, OBJECT, 0xFFF2), ("outside", 0, GLOBAL | NOTYPE, 0))
write("fix-order.o", [TEXT, DATA, (".symtab", SYMTAB, 0, table, 4, 3, 16),
                      (".strtab", STRTAB, 0, strings, 0, 0, 0)])
