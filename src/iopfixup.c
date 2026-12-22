/* iopfixup: make an IOP module (IRX) of a relocatable object.

   Copyright (c) 2026 Joseph DiGiovanni
   SPDX-License-Identifier: MIT

   A module is an ELF file of type 0xff80, laid out and relocated as if to
   be loaded at address 0.  Its relocations are kept, without symbols: a
   loader adds the load address to what each points to.  Its first program
   header (0x70000080) holds the section .iopmod, words unless noted:

       0   address of the symbol Module's structure, ones if there is none
       4   entry point
       8   $gp
       12  size of the text, with .init and .fini
       16  size of the data, from .rodata to .lit4
       20  size of .sbss and .bss
       24  version, a halfword, and name of the module, ending in a zero

   the last two copied from what Module holds: a pointer to the name and
   the version halfword. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "elf32.h"
#include "util.h"

#define PART_ALIGN 16
#define NO_ADDRESS 0xffffffffu  /* used for -f if there is no -t */
#define GP_OFFSET 0x7ff0        /* of $gp in the small data */
#define REGINFO_GP 20           /* $gp in .reginfo */
#define IOPMOD_VERSION 24
#define IOPMOD_HEAD 26          /* bytes before the name */

/* Symbols defined for the program. */
enum {
    S_FTEXT, S_ETEXT, S_ETEXT2, S_FDATA, S_EDATA, S_EDATA2, S_FBSS, S_END, S_END2, S_GP,
    LINKER_SYMBOLS
};
static const char *const linker_symbols[LINKER_SYMBOLS] = {
    "_ftext", "etext", "_etext", "_fdata", "edata", "_edata", "_fbss", "end", "_end", "_gp"
};

struct layout {
    uint32_t text_size, data_start, data_end, small, bss_start, end;
    struct section *text, *data;        /* the first of each part */
};

static void usage(const char *prog, int all)
{
    printf("%s ($Revision: 1.11 $)\n"
           "usage: %s [options] elf_input_file\n"
           "  options:\n"
           "    -v\n"
           "    -m\n"
           "    -o <elf_relocatable_nosymbol_output_file>\n"
           "    -r <elf_relocatable_output_file>\n"
           "    -e <entry_point_symbol>\n", prog, prog);
    if (all)
        fputs("    -t <.text start address>\n"
              "    -f <elf_fixedaddress_output_file>\n"
              "    -d\n", stdout);
    exit(1);
}

static int linker_symbol(const char *name)
{
    int i;

    if (!name)
        return LINKER_SYMBOLS;
    for (i = 0; i < LINKER_SYMBOLS && strcmp(linker_symbols[i], name) != 0; i++)
        ;
    return i;
}

static struct symbol *find_global(const struct elf *e, const char *name)
{
    const struct section *t = elf_symtab(e);
    unsigned int i;

    for (i = 1; t && i < t->nsyms; i++)
        if (t->syms[i]->bind == STB_GLOBAL && t->syms[i]->name
            && strcmp(t->syms[i]->name, name) == 0)
            return t->syms[i];
    return NULL;
}

/* Report the symbols without an address.  Exits if there are any. */
static void check_symbols(const struct elf *e)
{
    const struct section *t = elf_symtab(e);
    unsigned int i;
    int errors = 0;

    for (i = 1; t && i < t->nsyms; i++) {
        const struct symbol *y = t->syms[i];
        const char *name;

        if (y->sect || y->shndx == SHN_ABS || elf_section_symbol(y))
            continue;
        name = y->name ? y->name : "(null)";
        if (y->shndx == SHN_UNDEF) {
            if (linker_symbol(y->name) < LINKER_SYMBOLS)
                continue;
            fprintf(stderr, "  undefined reference to `%s'\n", name);
        } else if (y->shndx == SHN_COMMON) {
            fprintf(stderr, "  unallocated variable `%s'\n", name);
        } else if (y->shndx < SHN_LORESERVE) {
            continue;
        } else {
            fprintf(stderr, "  `%s' unknown symbol type %x\n", name, y->shndx);
        }
        errors++;
    }
    if (errors)
        exit(1);
}

/* Does the section S belong to a part of the program? */
static int in_program(const struct elf *e, const struct section *s)
{
    const struct place *p;

    for (p = elf_places; p->name; p++)
        if (p->part != PART_NONE && elf_placed(e, p) == s)
            return (s->flags & SHF_ALLOC) != 0;
    return 0;
}

/* Put the layout into the header of a section like .iopmod, from the global
   pointer on, at P. */
static void put_layout(unsigned char *p, const struct layout *l)
{
    put32(p, l->small + GP_OFFSET);
    put32(p + 4, l->text_size);
    put32(p + 8, l->data_end - l->data_start);
    put32(p + 12, l->end - l->bss_start);
}

/* Give the sections of the module's parts their addresses. */
static void lay_out(const struct elf *e, struct layout *l)
{
    const struct place *p;
    enum part part = PART_NONE;
    uint32_t at = 0;
    unsigned int i;

    memset(l, 0, sizeof *l);
    for (p = elf_places; p->name; p++) {
        struct section *s = elf_placed(e, p);

        if (p->part == PART_NONE)
            continue;
        if (p->part != part) {
            if (p->part == PART_DATA) {
                l->text_size = at;
                l->data_start = align_up(at, PART_ALIGN);
            } else if (p->part == PART_BSS) {
                l->data_end = at;
                l->bss_start = align_up(at, PART_ALIGN);
            }
            at = align_up(at, PART_ALIGN);
            part = p->part;
        }
        if (strcmp(p->name, ".sdata") == 0)
            l->small = at;
        if (!s || !(s->flags & SHF_ALLOC))
            continue;
        s->addr = at = align_up(at, s->align);
        at += s->size;
        if (part == PART_TEXT && !l->text)
            l->text = s;
        if (part == PART_DATA && !l->data)
            l->data = s;
    }
    l->end = at;
    for (i = 1; i < e->nsects; i++) {
        struct section *s = e->sect[i];

        if ((s->type != SHT_MIPS_DEBUG && s->type != SHT_MIPS_REGINFO && s->type != SHT_IOPMOD)
            || in_program(e, s))
            continue;
        s->addr = 0;
        if (s->type == SHT_IOPMOD && s->data)
            put_layout(s->data + 8, l);
        if (s->type == SHT_MIPS_REGINFO) {
            s->flags &= ~(uint32_t)SHF_ALLOC;
            if (s->data)
                put32(s->data + REGINFO_GP, l->small + GP_OFFSET);
        }
    }
}

static const char *type_name(unsigned int type)
{
    static const char *const names[] = {
        "STT_NOTYPE", "STT_OBJECT", "STT_FUNC", "STT_SECTION", "STT_FILE",
        /* The others have no names, but are not in objects either. */
        ".reginfo", "(null)", ".iopmod", "(null)", ".init", "(null)", ".rel.init", "(null)",
        ".text", "(null)", ".rel.text"
    };

    return type < sizeof names / sizeof *names ? names[type] : "?";
}

/* Turn the symbols' values into addresses and define those of the layout. */
static void define_symbols(struct elf *e, const struct layout *l)
{
    uint32_t value[LINKER_SYMBOLS];
    struct section *t = elf_symtab(e);
    unsigned int i;
    int errors = 0;

    if (!t)
        return;

    value[S_FTEXT] = l->text ? l->text->addr : 0;
    value[S_ETEXT] = value[S_ETEXT2] = l->text_size;
    value[S_FDATA] = l->data ? l->data->addr : l->data_start;
    value[S_EDATA] = value[S_EDATA2] = l->data_end;
    value[S_FBSS] = l->bss_start;
    value[S_END] = value[S_END2] = l->end;
    value[S_GP] = l->small + GP_OFFSET;

    for (i = 1; i < t->nsyms; i++)
        if (t->syms[i]->sect)
            t->syms[i]->value += t->syms[i]->sect->addr;
    for (i = 0; i < LINKER_SYMBOLS; i++) {
        struct symbol *y = find_global(e, linker_symbols[i]);

        if (!y) {
            y = elf_add_symbol(e, t);
            t->size += t->entsize;      /* has 32 bits, and so many symbols */
            if (t->entsize)
                t->nsyms = t->size / t->entsize;
            y->name = xstrdup(linker_symbols[i]);
        } else if (y->sect || y->shndx != SHN_UNDEF || y->type != STT_NOTYPE) {
            fprintf(stderr, "Unexcepted Symbol ``%s'':%s \n", y->name, type_name(y->type));
            errors++;
            continue;
        }
        y->bind = STB_GLOBAL;
        y->type = STT_OBJECT;
        y->info = STB_GLOBAL << 4 | STT_OBJECT;
        y->value = value[i];
        y->sect = i == S_FTEXT ? l->text : i == S_FDATA ? l->data : NULL;
        y->shndx = y->sect ? 1 : SHN_RADDR;
    }
    if (errors) {
        fputs("abort\n", stderr);
        exit(1);
    }
}

/* Add ADDEND to the bits of the relocation type TYPE at P. */
static void add_address(unsigned int type, unsigned char *p, uint32_t addend)
{
    uint32_t w = get32(p), v;

    switch (type) {
    case R_MIPS_16:
    case R_MIPS_GPREL16:
    case R_MIPS_LITERAL:
        v = (uint32_t)(int32_t)(int16_t)(w & 0xffff) + addend;
        if (v > 0xffff && v < 0xffff0000u) {
            fprintf(stderr, "%s data overflow\n",
                    type == R_MIPS_16 ? "REFHALF" : type == R_MIPS_GPREL16 ? "R_MIPS_GPREL16"
                    : "R_MIPS_LITERAL");
            exit(1);
        }
        put16(p, v);
        break;
    case R_MIPS_32:
        put32(p, w + addend);
        break;
    case R_MIPS_26:
        v = ((w & 0x03ffffff) << 2) + addend;
        put32(p, (w & 0xfc000000) | (v >> 2 & 0x03ffffff));
        break;
    }
}

/* The offset in the section S of the relocation NUM at AT, which is an
   offset itself or, if IN_MODULE, an address.  Exits if it is not in the
   section. */
static uint32_t reloc_offset(const struct section *s, uint32_t num, uint32_t at, int in_module)
{
    uint32_t start = s && in_module ? s->addr : 0, size = s ? s->size : 0;

    if (at >= start && at < start + size)
        return at - start;
    fprintf(stderr, "Panic !! relocation #%u offset=0x%x ", (unsigned int)num, (unsigned int)at);
    if (in_module)
        fprintf(stderr, "range out (section limit addr=0x%x-0x%x)\n", (unsigned int)start,
                (unsigned int)(start + size));
    else
        fprintf(stderr, "overflow (section size=0x%x)\n", (unsigned int)size);
    exit(1);
}

/* Give the relocation at P of R an address for its offset and no symbol. */
static void keep_reloc(struct elf *e, const struct section *r, unsigned char *p)
{
    elf_add_refs(e, get32(p + RELOC_SYMBOL), -1);
    put32(p + RELOC_OFFSET, get32(p + RELOC_OFFSET) + r->target->addr);
    put32(p + RELOC_SYMBOL, elf_symbol_address(r->link, 0));
}

/* Take the relocations of the type NONE out of R.  N are left. */
static void drop_relocs(struct section *r, uint32_t n)
{
    uint32_t i, k = 0, num = elf_entries(r);

    for (i = 0; i < num && k < n; i++) {
        const unsigned char *p = r->data + i * (size_t)RELOC_SIZE;

        if (get32(p + RELOC_TYPE) != R_MIPS_NONE)
            memmove(r->data + k++ * (size_t)RELOC_SIZE, p, RELOC_SIZE);
    }
    if (n != num)
        r->size = n * r->entsize;
}

/* The contents of S from OFF on, to change them. */
static unsigned char *contents(const struct section *s, uint32_t off)
{
    if (!s->data) {
        fputs("Panic !! relocation in a section that is too large\n", stderr);
        exit(1);
    }
    return s->data + off;
}

/* Relocate the section that R belongs to: with SYMBOLS to its place in the
   module, where the relocations kept have addresses for offsets and no
   symbols, else by BASE.  GP is the module's $gp and GP0 the object's,
   from which the offsets of sections' symbols count. */
static void relocate(struct elf *e, struct section *r, uint32_t gp, uint32_t gp0, int symbols,
                     uint32_t base)
{
    struct section *s = r->target;
    uint32_t i, num = elf_entries(r), left = num;

    for (i = 0; i < num; i++) {
        unsigned char *p = r->data + i * (size_t)RELOC_SIZE;
        uint32_t type = get32(p + RELOC_TYPE), symbol = get32(p + RELOC_SYMBOL), off, value = base;
        struct symbol *y = elf_symbol_at(e, symbol);

        if (symbols) {
            value = y ? y->value : 0;
        } else if (symbol != elf_symbol_address(r->link, 0)) {
            fputs("Internal error: Illegal relocation entry\n", stderr);
            exit(1);
        }
        off = reloc_offset(s, i, get32(p + RELOC_OFFSET), !symbols);
        if (s->type == SHT_SYMTAB)
            elf_put_addresses(s);
        switch (type) {
        case R_MIPS_NONE:
            left -= symbols;
            break;
        case R_MIPS_16:
        case R_MIPS_32:
        case R_MIPS_26:
            if (type == R_MIPS_26 && !symbols && y && y->bind != STB_LOCAL) {
                fputs("R_MIPS_26 Unexcepted bind\n", stderr);
                exit(1);
            }
            add_address(type, contents(s, off), value);
            break;
        case R_MIPS_HI16: {
            unsigned char *next = p + RELOC_SIZE;
            unsigned char none[2] = {0}, *high, *low;
            uint32_t lo;

            /* The other half comes next, in the section or not. */
            if (i + 1 == num || get32(next + RELOC_TYPE) != R_MIPS_LO16
                || get32(next + RELOC_SYMBOL) != symbol) {
                fputs("R_MIPS_HI16 without R_MIPS_LO16\n", stderr);
                exit(1);
            }
            lo = get32(next + RELOC_OFFSET) - (symbols ? 0 : s->addr);
            high = contents(s, off);
            low = lo < elf_extent(s) ? s->data + lo : none;
            if (lo == UINT32_MAX) {
                none[0] = s->before;
                none[1] = s->data[0];
            }
            if (symbols)
                keep_reloc(e, r, p);
            value += (get32(high) << 16) + (uint32_t)(int32_t)(int16_t)get16(low);
            put16(high, (value + 0x8000) >> 16);
            put16(low, value);
            if (lo == UINT32_MAX) {
                s->before = none[0];
                s->data[0] = none[1];
            }
            if (s->type == SHT_SYMTAB)
                elf_take_addresses(e, s);
            if (symbols)
                keep_reloc(e, r, next);
            i++;
            continue;
        }
        case R_MIPS_LO16:
            fputs("R_MIPS_LO16 without R_MIPS_HI16\n", stderr);
            exit(1);
        case R_MIPS_GPREL16:
        case R_MIPS_LITERAL:
            if (!symbols) {
                fprintf(stderr, "Unexcepted %s\n",
                        type == R_MIPS_LITERAL ? "R_MIPS_LITERAL" : "R_MIPS_GPREL16");
                exit(1);
            }
            if (y && y->type == STT_SECTION) {
                value += gp0 - (y->sect ? y->sect->old_addr : 0);
            } else if (!y || type == R_MIPS_LITERAL || y->bind != STB_GLOBAL) {
                fprintf(stderr, "%s unknown case abort\n",
                        type == R_MIPS_LITERAL ? "R_MIPS_LITERAL" : "R_MIPS_GPREL16");
                exit(1);
            }
            add_address(type, contents(s, off), value - gp);
            put32(p + RELOC_TYPE, R_MIPS_NONE);
            left--;
            break;
        default:
            fprintf(stderr, type < 13 || type == R_MIPS_GOT_HI16 || type == R_MIPS_GOT_LO16
                            || type == R_MIPS_CALL_HI16 || type == R_MIPS_CALL_LO16
                            ? "unacceptable relocation type: 0x%x\n"
                            : "unknown relocation type: 0x%x\n", type);
            exit(1);
        }
        if (s->type == SHT_SYMTAB)
            elf_take_addresses(e, s);
        if (symbols)
            keep_reloc(e, r, p);
    }
    drop_relocs(r, left);
}

/* The contents at the address ADDR of the module, or NULL. */
static const unsigned char *contents_at(const struct elf *e, uint32_t addr)
{
    unsigned int i;

    for (i = 1; i < e->nsects; i++) {
        const struct section *s = e->sect[i];

        if (s->type == SHT_PROGBITS && s->data && addr >= s->addr
            && addr < s->addr + s->size)
            return s->data + (addr - s->addr);
    }
    return NULL;
}

/* The section .iopmod, or the first other one of its type, or NULL. */
static struct section *module_section(const struct elf *e)
{
    unsigned int i;

    for (i = 1; i < e->nsects; i++)
        if (e->sect[i]->type == SHT_IOPMOD)
            return e->sect[i];
    return NULL;
}

/* Fill in .iopmod. */
static void describe(const struct elf *e, struct section *mod, const struct layout *l,
                     uint32_t entry)
{
    const struct symbol *module = find_global(e, "Module");
    const unsigned char *info = NULL, *name = NULL;
    size_t len;

    if (module)
        info = contents_at(e, module->value);
    if (info)
        name = contents_at(e, get32(info));
    len = name ? strlen((const char *)name) : 0;
    mod->size = IOPMOD_HEAD + len + 1;
    mod->data = section_data(mod->size);
    put32(mod->data, module ? module->value : 0xffffffff);
    put32(mod->data + 4, entry);
    put_layout(mod->data + 8, l);
    if (info)
        memcpy(mod->data + IOPMOD_VERSION, info + 4, 2);
    if (name)
        memcpy(mod->data + IOPMOD_HEAD, name, len);
}

/* Set the entry point to the symbol ENTRY, or if it is NULL to one of the
   usual names; WARN if there is none.  Returns the entry point, 0 for
   none. */
static uint32_t set_entry(struct elf *e, const char *entry, int warn)
{
    const struct symbol *y;

    if (entry) {
        y = find_global(e, entry);
        if (!y || (!y->sect && y->shndx != SHN_ABS)) {
            fprintf(stderr, "Error: Cannot find entry symbol %s\n", entry);
            exit(1);
        }
    } else if (!(y = find_global(e, "start")) && !(y = find_global(e, "_start"))) {
        if (warn)
            fputs("warning: Cannot find entry symbol `start' and `_start'\n", stderr);
        return 0;
    }
    e->entry = y->value;
    return y->value;
}

/* Take the first section of the type TYPE out of E. */
static void remove_first(struct elf *e, uint32_t type)
{
    unsigned int i;

    for (i = 1; i < e->nsects; i++) {
        if (e->sect[i]->type == type) {
            elf_remove(e, e->sect[i]);
            return;
        }
    }
}

/* Make a module of the relocatable file E. */
static void make_module(struct elf *e, const char *entry, int warn)
{
    uint32_t gp0 = 0;
    struct section *mod;
    struct layout l;
    struct segment *g;
    unsigned int i;

    mod = elf_add(e, ".iopmod", SHT_IOPMOD);
    mod->align = 4;
    for (i = 0; i < e->nsects; i++)
        if (e->sect[i]->type == SHT_MIPS_REGINFO && e->sect[i]->data)
            gp0 = get32(e->sect[i]->data + REGINFO_GP);
    elf_sort(e);
    elf_sort_symbols(e, elf_symtab(e));
    check_symbols(e);
    lay_out(e, &l);
    define_symbols(e, &l);
    for (i = 1; i < e->nsects; i++)
        if (e->sect[i]->type == SHT_REL)
            relocate(e, e->sect[i], l.small + GP_OFFSET, gp0, 1, 0);
    remove_first(e, SHT_MIPS_REGINFO);
    describe(e, mod, &l, set_entry(e, entry, warn));

    e->type = ET_IRX;
    e->nsegs = 2;
    e->seg = g = xcalloc(2, sizeof *g);
    g->type = PT_IOPMOD;
    g->filesz = get32(mod->data) == 0xffffffff ? 28 : mod->size;
    g->flags = PF_R;
    g->align = 4;
    g->first = module_section(e);
    g++;
    g->type = PT_LOAD;
    g->filesz = l.data_end;
    g->memsz = l.end;
    g->flags = PF_RWX;
    g->align = PART_ALIGN;
    g->first = l.text;
}

/* Move the module E to the address BASE for good. */
static void fix_address(struct elf *e, uint32_t base)
{
    struct section *mod = module_section(e), *t;
    unsigned int i;

    for (i = 1; i < e->nsects; i++)
        if (e->sect[i]->type == SHT_REL)
            relocate(e, e->sect[i], 0, 0, 0, base);
    for (i = 1; i < e->nsects; i++) {
        struct section *s = e->sect[i];

        if (s->type == SHT_PROGBITS || s->type == SHT_NOBITS)
            s->addr += base;
    }
    if (mod && mod->data) {
        if (get32(mod->data) != 0xffffffff)
            put32(mod->data, get32(mod->data) + base);
        put32(mod->data + 4, get32(mod->data + 4) + base);
        put32(mod->data + 8, get32(mod->data + 8) + base);
    }
    for (i = 1; i < e->nsects; i++)
        if (e->sect[i]->type == SHT_REL)
            elf_remove(e, e->sect[i--]);
    t = elf_symtab(e);
    if (t)
        elf_update_symbols(e, t);
    for (i = 1; t && i < t->nsyms; i++) {
        struct symbol *y = t->syms[i];

        if ((y->shndx != SHN_UNDEF && y->shndx < SHN_LORESERVE)
            || linker_symbol(y->name) < LINKER_SYMBOLS)
            y->value += base;
        if (!y->sect && y->shndx == SHN_RADDR)
            y->shndx = SHN_ABS;
        elf_store_symbol(e, y);
    }
    if (e->sect) {
        /* The segments of a module: .iopmod's, and the program's. */
        if (e->nsegs == 2 && e->seg[1].type == PT_LOAD)
            e->seg[1].vaddr = e->seg[1].paddr = base;
        e->entry += base;
    }
    e->type = ET_EXEC;
}

static void print_module(const struct elf *e)
{
    const struct section *s = module_section(e);

    if (s && s->data && get32(s->data) != 0xffffffff)
        printf("name:%s version:%u.%u\n", (const char *)s->data + IOPMOD_HEAD, s->data[25],
               s->data[24]);
}

int main(int argc, char **argv)
{
    const char *input = NULL, *entry = NULL;
    const char *stripped = NULL, *full = NULL, *fixed = NULL;
    int verbose = 0, module = 0, bad = 0, inputs = 0, i = 1, c;
    uint32_t base = NO_ADDRESS, dump = 0;
    struct elf e;
    char *arg;

    while (!bad && (c = next_option(&i, argc, argv, "vmdo:r:e:t:f:", &arg)) != -1) {
        switch (c) {
        case 'v': verbose = flag_value(arg); break;
        case 'm': module = flag_value(arg); break;
        case 'd': dump = flag_value(arg); break;
        case 'o': stripped = arg; break;
        case 'r': full = arg; break;
        case 'e': entry = arg; break;
        case 't': base = parse_hex(arg); break;
        case 'f': fixed = arg; break;
        case 0:
            input = arg;
            inputs++;
            break;
        default:
            bad = 1;
        }
    }
    if (!bad && inputs > 1)
        fputs("Too many input file\n", stderr);
    if (bad || inputs != 1)
        usage(argv[0], verbose);

    elf_read(&e, input);
    if (dump) {
        elf_dump(&e, dump);
        return 0;
    }
    if (e.type != ET_REL && e.type != ET_EXEC && e.type != ET_IRX) {
        fprintf(stderr, "Error: '%s' is unsopport Type Elf file(type=%x)\n", input, e.type);
        return 1;
    }
    if (e.type == ET_REL)
        make_module(&e, entry, stripped || full || fixed);
    if (module)
        print_module(&e);
    if (e.type == ET_EXEC && (stripped || full)) {
        fprintf(stderr, "Error: Cannot generate IRX file.  '%s' file type is ET_EXEC.\n", input);
        return 1;
    }
    if (full)
        elf_write(&e, full);
    if (stripped) {
        elf_strip(&e);
        remove_first(&e, SHT_MIPS_DEBUG);
        elf_write(&e, stripped);
    }
    /* Errors for the address -t gives are reported without -f, too. */
    if (e.type == ET_IRX && (fixed || base != NO_ADDRESS))
        fix_address(&e, base);
    if (fixed)
        elf_write(&e, fixed);
    return 0;
}
