/* Memory, files, options and little-endian words.

   Copyright (c) 2026 Joseph DiGiovanni
   SPDX-License-Identifier: MIT */

#ifndef UTIL_H
#define UTIL_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* A table of imports or exports in a module starts with one of these
   words, then a zero word, the version and flags halfwords and eight
   characters of the library's name.  Imports go on with a stub of two
   instructions for each entry, whose second holds its number, and end
   with two zero words; exports with the entries' addresses and end with
   a zero word. */
#define EXPORT_MAGIC 0x41c00000u
#define IMPORT_MAGIC 0x41e00000u
#define LIBNAME_MAX 8
#define TABLE_HEAD 20           /* bytes before the first entry */

void *xmalloc(size_t n);
void *xcalloc(size_t n, size_t size);
void *xrealloc(void *p, size_t n);
char *xstrdup(const char *s);

/* Make room in *P, an array of *CAP elements of SIZE bytes, for one more
   than the N in use. */
void *grow(void *p, size_t n, size_t *cap, size_t size);

/* The contents of a file, with at least one NUL after them.  Returns 0
   if it cannot be opened; a directory reads as empty. */
struct file {
    unsigned char *p;
    size_t len;
};
int file_read(const char *name, struct file *f);

/* The next command line argument that is one of the option letters of
   SPEC ("ab:": -a, and -b with a value, attached or in the next
   argument), or 0 for an argument that is no option, with *ARG set, for -a
   to what is attached to it.  Returns -1 at the end and '?' for a bad
   option. */
int next_option(int *i, int argc, char **argv, const char *spec, char **arg);

/* The value of an option that has ARG attached: a hexadecimal number, or 1
   if there is nothing. */
uint32_t flag_value(const char *arg);

/* The hexadecimal number at the start of S, all ones if it does not fit. */
uint32_t parse_hex(const char *s);

/* V, or the next multiple of ALIGN, a power of two, after it. */
uint32_t align_up(uint32_t v, uint32_t align);

/* The name of VALUE in the table T, which ends with a NULL name, or "? 0x"
   and the number: that is overwritten by the next one. */
struct value_name {
    uint32_t value;
    const char *name;
};
const char *value_name(const struct value_name *t, uint32_t value);

uint32_t get16(const unsigned char *p);
uint32_t get32(const unsigned char *p);
void put16(unsigned char *p, uint32_t v);
void put32(unsigned char *p, uint32_t v);

/* Go to the offset OFF of FP, or stay where FP is if that is too large. */
void seek_to(FILE *fp, uint32_t off);

/* Write LEN bytes there. */
void write_at(FILE *fp, uint32_t off, const void *p, size_t len);

/* Write LEN zeros to FP. */
void write_zeros(FILE *fp, size_t len);

#endif
