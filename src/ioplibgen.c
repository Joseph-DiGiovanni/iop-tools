/* ioplibgen: make the import stubs, ILB file and export table of a
   library from its description.

   Copyright (c) 2026 Joseph DiGiovanni
   SPDX-License-Identifier: MIT

   A description is text, one statement a line, words separated by spaces
   and tabs, '#' starting a comment:

       Libname name                 up to eight characters
       Version 1.2                  each part 1 to 255
       Flags ...                    accepted, without effect
       Entry[/level] symbol [function]

   Entries are numbered in order.  SYMBOL is the name importers call,
   FUNCTION (SYMBOL if not given) the library's own.  LEVEL is one digit,
   0 if not given: the stubs and the ILB file have the entries of -l's
   level and below; the export table has a function that only returns in
   the place of those above -L's level. */

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ilb.h"
#include "util.h"

#define LINE_SIZE 300           /* a longer line is cut in several */
#define ENTRIES_MIN 4           /* those the system calls */

struct entry {
    char *symbol, *function;
    int level;
};

static struct entry *entries;
static size_t nentries, capentries;
static char *libname;
static unsigned int version;

static void usage(const char *prog)
{
    printf("%s ($Revision: 1.8 $)\n"
           "  Usage:\n"
           "  \t%s [options] <libtablefile> \n"
           "\toptions:\n"
           "\t\t-l <openlevel>\n"
           "\t\t-L <entrylevel>\n"
           "\t\t-s <stub-asm-source>\n"
           "\t\t-d <stub-ilb-data>\n"
           "\t\t-e <entry-source>\n"
           "\n", prog, prog);
    exit(1);
}

static void bad_line(const char *file, int line, const char *what)
{
    fprintf(stderr, "%s:%d %s\n", file, line, what);
    exit(1);
}

/* Read the version WORD, "major.minor".  Returns 0 if it is illegal. */
static int parse_version(const char *word)
{
    char *end;
    unsigned long major, minor;

    major = strtoul(word, &end, 10);
    if (end == word || *end != '.')
        return 0;
    word = end + 1;
    minor = strtoul(word, &end, 10);
    if (end == word || *end || major - 1 > 254 || minor - 1 > 254)
        return 0;
    version = major << 8 | minor;
    return 1;
}

static void add_entry(char **word, int words, int level)
{
    struct entry *e;

    entries = grow(entries, nentries, &capentries, sizeof *entries);
    e = &entries[nentries++];
    e->symbol = xstrdup(word[1]);
    e->function = words > 2 ? xstrdup(word[2]) : e->symbol;
    e->level = level;
}

static void read_table(const char *name)
{
    FILE *fp = fopen(name, "r");
    char line[LINE_SIZE];
    int num = 0;

    if (!fp) {
        fprintf(stderr, "\"%s\" can't open\n", name);
        exit(1);
    }
    while (fgets(line, sizeof line, fp)) {
        char *word[4], *p;
        int words = 0;

        num++;
        line[strcspn(line, "#\n")] = 0;
        for (p = strtok(line, " \t"); p && words < 4; p = strtok(NULL, " \t"))
            word[words++] = p;
        if (words == 0)
            continue;
        if (strcmp(word[0], "Flags") == 0)
            continue;
        if (strcmp(word[0], "Libname") == 0 && words == 2) {
            if (strlen(word[1]) > LIBNAME_MAX)
                bad_line(name, num, "Too long lib name");
            free(libname);
            libname = xstrdup(word[1]);
        } else if (strcmp(word[0], "Version") == 0 && words == 2) {
            if (!parse_version(word[1]))
                bad_line(name, num, "illegal 'Version'");
        } else if (strcmp(word[0], "Entry") == 0 && (words == 2 || words == 3)) {
            add_entry(word, words, 0);
        } else if (strncmp(word[0], "Entry/", 6) == 0 && (words == 2 || words == 3)) {
            if (!isdigit((unsigned char)word[0][6]))
                bad_line(name, num, "Illegal level");
            add_entry(word, words, word[0][6] - '0');
        } else {
            bad_line(name, num, "Unknown format");
        }
    }
    fclose(fp);
    if (nentries == 0) {
        fprintf(stderr, "%s: empty Entries\n", name);
        exit(1);
    }
    if (nentries < ENTRIES_MIN) {
        fprintf(stderr, "%s: number of Entries less than %d\n", name, ENTRIES_MIN);
        exit(1);
    }
}

/* Open an output file, "-" being the standard output. */
static FILE *output(const char *name)
{
    FILE *fp = strcmp(name, "-") == 0 ? stdout : fopen(name, "wb");

    if (!fp)
        fprintf(stderr, "\"%s\" can't open\n", name);
    return fp;
}

static void output_end(FILE *fp)
{
    if (fp != stdout)
        fclose(fp);
}

static void table_head(FILE *fp)
{
    size_t i;

    fprintf(fp, "\t.short\t0x%04x\t\t/* version */\n"
                "\t.short\t0x0000\t\t/* flags */\n"
                "\t.ascii\t\"%s", version, libname);
    for (i = strlen(libname); i < LIBNAME_MAX; i++)
        fputs("\\0", fp);
    fputs("\"\n\t.align\t2\n\n", fp);
}

/* Write the import stubs.  Returns the number of entries in them. */
static size_t write_stubs(FILE *fp, int level)
{
    size_t i, n = 0;

    fprintf(fp, "\t.text\n\t.set noreorder\n"
                "\t.globl\t%s_stub\n%s_stub:\n"
                "\t.word\t0x%08x\t/* stub magic */\n\t.word\t0\n",
            libname, libname, IMPORT_MAGIC);
    table_head(fp);
    for (i = 0; i < nentries; i++) {
        if (entries[i].level > level)
            continue;
        fprintf(fp, "\t.globl\t\t%s\n%s:\n\tj\t$31\n\taddiu\t$0, $0, %lu\n\n",
                entries[i].symbol, entries[i].symbol, (unsigned long)i);
        n++;
    }
    fputs("\t.word\t0\n\t.word\t0\n\n", fp);
    return n;
}

static size_t write_ilb(FILE *fp, int level, const char *comment)
{
    size_t i, n = 0;

    if (comment)
        fprintf(fp, ILB_HEAD " [%s]\n", comment);
    else
        fputs(ILB_HEAD " $Id$\n", fp);
    fprintf(fp, "L %s\nV 0x%04x\nF 0x0000\n",
            libname ? libname : "(null)", version);
    for (i = 0; i < nentries; i++) {
        if (entries[i].level > level)
            continue;
        fprintf(fp, "E %03lu %s\n", (unsigned long)i, entries[i].symbol);
        n++;
    }
    return n;
}

static void write_exports(FILE *fp, int level)
{
    size_t i;
    int retonly = 0;

    fprintf(fp, "\t.text\n\t.set noreorder\n"
                "\t.globl\t%s_entry\n%s_entry:\n"
                "\t.word\t0x%08x\n\t.word\t0\n", libname, libname, EXPORT_MAGIC);
    table_head(fp);
    for (i = 0; i < nentries; i++) {
        if (entries[i].level > level) {
            fputs("\t.word\t\t_retonly\n", fp);
            retonly = 1;
        } else {
            fprintf(fp, "\t.extern\t\t%s\n\t.word\t\t%s\n",
                    entries[i].function, entries[i].function);
        }
    }
    fputs("\n\t.word\t0\n\n", fp);
    if (retonly)
        fputs("_retonly:\tj\t$31\n\tnop\n\n", fp);
}

/* A level given to -l or -L: with the top bit set it is below any. */
static int parse_level(const char *s)
{
    uint32_t v = parse_hex(s);

    return v > INT_MAX ? -1 : (int)v;
}

static void need_libname(const char *table)
{
    if (!libname) {
        fprintf(stderr, "%s: no Libname\n", table);
        exit(1);
    }
}

static void check_some(size_t n, const char *name)
{
    if (n == 0) {
        fprintf(stderr, "\"%s\" empty entrys\n", name);
        exit(1);
    }
}

int main(int argc, char **argv)
{
    const char *table = NULL, *stubs = NULL, *ilb = NULL, *exports = NULL;
    const char *comment = NULL;
    int open_level = 0, entry_level = INT_MAX;
    int tables = 0, i = 1, c;
    char *arg;
    FILE *fp;

    while ((c = next_option(&i, argc, argv, "c:l:L:s:d:e:v", &arg)) != -1) {
        switch (c) {
        case 'c': comment = arg; break;
        case 'v': break;                /* accepted, without effect */
        case 'l': open_level = parse_level(arg); break;
        case 'L': entry_level = parse_level(arg); break;
        case 's': stubs = arg; break;
        case 'd': ilb = arg; break;
        case 'e': exports = arg; break;
        case 0:
            table = arg;
            tables++;
            break;
        default:
            usage(argv[0]);
        }
    }
    if (tables > 1)
        fputs("Too many input file\n", stderr);
    if (tables != 1)
        usage(argv[0]);
    read_table(table);

    if (stubs && (fp = output(stubs))) {
        size_t n;

        need_libname(table);
        n = write_stubs(fp, open_level);
        output_end(fp);
        check_some(n, ilb ? ilb : "(null)");
    }
    if (ilb && (fp = output(ilb))) {
        size_t n = write_ilb(fp, open_level, comment);

        output_end(fp);
        check_some(n, ilb);
    }
    if (exports && (fp = output(exports))) {
        need_libname(table);
        write_exports(fp, entry_level);
        output_end(fp);
    }
    return 0;
}
