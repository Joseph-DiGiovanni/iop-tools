/* ILB files: the entries of a library, for the makers of import stubs.

   Copyright (c) 2026 Joseph DiGiovanni
   SPDX-License-Identifier: MIT */

#include "ilb.h"

#include <stdio.h>
#include <string.h>

#include "util.h"

#define ENTRY_NAME 6            /* column of an E line's symbol */

int ilb_is(const unsigned char *p, size_t len)
{
    return len >= strlen(ILB_HEAD) && memcmp(p, ILB_HEAD, strlen(ILB_HEAD)) == 0;
}

/* End the line LINE with a NUL.  The rest of the text stays as it is until
   its line is read. */
static void end_line(char *line, const char *end)
{
    while (line < end && *line != 0 && *line != '\n' && *line != '\r')
        line++;
    *line = 0;
}

/* The line after LINE, without control characters before it (nor other
   bytes from 0x80, but a tab stays); NULL at END. */
static char *next_line(char *line, const char *end)
{
    line += strlen(line);
    while (line < end && *line != '\t' && (*line < ' ' || (unsigned char)*line >= 0x80))
        line++;
    if (line == end)
        return NULL;
    end_line(line, end);
    return line;
}

int ilb_parse(struct ilb *lib, char *p, size_t len)
{
    char *end = p + len, *s;
    char name[256];
    unsigned int v;

    memset(lib, 0, sizeof *lib);
    end_line(p, end);
    if (!(s = next_line(p, end)) || sscanf(s, "L %255s", name) != 1)
        return 0;
    if (!(s = next_line(s, end)) || sscanf(s, "V 0x%4x", &v) != 1)
        return 0;
    lib->version = v;
    if (!(s = next_line(s, end)) || sscanf(s, "F 0x%4x", &v) != 1)
        return 0;
    lib->flags = v;

    while ((s = next_line(s, end)) && *s == 'E') {
        struct ilb_entry *e;
        int num;

        if (sscanf(s, "E %3d", &num) != 1)
            return 0;
        lib->entry = grow(lib->entry, lib->entries, &lib->cap, sizeof *lib->entry);
        e = &lib->entry[lib->entries++];
        e->num = num;
        /* A shorter line leaves the symbol to the line after it. */
        e->name = s + ENTRY_NAME <= end ? s + ENTRY_NAME : "";
    }
    lib->name = xstrdup(name);
    return 1;
}
