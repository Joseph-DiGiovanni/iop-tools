/* Little-endian 32-bit MIPS ELF files, held as lists of sections and
   symbols.

   Copyright (c) 2026 Joseph DiGiovanni
   SPDX-License-Identifier: MIT */

#ifndef ELF32_H
#define ELF32_H

#include <stddef.h>
#include <stdint.h>

#include "util.h"

#define EHDR_SIZE 52
#define PHDR_SIZE 32
#define SHDR_SIZE 40
#define SYM_SIZE 16
#define REL_SIZE 8

enum {
    ET_REL = 1,
    ET_EXEC = 2,
    ET_IRX = 0xff80,            /* an IOP module: relocated to address 0,
                                   with its relocations */
    EM_MIPS = 8
};

enum {
    PT_LOAD = 1,
    PT_MIPS_REGINFO = 0x70000000,
    PT_IOPMOD = 0x70000080,
    PF_RWX = 7,
    PF_R = 4
};

enum {
    SHT_NULL = 0,
    SHT_PROGBITS = 1,
    SHT_SYMTAB = 2,
    SHT_STRTAB = 3,
    SHT_RELA = 4,
    SHT_HASH = 5,
    SHT_DYNAMIC = 6,
    SHT_NOBITS = 8,
    SHT_REL = 9,
    SHT_LOPROC = 0x70000000,
    SHT_MIPS_DEBUG = 0x70000005,
    SHT_MIPS_REGINFO = 0x70000006,
    SHT_IOPMOD = 0x70000080
};

enum {
    SHF_WRITE = 1,
    SHF_ALLOC = 2,
    SHF_EXECINSTR = 4
};

enum {
    SHN_UNDEF = 0,
    SHN_LORESERVE = 0xff00,
    SHN_RADDR = 0xff1f,         /* an address in the module of no section */
    SHN_ABS = 0xfff1,
    SHN_COMMON = 0xfff2
};

enum { STB_LOCAL = 0, STB_GLOBAL = 1 };
enum { STT_NOTYPE = 0, STT_OBJECT = 1, STT_SECTION = 3 };

enum {
    R_MIPS_NONE = 0,
    R_MIPS_16 = 1,
    R_MIPS_32 = 2,
    R_MIPS_REL32 = 3,
    R_MIPS_26 = 4,
    R_MIPS_HI16 = 5,
    R_MIPS_LO16 = 6,
    R_MIPS_GPREL16 = 7,
    R_MIPS_LITERAL = 8,
    R_MIPS_GPREL32 = 12,
    R_MIPS_GOT_HI16 = 21,
    R_MIPS_GOT_LO16 = 22,
    R_MIPS_CALL_HI16 = 30,
    R_MIPS_CALL_LO16 = 31
};

/* The relocations of a section in memory: records of four words. */
#define RELOC_SIZE 16
enum {
    RELOC_OFFSET = 0,
    RELOC_INFO = 4,             /* as read */
    RELOC_SYMBOL = 8,           /* the symbol's address */
    RELOC_TYPE = 12
};

struct debug;

struct section {
    char *name;
    uint32_t type, flags, addr, off, size, info, align, entsize;
    uint32_t name_off, link_index, old_addr;    /* as read */
    struct section *link;       /* of symbols and relocations, else NULL */
    struct section *target;     /* of relocations, else NULL */
    struct symbol **syms;       /* of a symbol table, with symbol 0 */
    unsigned int nsyms;
    unsigned char *data;        /* of section_data; NULL if it is too large,
                                   at offset 0, out of reach or an empty
                                   .mdebug; relocations are records of
                                   RELOC_SIZE */
    unsigned char before;       /* the byte before the data, for halves of
                                   addresses that start there */
    unsigned int index;         /* in the file last written, or 0 */
    struct debug *debug;        /* what mdebug_read reads, else NULL */
    int relocs;                 /* DATA are records of relocations */
    int laid;                   /* has its offset, while writing */
};

struct symbol {
    char *name;                 /* NULL if it has none */
    uint32_t name_off;          /* as read */
    uint32_t value, size;
    uint32_t bind, type;
    unsigned int info, other;   /* INFO has both, too */
    unsigned int shndx;         /* counts if SECT is NULL */
    struct section *sect;
    uint32_t address;           /* a number that stands for it */
    int32_t refs;               /* relocations that have it */
    unsigned int index;         /* in the table last written, or 0 */
};

struct segment {
    uint32_t type, off, vaddr, paddr, filesz, memsz, flags, align;
    struct section *first;      /* section whose offset and address are the
                                   segment's, or NULL */
};

struct elf {
    unsigned char ident[16];
    unsigned int type, machine;
    uint32_t version, entry, flags;
    uint32_t phoff, shoff;      /* as read */
    unsigned int ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
    struct section **sect;      /* without section 0 */
    unsigned int nsects;
    struct symbol **pool;       /* all symbols, by address */
    size_t npool, cappool;
    struct segment *seg;
    unsigned int nsegs;
    struct section *shstrtab;
};

/* Read the ELF file NAME.  A message and exit status 1 if it is none. */
void elf_read(struct elf *e, const char *name);

/* SIZE zero bytes for a section, and some more: its last entry or string
   may be cut. */
unsigned char *section_data(size_t size);

/* SIZE bytes of the file F at OFF, zeros where there are none, as
   section_data. */
unsigned char *file_part(const struct file *f, uint32_t off, size_t size);

/* The number of entries in the section S of symbols or relocations. */
uint32_t elf_entries(const struct section *s);

/* The size of the data of S in memory, with some of the zeros after them. */
size_t elf_extent(const struct section *s);

/* The symbol table that counts, the first, or NULL. */
struct section *elf_symtab(const struct elf *e);

/* A new symbol without anything, at the end of the symbol table T. */
struct symbol *elf_add_symbol(struct elf *e, struct section *t);

/* The symbol with the number ADDRESS, or NULL.  A little more than a
   symbol's number is one whose words are those further on in it. */
struct symbol *elf_symbol_at(struct elf *e, uint32_t address);

/* Symbols whose addresses relocations changed are copies: give those in the
   table T the words that are there now, and store the words of the copy Y. */
void elf_update_symbols(struct elf *e, struct section *t);
void elf_store_symbol(struct elf *e, const struct symbol *y);

/* N more relocations have the symbol with that number. */
void elf_add_refs(struct elf *e, uint32_t address, uint32_t n);

/* The number of the symbol INDEX in the section T, the link of relocations,
   0 if there is none.  A table of relocations has the numbers of theirs,
   among other words. */
uint32_t elf_symbol_address(const struct section *t, uint32_t index);

/* The bytes in memory of the symbol table T are its symbols' addresses:
   put them at T->data, and take them from there. */
void elf_put_addresses(struct section *t);
void elf_take_addresses(struct elf *e, struct section *t);

/* Is Y the symbol, without a name, that stands for a section? */
int elf_section_symbol(const struct symbol *y);

struct section *elf_find(const struct elf *e, const char *name);
struct section *elf_add(struct elf *e, const char *name, uint32_t type);

/* Take the section S out.  Symbols in it become undefined. */
void elf_remove(struct elf *e, struct section *s);

/* Put the sections' symbols of the table T first, in the order of the
   sections, then the other local ones.  A section's own symbol is the first
   for a section of its name that is not another's own already; those that
   are none's are left out.  T may be NULL. */
void elf_sort_symbols(struct elf *e, struct section *t);

/* Take the symbols out that no relocation has. */
void elf_strip(struct elf *e);

/* The parts of a module's memory, which each start at a multiple of 16. */
enum part { PART_NONE, PART_TEXT, PART_DATA, PART_BSS };

/* The sections with a place in a module, in order; the others go last. */
struct place {
    const char *name;
    enum part part;
};
extern const struct place elf_places[];     /* ends with a NULL name */

/* The first section named so with a place, or NULL. */
struct section *elf_placed(const struct elf *e, const struct place *p);

/* Put the sections in the order of their places. */
void elf_sort(struct elf *e);

/* Give the sections their offsets, put the symbols in order (the sections',
   other local ones, and the rest) and write the file.  Returns 0 if it
   cannot be created. */
int elf_write(struct elf *e, const char *name);

/* Print the parts of E that WHAT has the bits of. */
enum { DUMP_HEADERS = 1, DUMP_RELOCS = 2, DUMP_SYMBOLS = 4, DUMP_DEBUG = 8 };
void elf_dump(struct elf *e, uint32_t what);

#endif
