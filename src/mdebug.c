/* The section .mdebug: ECOFF debugging information.

   Copyright (c) 2026 Joseph DiGiovanni
   SPDX-License-Identifier: MIT */

#include "mdebug.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

/* The tables of the symbolic header in .mdebug, in the order they are
   kept in: the header's fields that hold the number of elements and the
   file offset, and an element's size. */
enum table_number {
    T_LINES, T_DENSE, T_PROCS, T_SYMBOLS, T_OPTIMIZATION, T_AUX, T_STRINGS, T_EXTERNAL_STRINGS,
    T_FILES, T_INDIRECT, T_EXTERNALS, TABLES
};
static const struct {
    unsigned char count, offset, size;
} debug_tables[TABLES] = {
    {8, 12, 1}, {16, 20, 8}, {24, 28, 52}, {32, 36, 12}, {40, 44, 12}, {48, 52, 4}, {56, 60, 1},
    {64, 68, 1}, {72, 76, 72}, {80, 84, 4}, {88, 92, 16}
};

/* A table whose count relocations raise is written with zeros after it, but
   not with more than this. */
#define GROWTH_MAX 0x100000

/* Relocations of a table's address can take it out of the memory in use:
   MEMORY_PART bytes at a time, of which MEMORY_START come before what is
   read from the file. */
#define MEMORY_PART 0x21000
#define MEMORY_START 0x1f00

/* The tables of a symbolic header.  Only the first HELD of the SIZE bytes,
   up to the end of the file, are at P; the others are zeros. */
struct table {
    unsigned char *p;           /* NULL if there is none */
    uint32_t n;                 /* whole elements */
    uint32_t size, held;
    uint32_t place;             /* about where it is in its part of memory */
    int placed;                 /* had an offset when they were set */
};
struct debug {
    struct table t[TABLES];
};

/* A number that stands for the address of the table T.  The numbers of the
   tables follow the header, where relocations may change them, or some
   bytes of them: none is 0, so that small changes leave the others alone. */
static uint32_t address_of(int t)
{
    return 0x08054240 + (uint32_t)t * 0x100000;
}

void mdebug_read(struct section *s, const struct file *f)
{
    unsigned char *head;
    int t;

    head = file_part(f, s->off, MDEBUG_HEAD);
    s->data = section_data(s->size > MDEBUG_SIZE ? s->size : MDEBUG_SIZE);
    memcpy(s->data, head, MDEBUG_HEAD);
    free(head);
    s->debug = xcalloc(1, sizeof *s->debug);
    for (t = 0; t < TABLES; t++) {
        uint32_t off = get32(s->data + debug_tables[t].offset);
        uint32_t size = get32(s->data + debug_tables[t].count) * debug_tables[t].size;
        struct table *table = &s->debug->t[t];
        size_t left = off < f->len ? f->len - off : 0;

        if (off == 0 || off > INT32_MAX || size > INT32_MAX)
            continue;
        put32(s->data + MDEBUG_HEAD + 4 * t, address_of(t));
        table->n = size / debug_tables[t].size;
        table->size = size;
        left += debug_tables[t].size - 1;
        left -= left % debug_tables[t].size;
        table->held = size < left ? size : (uint32_t)left;
        table->place = (MEMORY_START + (off < f->len ? off : (uint32_t)f->len)) % MEMORY_PART;
        table->p = file_part(f, off, table->held);
    }
}

void mdebug_move(struct section *s, uint32_t to)
{
    int t;

    to += MDEBUG_HEAD;
    for (t = 0; t < TABLES; t++) {
        int placed = (int32_t)get32(s->data + debug_tables[t].offset) > 0;

        if (s->debug)
            s->debug->t[t].placed = placed;
        if (!placed)
            continue;
        if (t != T_OPTIMIZATION)
            put32(s->data + debug_tables[t].offset, to);
        to += get32(s->data + debug_tables[t].count) * debug_tables[t].size;
    }
}

/* Write SIZE bytes from SHIFT on of the table T to FP, zeros for those that
   are not in it, but nothing if there is no memory. */
static void write_table(FILE *fp, const struct table *t, int32_t shift, uint32_t size)
{
    uint32_t from = shift > 0 ? (uint32_t)shift : 0, before = shift < 0 ? 0 - (uint32_t)shift : 0;
    uint32_t n;

    if (before > t->place || from >= MEMORY_PART - t->place)
        return;
    if (before > size)
        before = size;
    size -= before;
    n = from < t->held ? t->held - from : 0;
    if (n > size)
        n = size;
    write_zeros(fp, before);
    if (n > 0)
        fwrite(t->p + from, 1, n, fp);
    write_zeros(fp, size - n);
}

void mdebug_write(const struct section *s, FILE *fp)
{
    int t;

    for (t = 0; s->debug && t < TABLES; t++) {
        const struct table *table = &s->debug->t[t];
        uint32_t size = get32(s->data + debug_tables[t].count) * debug_tables[t].size;

        if (!table->placed)
            continue;
        if (size > INT32_MAX)
            size = 0;
        else if (size > table->size && size - table->size > GROWTH_MAX)
            size = table->size;
        seek_to(fp, get32(s->data + debug_tables[t].offset));
        write_table(fp, table, (int32_t)(get32(s->data + MDEBUG_HEAD + 4 * t) - address_of(t)),
                    size);
    }
    write_at(fp, s->off, s->data, MDEBUG_HEAD);
}

/* Printing. */

static const struct value_name symbol_types[] = {
    {0, "stNil"}, {1, "stGlobal"}, {2, "stStatic"}, {3, "stParam"}, {4, "stLocal"},
    {5, "stLabel"}, {6, "stProc"}, {7, "stBlock"}, {8, "stEnd"}, {9, "stMember"},
    {10, "stTypedef"}, {11, "stFile"}, {12, "stRegReloc"}, {13, "stForward"},
    {14, "stStaticProc"}, {15, "stConstant"}, {16, "stStaParam"}, {26, "stStruct"},
    {27, "stUnion"}, {28, "stEnum"}, {34, "stIndirect"}, {60, "stStr"}, {61, "stNumber"},
    {62, "stExpr"}, {63, "stType"}, {0, NULL}
};
static const struct value_name storage_classes[] = {
    {0, "scNil"}, {1, "scText"}, {2, "scData"}, {3, "scBss"}, {4, "scRegister"},
    {5, "scAbs"}, {6, "scUndef"}, {7, "scCdbLocal"}, {8, "scBits"}, {9, "scCdbSystem"},
    {10, "scRegImage"}, {11, "scInfo"}, {12, "scUserStruct"}, {13, "scSData"},
    {14, "scSBss"}, {15, "scRData"}, {16, "scVar"}, {17, "scCommon"}, {18, "scSCommon"},
    {19, "scVarRegister"}, {20, "scVariant"}, {21, "scSUndefined"}, {22, "scInit"},
    {23, "scBasedVar"}, {24, "scXData"}, {25, "scPData"}, {26, "scFini"}, {27, "scRConst"},
    {0, NULL}
};

/* Whether the table T has the element I.  Offsets in a table have 32 bits. */
static int has_element(const struct debug *d, enum table_number t, uint32_t i)
{
    uint32_t size = debug_tables[t].size;

    return d->t[t].size >= size && i * size <= d->t[t].size - size;
}

/* The element I of the table T, zeros if it is not in it. */
static const unsigned char *element(const struct debug *d, enum table_number t, uint32_t i)
{
    static const unsigned char none[72];
    uint32_t at = i * debug_tables[t].size;

    return has_element(d, t, i) && at < d->t[t].held ? d->t[t].p + at : none;
}

/* Whether the element I of the table T is in it or in the memory around it.
   Lists do not end with their table. */
static int in_reach(const struct debug *d, enum table_number t, uint32_t i)
{
    const struct table *table = &d->t[t];
    uint32_t at = i * debug_tables[t].size;

    return table->p && (has_element(d, t, i) || at < MEMORY_PART - table->place
                        || 0 - at <= table->place);
}

static const char *string_of(const struct debug *d, enum table_number t, uint32_t i)
{
    if (!d->t[t].p && i == 0)
        return "(null)";
    return (const char *)element(d, t, i);
}

static void dump_strings(const struct debug *d, enum table_number t, const char *title)
{
    uint32_t i, n = 0;

    if (d->t[t].n == 0)
        return;
    printf("\n  %s\n", title);
    for (i = 0; i < d->t[t].n; i += strlen(string_of(d, t, i)) + 1)
        printf("   %3u(%5u): %s\n", (unsigned int)n++, (unsigned int)i, string_of(d, t, i));
}

/* Print the type and storage class of the symbol at P, the type in WIDTH
   columns. */
static void dump_kind(const unsigned char *p, int width)
{
    uint32_t bits = get32(p + 8);
    const char *class = value_name(storage_classes, bits >> 6 & 31);

    printf("0x%08x, %*s:%-*s 0x%05x", get32(p + 4), width, value_name(symbol_types, bits & 63),
           width == 8 ? 7 : 10, class, bits >> 12);
}

static void dump_externals(const struct debug *d)
{
    uint32_t i;

    if (d->t[T_EXTERNALS].n == 0)
        return;
    puts("\n  External symbols");
    for (i = 0; i < d->t[T_EXTERNALS].n; i++) {
        const unsigned char *p = element(d, T_EXTERNALS, i);

        printf("   %3u: res,ifd=%04x,%04x, ", (unsigned int)i,
               (unsigned int)(int16_t)get16(p), get16(p + 2));
        dump_kind(p + 4, 8);
        printf(" %s\n", string_of(d, T_EXTERNAL_STRINGS, get32(p + 4)));
    }
}

/* The number of elements at P, none if it is negative. */
static uint32_t count_of(const unsigned char *p)
{
    return get32(p) <= INT32_MAX ? get32(p) : 0;
}

/* The number I in the list of the elements of a file. */
static void dump_number(uint32_t i)
{
    printf("      %3u: ", (unsigned int)i);
}

/* Print what belongs to the file at F. */
static void dump_file(const struct debug *d, const unsigned char *f)
{
    uint32_t names = get32(f + 8), first = get32(f + 16), n, i;

    n = count_of(f + 20);
    if (n)
        puts("      Local symbols");
    for (i = 0; i < n && in_reach(d, T_SYMBOLS, first + i); i++) {
        const unsigned char *p = element(d, T_SYMBOLS, first + i);

        dump_number(i);
        dump_kind(p, 10);
        printf(" %s\n", string_of(d, T_STRINGS, names + get32(p)));
    }
    if ((int32_t)get32(f + 28) > 0)
        printf("      Line numbers\n        ilinBase = %d, cline= %d\n", (int)get32(f + 24),
               (int)get32(f + 28));
    if ((int32_t)get32(f + 36) > 0)
        printf("      Optimization entries\n        ioptBase = %d, copt = %d\n",
               (int)get32(f + 32), (int)get32(f + 36));
    n = get16(f + 42) <= INT16_MAX ? get16(f + 42) : 0;
    if (n)
        puts("      Procedures");
    for (i = 0; i < n && in_reach(d, T_PROCS, get16(f + 40) + i); i++) {
        const unsigned char *p = element(d, T_PROCS, get16(f + 40) + i);
        const unsigned char *y = element(d, T_SYMBOLS, first + get32(p + 4));

        dump_number(i);
        printf("0x%08x  %s\n"
               "           regmask=0x%08x, regoffset=%d, fregmask=0x%08x, fregoffset=%d\n"
               "           iopt=%d, frameoffset=%d, framereg=%d, pcreg=%d, line %d..%d\n"
               "           iline=%d, cbLineOffset=%d\n",
               get32(p), string_of(d, T_STRINGS, names + get32(y)), get32(p + 12),
               (int)get32(p + 16), get32(p + 24), (int)get32(p + 28), (int)get32(p + 20),
               (int)get32(p + 32), (int)(int16_t)get16(p + 36), (int)(int16_t)get16(p + 38),
               (int)get32(p + 40), (int)get32(p + 44), (int)get32(p + 8), (int)get32(p + 48));
    }
    n = count_of(f + 48);
    if (n)
        puts("      Auxillary symbol entries");
    for (i = 0; i < n && in_reach(d, T_AUX, get32(f + 44) + i); i++) {
        dump_number(i);
        printf("0x%08x \n", get32(element(d, T_AUX, get32(f + 44) + i)));
    }
    n = count_of(f + 56);
    if (n)
        puts("      File indirect entries");
    for (i = 0; i < n && in_reach(d, T_INDIRECT, get32(f + 52) + i); i++) {
        dump_number(i);
        printf("0x%08x \n", get32(element(d, T_INDIRECT, get32(f + 52) + i)));
    }
}

void mdebug_dump(const struct section *s)
{
    const struct debug *d = s->debug;
    const unsigned char *h = s->data;
    uint32_t i;

    printf(" Symbol header\n"
           "      magic=0x%x      vstamp=0x%x\n", (unsigned int)(int16_t)get16(h),
           (unsigned int)(int16_t)get16(h + 2));
#define H(o) (int)get32(h + (o))
    printf("      ilineMax= %4d   cbLine=       %6d    cbLineOffset=%d(0x%05x)\n",
           H(4), H(8), H(12), get32(h + 12));
    printf("      idnMax=   %4d   cbDnOffset=   %6d(0x%05x)\n", H(16), H(20), get32(h + 20));
    printf("      ipdMax=   %4d   cbPdOffset=   %6d(0x%05x)\n", H(24), H(28), get32(h + 28));
    printf("      isymMax=  %4d   cbSymOffset=  %6d(0x%05x)\n", H(32), H(36), get32(h + 36));
    printf("      ioptMax=  %4d   cbOptOffset=  %6d(0x%05x)\n", H(40), H(44), get32(h + 44));
    printf("      iauxMax=  %4d   cbAuxOffset=  %6d(0x%05x)\n", H(48), H(52), get32(h + 52));
    printf("      issMax=   %4d   cbSsOffset=   %6d(0x%05x)\n", H(56), H(60), get32(h + 60));
    printf("      issExtMax=%4d   cbSsExtOffset=%6d(0x%05x)\n", H(64), H(68), get32(h + 68));
    printf("      ifdMax=   %4d   cbFdOffset=   %6d(0x%05x)\n", H(72), H(76), get32(h + 76));
    printf("      crfd=     %4d   cbRfdOffset=  %6d(0x%05x)\n", H(80), H(84), get32(h + 84));
    printf("      iextMax=  %4d   cbExtOffset=  %6d(0x%05x)\n", H(88), H(92), get32(h + 92));
#undef H
    dump_strings(d, T_STRINGS, "Local strings");
    dump_strings(d, T_EXTERNAL_STRINGS, "External strings");
    dump_externals(d);
    puts("\n  Local informations");
    for (i = 0; i < d->t[T_FILES].n; i++) {
        const unsigned char *p = element(d, T_FILES, i);

        printf("  %3u: %-40s addr=0x%08x \n", (unsigned int)i,
               string_of(d, T_STRINGS, get32(p + 8) + get32(p + 4)), get32(p));
        dump_file(d, p);
        putchar('\n');
    }
}
