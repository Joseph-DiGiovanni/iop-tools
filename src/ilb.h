/* ILB files: the entries of a library, for the makers of import stubs.

   Copyright (c) 2026 Joseph DiGiovanni
   SPDX-License-Identifier: MIT

   An ILB file is text, one record a line:

       #IOP-ILB# $Id$      the first nine characters mark the format;
                           ioplibgen -c TEXT writes [TEXT] after them
       L name              the library's name
       V 0x0102            its version, 1.2
       F 0x0000            its flags
       E 000 symbol        entry number, in decimal, and symbol; the
                           symbol starts at the seventh character

   L, V and F stand in this order; the first other line after the E lines
   ends the file. */

#ifndef ILB_H
#define ILB_H

#include <stddef.h>
#include <stdint.h>

#define ILB_HEAD "#IOP-ILB#"

struct ilb_entry {
    int num;
    const char *name;
};

struct ilb {
    char *name;
    uint32_t version, flags;
    struct ilb_entry *entry;
    size_t entries;
    size_t cap;
};

/* Does the text P (LEN characters) start as an ILB file? */
int ilb_is(const unsigned char *p, size_t len);

/* Read the ILB file text P, LEN characters and a NUL, which is changed
   and must be kept.  Returns 0 if a line is malformed. */
int ilb_parse(struct ilb *lib, char *p, size_t len);

#endif
