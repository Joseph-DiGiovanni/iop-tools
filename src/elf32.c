/* Little-endian 32-bit MIPS ELF files, held as lists of sections and
   symbols.

   Copyright (c) 2026 Joseph DiGiovanni
   SPDX-License-Identifier: MIT */

#include "elf32.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mdebug.h"
#include "util.h"

#define PART_ALIGN 16
#define SECTION_SLACK 32
#define ENTRIES_MAX 0x2000000   /* bytes of symbols or relocations that may
                                   go on after the end of the file */

/* Symbols have addresses, SYMBOL_STEP apart.  From there on are the words of
   a symbol, and nothing up to the next: relocations can change the address
   of their symbols, and the symbol then has the words found there.  They can
   change only some bytes of it, and names can be looked for in a table of
   addresses: hardly any byte is 0. */
#define SYMBOL_BASE 0x09312348u
#define SYMBOL_STEP 0x760
#define SYMBOLS_MAX ((UINT32_MAX - SYMBOL_BASE) / SYMBOL_STEP)
#define SYMBOL_NEAR 64
enum {
    SYMBOL_NAME = 0, SYMBOL_VALUE = 4, SYMBOL_BYTES = 8, SYMBOL_INFO = 12,
    SYMBOL_STRING = 16, SYMBOL_BIND = 24, SYMBOL_TYPE = 28, SYMBOL_SECTION = 32,
    SYMBOL_REFS = 36, SYMBOL_INDEX = 20, SYMBOL_SIZE = 44
};

const struct place elf_places[] = {
    {".reginfo", PART_NONE}, {".iopmod", PART_NONE},
    {".init", PART_TEXT}, {".rel.init", PART_NONE},
    {".text", PART_TEXT}, {".rel.text", PART_NONE},
    {".fini", PART_TEXT}, {".rel.fini", PART_NONE},
    {".rodata", PART_DATA}, {".rel.rodata", PART_NONE},
    {".rodata1", PART_DATA}, {".rel.rodata1", PART_NONE},
    {".data", PART_DATA}, {".rel.data", PART_NONE},
    {".data1", PART_DATA}, {".rel.data1", PART_NONE},
    {".sdata", PART_DATA}, {".rel.sdata", PART_NONE},
    {".lit8", PART_DATA}, {".lit4", PART_DATA},
    {".sbss", PART_BSS}, {".bss", PART_BSS},
    {".mdebug", PART_NONE}, {".shstrtab", PART_NONE},
    {".symtab", PART_NONE}, {".strtab", PART_NONE},
    {NULL, PART_NONE}
};

unsigned char *section_data(size_t size)
{
    return xcalloc(size + SECTION_SLACK, 1);
}

/* Reading. */

static void bad_file(const char *name, const char *what)
{
    fprintf(stderr, "%s: %s\n", name, what);
    exit(1);
}

size_t elf_extent(const struct section *s)
{
    if (s->relocs)
        return elf_entries(s) * (size_t)RELOC_SIZE;
    if (s->type == SHT_SYMTAB)
        return s->nsyms * (size_t)4;
    if (s->debug && s->size < MDEBUG_SIZE)
        return MDEBUG_SIZE;
    return s->size + (size_t)SECTION_SLACK - 4;
}

/* The string at OFF of the string table T, or "" if it is not in it. */
static const char *string_at(const struct section *t, uint32_t off)
{
    return t && t->data && off < elf_extent(t) ? (const char *)t->data + off : "";
}

int elf_section_symbol(const struct symbol *y)
{
    return y->type == STT_SECTION && !y->name;
}

uint32_t elf_entries(const struct section *s)
{
    return s->entsize && s->data ? s->size / s->entsize : 0;
}

unsigned char *file_part(const struct file *f, uint32_t off, size_t size)
{
    unsigned char *p = section_data(size);

    if (off < f->len)
        memcpy(p, f->p + off, size < f->len - off ? size : f->len - off);
    return p;
}

static struct section *section_at(const struct elf *e, uint32_t index)
{
    index &= 0x3fffffff;        /* offsets in a table of pointers have 32 bits */
    return index < e->nsects ? e->sect[index] : NULL;
}

/* The bytes of the entry I of S, SIZE of them, whatever size S says that
   entries have: they are cut or end with zeros. */
static void read_entry(const struct section *s, uint32_t i, unsigned char *p, size_t size)
{
    memset(p, 0, size);
    memcpy(p, s->data + i * (size_t)s->entsize, s->entsize < size ? s->entsize : size);
}

struct section *elf_symtab(const struct elf *e)
{
    unsigned int i;

    for (i = 1; i < e->nsects; i++)
        if (e->sect[i]->type == SHT_SYMTAB)
            return e->sect[i];
    return NULL;
}

/* A symbol, zeros but for its address. */
static struct symbol *new_symbol(struct elf *e)
{
    struct symbol *y = xcalloc(1, sizeof *y);

    if (e->npool == SYMBOLS_MAX) {
        fputs("Too many symbols\n", stderr);
        exit(1);
    }
    e->pool = grow(e->pool, e->npool, &e->cappool, sizeof *e->pool);
    y->address = SYMBOL_BASE + e->npool * SYMBOL_STEP;
    e->pool[e->npool++] = y;
    return y;
}

struct symbol *elf_add_symbol(struct elf *e, struct section *t)
{
    t->syms = xrealloc(t->syms, (t->nsyms + 1) * sizeof *t->syms);
    return t->syms[t->nsyms++] = new_symbol(e);
}

/* The words of the symbol Y at P.  Those that stand for its name and
   section are any numbers too large for an offset. */
static void put_symbol(unsigned char *p, const struct symbol *y)
{
    put32(p + SYMBOL_NAME, y->name_off);
    put32(p + SYMBOL_VALUE, y->value);
    put32(p + SYMBOL_BYTES, y->size);
    p[SYMBOL_INFO] = y->info;
    p[SYMBOL_INFO + 1] = y->other;
    put16(p + SYMBOL_INFO + 2, y->shndx);
    put32(p + SYMBOL_BIND, y->bind);
    put32(p + SYMBOL_TYPE, y->type);
    put32(p + SYMBOL_STRING, y->name ? SYMBOL_BASE - 0x100 : 0);
    put32(p + SYMBOL_SECTION, y->sect ? SYMBOL_BASE - 0x200 : 0);
    put32(p + SYMBOL_REFS, y->refs);
    put32(p + SYMBOL_INDEX, y->index);
}

static void get_symbol(struct symbol *y, const unsigned char *p)
{
    y->name_off = get32(p + SYMBOL_NAME);
    y->value = get32(p + SYMBOL_VALUE);
    y->size = get32(p + SYMBOL_BYTES);
    y->info = p[SYMBOL_INFO];
    y->other = p[SYMBOL_INFO + 1];
    y->shndx = get16(p + SYMBOL_INFO + 2);
    y->bind = get32(p + SYMBOL_BIND);
    y->type = get32(p + SYMBOL_TYPE);
    y->refs = get32(p + SYMBOL_REFS);
    y->index = get32(p + SYMBOL_INDEX);
}

/* The symbol whose words are at ADDRESS or less than SYMBOL_NEAR bytes
   from there, with *AT set to that distance, or NULL. */
static struct symbol *symbol_near(const struct elf *e, uint32_t address, int *at)
{
    uint32_t from = address - SYMBOL_BASE + SYMBOL_NEAR;

    *at = (int)(from % SYMBOL_STEP) - SYMBOL_NEAR;
    return *at < SYMBOL_NEAR && from / SYMBOL_STEP < e->npool ? e->pool[from / SYMBOL_STEP] : NULL;
}

struct symbol *elf_symbol_at(struct elf *e, uint32_t address)
{
    unsigned char p[2 * SYMBOL_NEAR + SYMBOL_SIZE] = {0};
    struct symbol *y;
    int at;

    y = symbol_near(e, address, &at);
    if (!y || at == 0)
        return y;
    put_symbol(p + SYMBOL_NEAR, y);
    y = xcalloc(1, sizeof *y);
    get_symbol(y, p + SYMBOL_NEAR + at);
    y->address = address;
    return y;
}

void elf_update_symbols(struct elf *e, struct section *t)
{
    unsigned int i;

    for (i = 0; i < t->nsyms; i++) {
        struct symbol *y = t->syms[i];
        int at;

        if (symbol_near(e, y->address, &at) != y)
            *y = *elf_symbol_at(e, y->address);
    }
}

void elf_store_symbol(struct elf *e, const struct symbol *y)
{
    unsigned char p[2 * SYMBOL_NEAR + SYMBOL_SIZE] = {0};
    struct symbol *z;
    int at;

    z = symbol_near(e, y->address, &at);
    if (!z || z == y)
        return;
    put_symbol(p + SYMBOL_NEAR, z);
    put_symbol(p + SYMBOL_NEAR + at, y);
    get_symbol(z, p + SYMBOL_NEAR);
}

void elf_add_refs(struct elf *e, uint32_t address, uint32_t n)
{
    unsigned char p[2 * SYMBOL_NEAR + SYMBOL_SIZE] = {0}, *refs;
    struct symbol *y;
    int at;

    y = symbol_near(e, address, &at);
    if (!y)
        return;
    put_symbol(p + SYMBOL_NEAR, y);
    refs = p + SYMBOL_NEAR + at + SYMBOL_REFS;
    put32(refs, get32(refs) + n);
    get_symbol(y, p + SYMBOL_NEAR);
}

void elf_put_addresses(struct section *t)
{
    unsigned int i;

    free(t->data);
    t->data = section_data(t->nsyms * (size_t)4 > t->size ? t->nsyms * (size_t)4 : t->size);
    for (i = 0; i < t->nsyms; i++)
        put32(t->data + i * (size_t)4, t->syms[i]->address);
}

void elf_take_addresses(struct elf *e, struct section *t)
{
    unsigned int i;

    for (i = 0; i < t->nsyms; i++) {
        uint32_t address = get32(t->data + i * (size_t)4);

        if (address != t->syms[i]->address)
            t->syms[i] = elf_symbol_at(e, address);
        if (!t->syms[i])
            t->syms[i] = new_symbol(e);
    }
}

/* Read the symbols of the table T.  Their addresses take its place, also
   for names that are looked for in it. */
static void read_symbols(struct elf *e, struct section *t)
{
    uint32_t i, num = elf_entries(t);
    struct section from = *t;

    if (t->data)
        t->data = section_data(num * (size_t)4 > t->size ? num * (size_t)4 : t->size);
    for (i = 0; i < num; i++) {
        struct symbol *y = elf_add_symbol(e, t);
        unsigned char p[SYM_SIZE];

        put32(t->data + i * (size_t)4, y->address);
        read_entry(&from, i, p, sizeof p);
        y->name_off = get32(p);
        if (y->name_off != 0)
            y->name = xstrdup(string_at(t->link, y->name_off));
        y->value = get32(p + 4);
        y->size = get32(p + 8);
        y->info = p[12];
        y->bind = p[12] >> 4;
        y->type = p[12] & 15;
        y->other = p[13];
        y->shndx = get16(p + 14);
        if (y->shndx != SHN_UNDEF && y->shndx < SHN_LORESERVE)
            y->sect = section_at(e, y->shndx);
    }
    if (num == 0)
        elf_add_symbol(e, t);
    free(from.data);
}

uint32_t elf_symbol_address(const struct section *t, uint32_t index)
{
    if (t && t->type == SHT_SYMTAB)
        return index < t->nsyms ? t->syms[index]->address : 0;
    if (t && t->relocs)
        return index < elf_entries(t) * (RELOC_SIZE / 4) ? get32(t->data + index * (size_t)4) : 0;
    return 0;
}

/* Make the records of the relocations of S. */
static void read_relocs(struct elf *e, struct section *s)
{
    uint32_t i, num = elf_entries(s);
    unsigned char *data = section_data(num * (size_t)RELOC_SIZE), *to = data;

    for (i = 0; i < num; i++, to += RELOC_SIZE) {
        unsigned char p[REL_SIZE];
        uint32_t address;

        read_entry(s, i, p, sizeof p);
        address = elf_symbol_address(s->link, get32(p + 4) >> 8);
        memcpy(to, p, sizeof p);
        put32(to + RELOC_SYMBOL, address);
        put32(to + RELOC_TYPE, p[4]);
        elf_add_refs(e, address, 1);
    }
    free(s->data);
    s->data = data;
    s->relocs = 1;
}

/* Where the program headers are.  Headers whose offset cannot be sought are
   read where the headers before them end. */
static uint32_t segments_at(const struct elf *e)
{
    return e->phoff <= INT32_MAX ? e->phoff : EHDR_SIZE;
}

static uint32_t sections_at(const struct elf *e)
{
    if (e->shoff <= INT32_MAX)
        return e->shoff;
    return e->phnum && e->phentsize ? segments_at(e) + e->phnum * PHDR_SIZE : EHDR_SIZE;
}

static void read_sections(struct elf *e, const struct file *f, unsigned int num)
{
    unsigned char *heads, *h;
    unsigned int i;

    if (num == 0 || e->shentsize == 0)
        return;
    heads = h = file_part(f, sections_at(e), num * (size_t)SHDR_SIZE);
    e->sect = xcalloc(num, sizeof *e->sect);
    for (i = 0; i < num; i++, h += SHDR_SIZE) {
        struct section *s = xcalloc(1, sizeof *s);

        s->name_off = get32(h);
        s->type = get32(h + 4);
        s->flags = get32(h + 8);
        s->addr = s->old_addr = get32(h + 12);
        s->off = get32(h + 16);
        s->size = get32(h + 20);
        s->link_index = get32(h + 24);
        s->info = get32(h + 28);
        s->align = get32(h + 32);
        s->entsize = get32(h + 36);
        if ((s->type == SHT_REL || s->type == SHT_SYMTAB) && s->size > ENTRIES_MAX
            && s->size > f->len && s->size <= INT32_MAX)
            s->size = f->len;
        if (s->type == SHT_MIPS_DEBUG && s->off > 0 && s->size > 0 && s->size <= INT32_MAX)
            mdebug_read(s, f);
        else if (s->type == SHT_NOBITS && s->size <= INT32_MAX)
            s->data = section_data(s->size);
        else if (s->type != SHT_MIPS_DEBUG && s->size <= INT32_MAX
                 && ((s->off > 0 && s->off <= INT32_MAX) || s->size == 0))
            s->data = file_part(f, s->off, s->size);
        e->sect[e->nsects++] = s;
    }
    free(heads);
    e->shstrtab = section_at(e, e->shstrndx);
    for (i = 0; i < e->nsects; i++) {
        struct section *s = e->sect[i];

        if (s->type == SHT_SYMTAB || s->type == SHT_RELA || s->type == SHT_HASH
            || s->type == SHT_DYNAMIC || s->type == SHT_REL)
            s->link = section_at(e, s->link_index);
        if (s->type == SHT_RELA || s->type == SHT_REL)
            s->target = section_at(e, s->info);
    }
    for (i = 0; i < e->nsects; i++)
        if (e->sect[i]->type == SHT_SYMTAB)
            read_symbols(e, e->sect[i]);
    for (i = 0; i < e->nsects; i++)
        if (e->sect[i]->type == SHT_REL && e->sect[i]->data)
            read_relocs(e, e->sect[i]);
    for (i = 0; i < e->nsects; i++)
        e->sect[i]->name = xstrdup(string_at(e->shstrtab, e->sect[i]->name_off));
}

static void read_segments(struct elf *e, const struct file *f, unsigned int num)
{
    unsigned char *heads, *p;
    unsigned int i, k;

    if (num == 0)
        return;
    heads = p = file_part(f, segments_at(e), num * (size_t)PHDR_SIZE);
    e->nsegs = num;
    e->seg = xcalloc(num, sizeof *e->seg);
    for (i = 0; i < num; i++, p += PHDR_SIZE) {
        struct segment *g = &e->seg[i];

        g->type = get32(p);
        g->off = get32(p + 4);
        g->vaddr = get32(p + 8);
        g->paddr = get32(p + 12);
        g->filesz = get32(p + 16);
        g->memsz = get32(p + 20);
        g->flags = get32(p + 24);
        g->align = get32(p + 28);
        for (k = 1; k < e->nsects && !g->first; k++) {
            struct section *s = e->sect[k];

            /* Sections without contents may stand at the offset, too. */
            if (g->type == PT_IOPMOD ? s->type == SHT_IOPMOD
                : g->type == PT_MIPS_REGINFO ? s->type == SHT_MIPS_REGINFO
                : g->type == PT_LOAD && s->off == g->off && s->size && s->type != SHT_NOBITS)
                g->first = s;
        }
    }
    free(heads);
}

void elf_read(struct elf *e, const char *name)
{
    struct file f;
    unsigned char h[EHDR_SIZE] = {0};

    memset(e, 0, sizeof *e);
    if (!file_read(name, &f)) {
        fprintf(stderr, "`%s' can't open\n", name);
        exit(1);
    }
    memcpy(h, f.p, f.len < sizeof h ? f.len : sizeof h);
    if (memcmp(h, "\177ELF", 4) != 0)
        bad_file(name, "not elf format");
    if (h[4] != 1 || h[5] != 1 || h[6] != 1)
        bad_file(name, "Not 32-bit object or Not little endian or Invalid Elf version");
    memcpy(e->ident, h, sizeof e->ident);
    e->type = get16(h + 16);
    e->machine = get16(h + 18);
    e->version = get32(h + 20);
    e->entry = get32(h + 24);
    e->phoff = get32(h + 28);
    e->shoff = get32(h + 32);
    e->flags = get32(h + 36);
    e->ehsize = get16(h + 40);
    e->phentsize = get16(h + 42);
    e->phnum = get16(h + 44);
    e->shentsize = get16(h + 46);
    e->shnum = get16(h + 48);
    e->shstrndx = get16(h + 50);
    if (e->machine != EM_MIPS)
        bad_file(name, "not EM_MIPS");
    if (e->phentsize && e->phentsize != PHDR_SIZE)
        bad_file(name, "Unknown program header size");
    if (e->shentsize && e->shentsize != SHDR_SIZE)
        bad_file(name, "Unknown sectoin header size");
    read_sections(e, &f, e->shnum);
    read_segments(e, &f, e->phentsize ? e->phnum : 0);
    free(f.p);
}

/* Changing. */

struct section *elf_find(const struct elf *e, const char *name)
{
    unsigned int i;

    for (i = 1; i < e->nsects; i++)
        if (strcmp(e->sect[i]->name, name) == 0)
            return e->sect[i];
    return NULL;
}

struct section *elf_add(struct elf *e, const char *name, uint32_t type)
{
    struct section *s = xcalloc(1, sizeof *s);

    if (!e->sect) {             /* section 0 stands for no section */
        e->sect = xcalloc(1, sizeof *e->sect);
        e->sect[0] = xcalloc(1, sizeof *e->sect[0]);
        e->sect[0]->name = xstrdup("");
        e->nsects = 1;
    }
    s->name = xstrdup(name);
    s->type = type;
    s->align = 1;
    e->sect = xrealloc(e->sect, (e->nsects + 1) * sizeof *e->sect);
    e->sect[e->nsects++] = s;
    return s;
}

/* The first symbol of the table T for a section named as S is, but for
   those with an index, which have one already; NULL if there is none. */
static struct symbol *section_symbol(const struct section *t, const struct section *s)
{
    unsigned int i;

    for (i = 1; i < t->nsyms; i++) {
        struct symbol *y = t->syms[i];

        if (!y->index && y->sect && elf_section_symbol(y) && strcmp(y->sect->name, s->name) == 0)
            return y;
    }
    return NULL;
}

void elf_sort_symbols(struct elf *e, struct section *t)
{
    struct symbol **syms;
    unsigned int i, k, n = 1;

    if (!t)
        return;
    elf_update_symbols(e, t);
    syms = xmalloc((t->nsyms + 1) * sizeof *syms);
    for (i = 0; i < t->nsyms; i++)
        t->syms[i]->index = 0;
    syms[0] = t->syms[0];
    for (k = 1; k < e->nsects; k++) {
        struct symbol *y = section_symbol(t, e->sect[k]);

        if (y) {
            y->index = 1;
            syms[n++] = y;
        }
    }
    for (i = 1; i < n; i++)
        syms[i]->index = 0;
    for (k = 0; k < 2; k++) {
        for (i = 1; i < t->nsyms; i++) {
            struct symbol *y = t->syms[i];

            if (!elf_section_symbol(y) && (y->bind != STB_LOCAL) == k)
                syms[n++] = y;
        }
    }
    free(t->syms);
    t->syms = syms;
    t->nsyms = n;
    t->size = n * t->entsize;
    t->info = 1;
    for (i = 0; i < n; i++)
        if (syms[i]->bind == STB_LOCAL || elf_section_symbol(syms[i]))
            t->info = i + 1;
}

void elf_remove(struct elf *e, struct section *s)
{
    unsigned int i, n;

    for (i = n = 0; i < e->nsects; i++)
        if (e->sect[i] != s)
            e->sect[n++] = e->sect[i];
    e->nsects = n;
}

void elf_strip(struct elf *e)
{
    struct section *t = elf_symtab(e);
    unsigned int i, n;

    if (!t)
        return;
    elf_update_symbols(e, t);
    for (i = n = 1; i < t->nsyms; i++)
        if (t->syms[i]->refs > 0)
            t->syms[n++] = t->syms[i];
    t->nsyms = n;
}

struct section *elf_placed(const struct elf *e, const struct place *p)
{
    return elf_find(e, p->name);
}

void elf_sort(struct elf *e)
{
    struct section **to = xmalloc((e->nsects + 1) * sizeof *to);
    const struct place *p;
    unsigned int i, k, n = 0;

    if (e->nsects > 0)
        to[n++] = e->sect[0];
    for (p = elf_places; p->name; p++) {
        struct section *s = elf_placed(e, p);

        if (s)
            to[n++] = s;
    }
    for (i = 0; i < e->nsects; i++) {
        for (k = 0; k < n && to[k] != e->sect[i]; k++)
            ;
        if (k == n)
            to[n++] = e->sect[i];
    }
    free(e->sect);
    e->sect = to;
}

/* Writing. */

/* Zeros for LEN bytes of strings in S, which .mdebug's header fits in if S
   has its type. */
static unsigned char *strings_data(const struct section *s, size_t len)
{
    return section_data(s->type == SHT_MIPS_DEBUG && len < MDEBUG_HEAD ? MDEBUG_HEAD : len);
}

/* Make the contents of the section header string table. */
static void make_shstrtab(struct elf *e)
{
    size_t len = 1;
    unsigned int i;

    if (!e->shstrtab)
        return;
    for (i = 1; i < e->nsects; i++)
        len += strlen(e->sect[i]->name) + 1;
    free(e->shstrtab->data);
    e->shstrtab->data = strings_data(e->shstrtab, len);
    e->shstrtab->debug = NULL;
    e->shstrtab->size = len;
    len = 1;
    for (i = 1; i < e->nsects; i++) {
        struct section *s = e->sect[i];

        s->name_off = len;
        strcpy((char *)e->shstrtab->data + len, s->name);
        len += strlen(s->name) + 1;
    }
}

/* The offset of the string NAME in the string table T, where it is added
   if it is not among the strings that HASH (MASK + 1 offsets, 0 if free)
   finds. */
static uint32_t add_string(struct section *t, uint32_t *hash, uint32_t mask, const char *name)
{
    uint32_t h = 5381;
    const char *c;

    for (c = name; *c; c++)
        h = h * 33 + (unsigned char)*c;
    for (h &= mask; hash[h]; h = (h + 1) & mask)
        if (strcmp((const char *)t->data + hash[h], name) == 0)
            return hash[h];
    hash[h] = t->size;
    strcpy((char *)t->data + t->size, name);
    t->size += strlen(name) + 1;
    return hash[h];
}

/* Make the string table of the symbol table T. */
static void make_strtab(struct section *t)
{
    struct section *strtab = t->link;
    size_t len = 1;
    unsigned int i;
    uint32_t mask = 15, *hash;

    for (i = 1; i < t->nsyms; i++)
        len += t->syms[i]->name ? strlen(t->syms[i]->name) + 1 : 0;
    free(strtab->data);
    strtab->data = strings_data(strtab, len);
    strtab->debug = NULL;
    strtab->size = 1;
    while (mask < 2 * (size_t)t->nsyms)
        mask = mask * 2 + 1;
    hash = xcalloc((size_t)mask + 1, sizeof *hash);
    for (i = 1; i < t->nsyms; i++)
        if (t->syms[i]->name)
            t->syms[i]->name_off = add_string(strtab, hash, mask, t->syms[i]->name);
    free(hash);
}

/* Make the tables of symbols and strings.  Strings in the place of symbols
   replace them, and those of symbols the names of sections. */
static void make_tables(struct elf *e)
{
    unsigned int i, k;

    for (i = 1; i < e->nsects; i++) {
        struct section *s = e->sect[i];

        if (s->type != SHT_SYMTAB || !s->link || !s->nsyms)
            continue;
        elf_sort_symbols(e, s);
        for (k = 1; k < s->nsyms; k++) {
            s->syms[k]->index = k;
            elf_store_symbol(e, s->syms[k]);
        }
        elf_update_symbols(e, s);
    }
    make_shstrtab(e);
    for (i = 1; i < e->nsects; i++) {
        struct section *s = e->sect[i];

        if (s->type == SHT_SYMTAB && s->link && s->nsyms) {
            make_strtab(s);
            if (s->link == s || e->shstrtab == s)
                s->nsyms = 0;
        }
    }
}

/* The contents of the symbol table T in the file. */
static unsigned char *make_symbols(const struct section *t)
{
    unsigned char *data = section_data(t->nsyms * (size_t)SYM_SIZE), *p = data;
    unsigned int i;

    for (i = 0; i < t->nsyms; i++, p += SYM_SIZE) {
        const struct symbol *y = t->syms[i];

        put32(p, y->name_off);
        put32(p + 4, y->value);
        put32(p + 8, y->size);
        p[12] = y->info;
        p[13] = y->other;
        put16(p + 14, y->sect ? y->sect->index : y->shndx);
    }
    return data;
}

/* The relocations of S as they are in a file. */
static unsigned char *make_relocs(struct elf *e, const struct section *s)
{
    uint32_t i, num = elf_entries(s);
    unsigned char *data = section_data(num * (size_t)REL_SIZE), *p = data;

    for (i = 0; i < num; i++, p += REL_SIZE) {
        const unsigned char *r = s->data + i * (size_t)RELOC_SIZE;
        const struct symbol *y = elf_symbol_at(e, get32(r + RELOC_SYMBOL));

        put32(p, get32(r + RELOC_OFFSET));
        put32(p + 4, (y ? y->index << 8 : 0) | r[RELOC_TYPE]);
    }
    return data;
}

/* Put the header of S at H. */
static void put_header(unsigned char *h, const struct section *s)
{
    put32(h, s->name_off);
    put32(h + 4, s->type);
    put32(h + 8, s->flags);
    put32(h + 12, s->addr);
    put32(h + 16, s->off);
    put32(h + 20, s->size);
    put32(h + 24, s->link ? s->link->index : s->link_index);
    put32(h + 28, s->target ? s->target->index : s->info);
    put32(h + 32, s->align);
    put32(h + 36, s->entsize);
}

/* Give S the next offset after AT.  Returns the end of its contents. */
static uint32_t put_section(struct section *s, uint32_t at)
{
    at = align_up(at, s->align);
    if (s->type == SHT_MIPS_DEBUG && s->data)
        mdebug_move(s, at);
    s->off = at;
    s->laid = 1;
    return s->type == SHT_NOBITS ? at : at + s->size;
}

/* Place the sections in the file: those that have a place in a module, up
   to the names of the sections, the section headers, and the others. */
static void lay_out(struct elf *e)
{
    uint32_t at = EHDR_SIZE + e->nsegs * PHDR_SIZE;
    const struct place *p;
    enum part part = PART_NONE;
    unsigned int i;

    for (i = 0; i < e->nsects; i++)
        e->sect[i]->laid = 0;
    for (p = elf_places; strcmp(p->name, ".symtab") != 0; p++) {
        struct section *s = elf_placed(e, p);

        if (strncmp(p->name, ".rel.", 5) == 0)
            continue;
        if (p->part != part && p->part != PART_NONE)
            at = align_up(at, PART_ALIGN);
        part = p->part;
        if (s)
            at = put_section(s, at);
    }
    if (e->sect) {
        e->shoff = align_up(at, 4);
        at = e->shoff + e->nsects * SHDR_SIZE;
    }
    if (e->sect && e->sect[0]->type == SHT_MIPS_DEBUG && e->sect[0]->data)
        mdebug_move(e->sect[0], e->sect[0]->off);
    for (i = 1; i < e->nsects; i++)
        if (!e->sect[i]->laid)
            at = put_section(e->sect[i], at);
    for (i = 0; i < e->nsegs; i++) {
        struct segment *g = &e->seg[i];

        if (g->first) {
            g->off = g->first->off;
            g->vaddr = g->first->addr;
        }
    }
}

/* Write the contents of the section S to FP. */
static void write_section(struct elf *e, const struct section *s, FILE *fp)
{
    unsigned char *data = NULL;
    size_t len = s->size;

    if (s->type == SHT_NOBITS || !s->data || s->off == 0 || s->off > INT32_MAX)
        return;
    if (s->type == SHT_MIPS_DEBUG) {
        mdebug_write(s, fp);
        return;
    }
    if (s->relocs) {
        data = make_relocs(e, s);
        len = elf_entries(s) * (size_t)REL_SIZE;
    } else if (s->type == SHT_SYMTAB) {
        data = make_symbols(s);
        len = (elf_entries(s) < s->nsyms ? elf_entries(s) : s->nsyms) * (size_t)SYM_SIZE;
    }
    write_at(fp, s->off, data ? data : s->data, len);
    free(data);
}

int elf_write(struct elf *e, const char *name)
{
    FILE *fp;
    unsigned char *heads, *h;
    size_t len;
    unsigned int i;
    int ok;

    for (i = 0; i < e->nsects; i++)
        e->sect[i]->index = i;
    make_tables(e);
    lay_out(e);
    fp = fopen(name, "wb");
    if (!fp) {
        fprintf(stderr, "%s: %s\n", name, strerror(errno));
        return 0;
    }

    heads = h = xcalloc(EHDR_SIZE + e->nsegs * PHDR_SIZE, 1);
    memcpy(h, e->ident, sizeof e->ident);
    put16(h + 16, e->type);
    put16(h + 18, e->machine);
    put32(h + 20, e->version);
    put32(h + 24, e->entry);
    put32(h + 28, e->nsegs ? EHDR_SIZE : e->phoff);
    put32(h + 32, e->shoff);
    put32(h + 36, e->flags);
    put16(h + 40, e->ehsize);
    put16(h + 42, e->nsegs ? PHDR_SIZE : e->phentsize);
    put16(h + 44, e->nsegs ? e->nsegs : e->phnum);
    put16(h + 46, e->sect ? SHDR_SIZE : e->shentsize);
    put16(h + 48, e->sect ? e->nsects : e->shnum);
    if (e->shstrtab && e->shstrtab->index)
        e->shstrndx = e->shstrtab->index;
    put16(h + 50, e->shstrndx);
    h += EHDR_SIZE;
    for (i = 0; i < e->nsegs; i++, h += PHDR_SIZE) {
        const struct segment *g = &e->seg[i];

        put32(h, g->type);
        put32(h + 4, g->off);
        put32(h + 8, g->vaddr);
        put32(h + 12, g->paddr);
        put32(h + 16, g->filesz);
        put32(h + 20, g->memsz);
        put32(h + 24, g->flags);
        put32(h + 28, g->align);
    }
    write_at(fp, 0, heads, h - heads);
    free(heads);

    len = e->nsects * (size_t)SHDR_SIZE;
    heads = h = xcalloc(len, 1);
    for (i = 0; i < e->nsects; i++)
        put_header(h + i * (size_t)SHDR_SIZE, e->sect[i]);
    if (e->sect)
        write_at(fp, e->shoff, heads, len);
    free(heads);

    for (i = 0; i < e->nsects; i++)
        write_section(e, e->sect[i], fp);
    ok = !ferror(fp);
    if (fclose(fp) != 0)
        ok = 0;
    if (!ok)
        fprintf(stderr, "%s: %s\n", name, strerror(errno));
    return ok;
}

/* Printing. */

static const struct value_name file_types[] = {
    {0, "ET_NONE"}, {1, "ET_REL"}, {2, "ET_EXEC"}, {3, "ET_DYN"}, {4, "ET_CORE"},
    {0xff80, "ET_SCE_IOPRELEXEC"}, {0, NULL}
};
static const struct value_name versions[] = {{0, "EV_NONE"}, {1, "EV_CURRENT"}, {0, NULL}};
static const struct value_name segment_types[] = {
    {0, "PT_NULL"}, {1, "PT_LOAD"}, {2, "PT_DYNAMIC"}, {3, "PT_INTERP"}, {4, "PT_NOTE"},
    {5, "PT_SHLIB"}, {6, "PT_PHDR"}, {0x70000000, "PT_MIPS_REGINFO"},
    {0x70000001, "PT_MIPS_RTPROC"}, {0x70000080, "PT_SCE_IOPMOD"}, {0, NULL}
};
static const struct value_name section_types[] = {
    {0, "SHT_NULL"}, {1, "SHT_PROGBITS"}, {2, "SHT_SYMTAB"}, {3, "SHT_STRTAB"},
    {4, "SHT_RELA"}, {5, "SHT_HASH"}, {6, "SHT_DYNAMIC"}, {7, "SHT_NOTE"},
    {8, "SHT_NOBITS"}, {9, "SHT_REL"}, {10, "SHT_SHLIB"}, {11, "SHT_DYNSYM"},
    {0x70000000, "SHT_MIPS_LIBLIST"}, {0x70000002, "SHT_MIPS_CONFLICT"},
    {0x70000003, "SHT_MIPS_GPTAB"}, {0x70000004, "SHT_MIPS_UCODE"},
    {0x70000005, "SHT_MIPS_DEBUG"}, {0x70000006, "SHT_MIPS_REGINFO"},
    {0x70000080, "SHT_SCE_IOPMOD"}, {0, NULL}
};

static const struct value_name reloc_types[] = {
    {R_MIPS_NONE, "R_MIPS_NONE"}, {R_MIPS_16, "R_MIPS_16"}, {R_MIPS_32, "R_MIPS_32"},
    {R_MIPS_REL32, "R_MIPS_REL32"}, {R_MIPS_26, "R_MIPS_26"}, {R_MIPS_HI16, "R_MIPS_HI16"},
    {R_MIPS_LO16, "R_MIPS_LO16"}, {R_MIPS_GPREL16, "R_MIPS_GPREL16"},
    {R_MIPS_LITERAL, "R_MIPS_LITERAL"}, {9, "R_MIPS_GOT16"}, {10, "R_MIPS_PC16"},
    {11, "R_MIPS_CALL16"}, {R_MIPS_GPREL32, "R_MIPS_GPREL32"},
    {R_MIPS_GOT_HI16, "R_MIPS_GOTHI16"}, {R_MIPS_GOT_LO16, "R_MIPS_GOTLO16"},
    {R_MIPS_CALL_HI16, "R_MIPS_CALLHI16"}, {R_MIPS_CALL_LO16, "R_MIPS_CALLLO16"}, {0, NULL}
};
static const struct value_name symbol_binds[] = {
    {STB_LOCAL, "STB_LOCAL"}, {STB_GLOBAL, "STB_GLOBAL"}, {2, "STB_WEAK"}, {0, NULL}
};
static const struct value_name symbol_types[] = {
    {STT_NOTYPE, "STT_NOTYPE"}, {STT_OBJECT, "STT_OBJECT"}, {2, "STT_FUNC"},
    {STT_SECTION, "STT_SECTION"}, {4, "STT_FILE"}, {0, NULL}
};
static const struct value_name symbol_sections[] = {
    {SHN_UNDEF, "SHN_UNDEF"}, {0xff00, "SHN_MIPS_ACOMMON"}, {0xff01, "SHN_MIPS_TEXT"},
    {0xff02, "SHN_MIPS_DATA"}, {0xff03, "SHN_MIPS_SCOMMON"}, {0xff04, "SHN_MIPS_SUNDEFINED"},
    {SHN_RADDR, "SHN_RADDR"}, {SHN_ABS, "SHN_ABS"}, {SHN_COMMON, "SHN_COMMON"}, {0, NULL}
};

static void dump_segments(const struct elf *e)
{
    unsigned int i;

    if (e->nsegs)
        puts(" Program header");
    for (i = 0; i < e->nsegs; i++) {
        const struct segment *g = &e->seg[i];

        printf(" %2u: p_type=%s, p_offset=0x%06x, p_vaddr,p_paddr=0x%06x,0x%06x\n"
               "     p_filesz=0x%06x, p_memsiz=0x%06x, p_align=%d\n"
               "     p_flags=0x%08x ( %s%s%s)\n",
               i, value_name(segment_types, g->type), g->off, g->vaddr, g->paddr,
               g->filesz, g->memsz, (int)g->align, g->flags,
               g->flags & 1 ? "PF_X " : "", g->flags & 2 ? "PF_W " : "",
               g->flags & 4 ? "PF_R " : "");
    }
}

static void dump_section(const struct section *s, unsigned int num)
{
    printf(" %2u: %-12s sh_name=0x%04x sh_type=%s\n"
           "        sh_flas=0x%08x ( %s%s%s%s)\n"
           "        sh_addr,sh_offset,sh_size=0x%06x,0x%06x,0x%06x, sh_addralign=%2d\n"
           "        sh_link=0x%08x, sh_info=0x%08x, sh_entsize=0x%02x(%d)\n",
           num, s->name, s->name_off, value_name(section_types, s->type), s->flags,
           s->flags & SHF_WRITE ? "SHF_WRITE " : "", s->flags & SHF_ALLOC ? "SHF_ALLOC " : "",
           s->flags & SHF_EXECINSTR ? "SHF_EXECINSTR " : "",
           s->flags & 0x10000000 ? "SHF_MIPS_GPREL " : "",
           s->addr, s->off, s->size, (int)s->align, s->link_index, s->info, s->entsize,
           (int)s->entsize);
    if (s->type == SHT_MIPS_REGINFO && s->data)
        printf("        gpmask=0x08lx, cprmask=%08x,%08x,%08x,%08x\n"
               "        gp=0x%08x\n",
               get32(s->data), get32(s->data + 4), get32(s->data + 8), get32(s->data + 16),
               get32(s->data + 20));
    if (s->type == SHT_IOPMOD && s->data)
        printf("        moduleinfo=0x%08x, entry=0x%08x, gpvalue=0x%08x\n"
               "        text_size=0x%08x, data_size=0x%08x, bss_size=0x%08x\n",
               get32(s->data), get32(s->data + 4), get32(s->data + 8), get32(s->data + 12),
               get32(s->data + 16), get32(s->data + 20));
}

/* The relocations of the section S. */
static void dump_relocs(struct elf *e, const struct section *s)
{
    uint32_t i;

    puts("   ###: r_offset  r_type                r_sym\n"
         "   ---  --------  --------------------  -----------------------------------");
    for (i = 0; i < elf_entries(s); i++) {
        const unsigned char *p = s->data + i * (size_t)RELOC_SIZE;
        uint32_t type = get32(p + RELOC_TYPE);
        const struct symbol *y = elf_symbol_at(e, get32(p + RELOC_SYMBOL));

        printf("   %3u: 0x%06x  0x%02x %-16s 0x%03x", (unsigned int)i, get32(p + RELOC_OFFSET),
               type, value_name(reloc_types, type), get32(p + RELOC_INFO) >> 8);
        if (y && y->sect && y->type == STT_SECTION)
            printf("[%s]\n", y->sect->name);
        else
            printf(" %s\n", y && y->name ? y->name : "");
    }
}

/* The symbols of the table T. */
static void dump_symbols(const struct elf *e, const struct section *t)
{
    unsigned int i, k;

    puts("   ###: name       bind       type        st_value   st_size st_shndx\n"
         "   ---  ----------- ---------- ----------- ---------- ------ ------------------");
    for (i = 1; i < t->nsyms; i++) {
        const struct symbol *y = t->syms[i];
        const char *name = y->name ? y->name : "<no name>";
        const char *type = value_name(symbol_types, y->type);

        printf("   %3u: %-11s%s", i, name, strlen(name) > 11 ? "\n                    " : " ");
        printf("%-10s %-11s 0x%08x 0x%04x", value_name(symbol_binds, y->bind), type, y->value,
               y->size);
        for (k = 0; k < e->nsects && e->sect[k] != y->sect; k++)
            ;
        if (y->sect)
            printf(" %2u '%s'", k, y->sect->name);
        else
            printf(" %s(0x%x)", value_name(symbol_sections, y->shndx), y->shndx);
        if (y->other)
            printf("  st_other=0x%x", y->other);
        putchar('\n');
    }
}

static void dump_headers(const struct elf *e)
{
    const char *version = value_name(versions, e->version);

    printf(" Elf header\n"
           "   e_ident = 0x7f+\"ELF\", class = ELFCLASS32, encode = ELFDATA2LSB\n"
           "             version = EV_CURRENT\n"
           "   e_type = %s, e_machine = EM_MIPS, e_version = %s\n"
           "   e_entry = 0x%08x,  e_phoff = 0x%08x, e_shoff = 0x%08x\n"
           "   e_flags = 0x%08x %s%s%s\n"
           "   e_ehsize = 0x%04x,  e_phentsize = 0x%04x, e_phnum = 0x%04x\n"
           "   e_shentsize = 0x%04x, e_shnum = 0x%04x, e_shstrndx = 0x%04x\n",
           value_name(file_types, e->type), version, e->entry, e->phoff, e->shoff, e->flags,
           e->flags & 1 ? "EF_MIPS_NOREORDER " : "", e->flags & 2 ? "EF_MIPS_PIC" : "",
           e->flags & 4 ? "EF_MIPS_CPIC" : "",
           e->ehsize, e->phentsize, e->phnum, e->shentsize, e->shnum, e->shstrndx);
    dump_segments(e);
    if (e->sect)
        puts(" Section header");
}

void elf_dump(struct elf *e, uint32_t what)
{
    unsigned int i;

    if (what & DUMP_HEADERS)
        dump_headers(e);
    for (i = 1; i < e->nsects; i++) {
        const struct section *s = e->sect[i];
        int relocs = s->type == SHT_REL && what & DUMP_RELOCS;

        if (relocs || what & DUMP_HEADERS)
            dump_section(s, i);
        if (relocs && elf_entries(s) > 0)
            dump_relocs(e, s);
        if (s->type == SHT_SYMTAB && s->nsyms > 1 && what & DUMP_SYMBOLS)
            dump_symbols(e, s);
        if (s->debug && what & DUMP_DEBUG)
            mdebug_dump(s);
    }
}
