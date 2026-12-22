# iop-tools

The programs that make modules for the PlayStation 2's I/O processor (IOP),
written in C99 with no dependencies beyond the C library.  A module (an IRX
file) is an ELF file that is relocated when it is loaded and that calls
other modules through numbered library tables.

| Program | Version | Does |
|---|---|---|
| `ioplibgen` | 1.8 | makes the import stubs, ILB file and export table of a library from its description |
| `ioplibld` | 1.6 | makes the import stubs that a link needs |
| `iopfixup` | 1.11 | makes a module, or a file for a fixed address, of a relocatable object |
| `ioplibdump` | 1.5 | lists the import and export tables of a module |

They have the command lines, messages and output files of the programs of
these names and versions in the console's development tools, so that they
can take their place in existing builds.

## Building

    make                       # with the system C compiler
    make CC=i686-w64-mingw32-gcc EXE=.exe   # for Windows

Objects are kept under `build/`, one directory per compiler.

## Installing

    make install PREFIX=/usr/local

installs the four programs in `PREFIX/bin`.

## Usage

A library is described in a text file:

    Libname mathlib
    Version 1.2
    Entry   start
    Entry   stop
    Entry   reserved2
    Entry   reserved3
    Entry   add

Its module is linked with the export table, and a module that uses it with
the import stubs:

    ioplibgen -d mathlib.ilb -e exports.s mathlib.tbl
    iop-elf-as -o exports.o exports.s
    iop-elf-ld -dc -r -o mathlib.rel mathlib.o exports.o
    iopfixup -e start -o mathlib.irx mathlib.rel

    ioplibld -s stubs.s user.o : mathlib.ilb
    iop-elf-as -o stubs.o stubs.s
    iop-elf-ld -dc -r -o user.rel user.o stubs.o
    iopfixup -e start -o user.irx user.rel

`ioplibld` runs `iop-nm`, or the program `--nm` names.  Each program lists
its options when it is run without arguments (`iopfixup -v` lists all of
its own).  `iopfixup -d` prints the headers of an ELF file; a hexadecimal
number after it is the sum of what to print: 1 for the headers, 2 the
relocations, 4 the symbols and 8 the debugging information.  The formats
are described in the comments of `src/ioplibgen.c`, `src/ilb.h`,
`src/util.h` and `src/iopfixup.c`.

A compiler for the IOP is branch `iop-gcc-2.8.1` of
[ps2-gcc](https://github.com/Joseph-DiGiovanni/ps2-gcc); an assembler and
linker are branch `iop-binutils-2.9.1` of
[ps2-binutils](https://github.com/Joseph-DiGiovanni/ps2-binutils).

## Differences

Files that compilers, assemblers and linkers write give the same results as
with the original programs.  Damaged files can make the originals use memory
that does not belong to the file.  Their results then change with the
settings of the memory allocator, with the environment or from one run to
the next, or they crash.  These programs end normally or with a message, and
have zeros, empty names or other bytes in such places:

- names whose offset is past the end of the string table, or that are looked
  for in a table of symbols or relocations
- symbol numbers that are not in the symbol table
- lists in `.mdebug` that are longer than their table
- relocations that change `.mdebug`, `.symtab` or other relocations so that
  they lead out of their tables
- a `.reginfo` or `.iopmod` that is too small for its contents, and a string
  table that has the type of `.mdebug`
- sections of about 3 GB and more together
- tables that `ioplibdump` finds just before the end of a file

`ioplibld` and the `nm` it runs can both write messages, and their order can
change.

A table of symbols or relocations that goes on after the end of the file is
read as zeros there, but only up to 32 MB; a longer one is cut to the size of
the file.

## Testing

    make check

builds the programs and runs the commands of `tests/cases.txt`
(`tests/run.py`, which needs Python 3).  Exit status, output, messages and
files must equal the recorded ones byte for byte.

## Licence

MIT; see `LICENSE`.
