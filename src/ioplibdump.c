/* ioplibdump: list the import and export tables of a module.

   Copyright (c) 2026 Joseph DiGiovanni
   SPDX-License-Identifier: MIT */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ilb.h"
#include "util.h"

static struct ilb *libs;
static size_t nlibs, caplibs;

static void usage(const char *prog)
{
    printf("%s ($Revision: 1.5 $)\n"
           "  Usage:\n"
           "  \t%s  <object_file>... [: <stub_ilb_data>...]\n", prog, prog);
    exit(1);
}

static void read_ilb(const char *name)
{
    struct file f;

    if (!file_read(name, &f)) {
        fprintf(stderr, "\"%s\" can't open\n", name);
        exit(1);
    }
    if (!ilb_is(f.p, f.len)) {
        fprintf(stderr, "\"%s\" unknown file format !!!\n", name);
        free(f.p);
        return;
    }
    libs = grow(libs, nlibs, &caplibs, sizeof *libs);
    /* The entries' names stay in the text. */
    if (ilb_parse(&libs[nlibs], (char *)f.p, f.len))
        nlibs++;
}

/* The word at offset AT, zero after the end of the file. */
static uint32_t word(const struct file *f, size_t at)
{
    unsigned char b[4] = {0};

    if (at < f->len)
        memcpy(b, f->p + at, f->len - at < 4 ? f->len - at : 4);
    return get32(b);
}

static void print_import(const struct ilb *lib, unsigned int num)
{
    size_t i;

    if (!lib) {
        printf("#%u ", num);
        return;
    }
    for (i = 0; i < lib->entries; i++)
        if (lib->entry[i].num == (int)num)
            break;
    printf("%s(#%u) ", i < lib->entries ? lib->entry[i].name : "?", num);
}

static void dump(const char *name)
{
    struct file f;
    size_t at;

    if (!file_read(name, &f)) {
        fprintf(stderr, "'%s' can't open", name);
        return;
    }
    printf("File: %s\n", name);
    for (at = 0; at < f.len; at += 4) {
        uint32_t magic = word(&f, at), version;
        char lib[LIBNAME_MAX + 3];
        const struct ilb *l = NULL;
        size_t i;

        if (magic != IMPORT_MAGIC && magic != EXPORT_MAGIC)
            continue;
        version = word(&f, at + 8);
        lib[0] = '"';
        put32((unsigned char *)lib + 1, word(&f, at + 12));
        put32((unsigned char *)lib + 5, word(&f, at + 16));
        lib[LIBNAME_MAX + 1] = 0;
        /* A longer name of an ILB file is cut like the table's. */
        for (i = 0; i < nlibs && !l; i++)
            if (strncmp(libs[i].name, lib + 1, LIBNAME_MAX) == 0)
                l = &libs[i];
        strcat(lib, "\"");
        printf("  %s %-10s(%u.%u)\t", magic == IMPORT_MAGIC ? "Import" : "Export",
               lib, (unsigned int)(version >> 8 & 0xff), (unsigned int)(version & 0xff));
        at += TABLE_HEAD;
        if (magic == IMPORT_MAGIC) {
            for (; word(&f, at); at += 8)
                print_import(l, word(&f, at + 4) & 0xffff);
            putchar('\n');
        } else {
            /* The first entry may be zero in an object: its relocation
               is not applied. */
            for (i = 1; word(&f, at + 4 * i); i++)
                ;
            at += 4 * i;
            printf("%lu entrise\n", (unsigned long)i);
        }
    }
    free(f.p);
}

int main(int argc, char **argv)
{
    char **objs = xmalloc(argc * sizeof *objs), *arg;
    char **ilbs = xmalloc(argc * sizeof *ilbs);
    int nobjs = 0, nilb = 0, in_ilbs = 0, i = 1, c;

    while ((c = next_option(&i, argc, argv, "dv", &arg)) != -1) {
        if (c == 'd' || c == 'v')
            continue;           /* accepted, without effect */
        if (c != 0)
            usage(argv[0]);
        if (in_ilbs)
            ilbs[nilb++] = arg;
        else if (strcmp(arg, ":") == 0)
            in_ilbs = 1;
        else
            objs[nobjs++] = arg;
    }
    if (nobjs == 0)
        usage(argv[0]);
    for (i = 0; i < nilb; i++)
        read_ilb(ilbs[i]);
    for (i = 0; i < nobjs; i++)
        dump(objs[i]);
    return 0;
}
