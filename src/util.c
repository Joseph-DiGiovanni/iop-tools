/* Memory, files, options and little-endian words.

   Copyright (c) 2026 Joseph DiGiovanni
   SPDX-License-Identifier: MIT */

#include "util.h"

#include <stdlib.h>
#include <string.h>

static void *checked(void *p)
{
    if (!p) {
        fputs("out of memory\n", stderr);
        exit(1);
    }
    return p;
}

void *xmalloc(size_t n)
{
    return checked(malloc(n ? n : 1));
}

void *xcalloc(size_t n, size_t size)
{
    return checked(calloc(n ? n : 1, size));
}

void *xrealloc(void *p, size_t n)
{
    return checked(realloc(p, n ? n : 1));
}

char *xstrdup(const char *s)
{
    size_t n = strlen(s) + 1;
    return memcpy(xmalloc(n), s, n);
}

void *grow(void *p, size_t n, size_t *cap, size_t size)
{
    if (n < *cap)
        return p;
    *cap = *cap ? *cap * 2 : 16;
    return xrealloc(p, *cap * size);
}

int file_read(const char *name, struct file *f)
{
    FILE *fp = fopen(name, "rb");
    size_t cap = 0, got;

    f->p = NULL;
    f->len = 0;
    if (!fp)
        return 0;
    do {
        cap = cap ? cap * 2 : 65536;
        f->p = xrealloc(f->p, cap);
        got = fread(f->p + f->len, 1, cap - 1 - f->len, fp);
        f->len += got;
    } while (f->len == cap - 1);
    f->p[f->len] = 0;
    fclose(fp);
    return 1;
}

int next_option(int *i, int argc, char **argv, const char *spec, char **arg)
{
    char *a;
    const char *s;

    if (*i >= argc)
        return -1;
    a = argv[(*i)++];
    *arg = a;
    if (a[0] != '-')
        return 0;
    if (a[1] == 0 || a[1] == ':' || !(s = strchr(spec, a[1])))
        return '?';
    if (s[1] == ':') {
        if (a[2])
            *arg = a + 2;
        else if (*i < argc)
            *arg = argv[(*i)++];
        else
            return '?';
    } else {
        *arg = a + 2;
    }
    return a[1];
}

uint32_t flag_value(const char *arg)
{
    return *arg ? parse_hex(arg) : 1;
}

uint32_t parse_hex(const char *s)
{
    int minus = s[strspn(s, " \t\n\v\f\r")] == '-';
    unsigned long long v = strtoull(s, NULL, 16);

    if ((minus ? 0 - v : v) > 0xffffffffu)
        return 0xffffffffu;
    return (uint32_t)v;
}

uint32_t align_up(uint32_t v, uint32_t align)
{
    return (v + align - 1) & ~(align - 1);
}

const char *value_name(const struct value_name *t, uint32_t value)
{
    static char unknown[16];

    for (; t->name; t++)
        if (t->value == value)
            return t->name;
    sprintf(unknown, "? 0x%x", (unsigned int)value);
    return unknown;
}

uint32_t get16(const unsigned char *p)
{
    return p[0] | (uint32_t)p[1] << 8;
}

uint32_t get32(const unsigned char *p)
{
    return get16(p) | get16(p + 2) << 16;
}

void put16(unsigned char *p, uint32_t v)
{
    p[0] = v & 0xff;
    p[1] = v >> 8 & 0xff;
}

void put32(unsigned char *p, uint32_t v)
{
    put16(p, v);
    put16(p + 2, v >> 16);
}

void seek_to(FILE *fp, uint32_t off)
{
    if (off <= INT32_MAX)
        fseek(fp, (long)off, SEEK_SET);
}

void write_at(FILE *fp, uint32_t off, const void *p, size_t len)
{
    seek_to(fp, off);
    fwrite(p, 1, len, fp);
}

void write_zeros(FILE *fp, size_t len)
{
    static const char zeros[4096];

    for (; len > sizeof zeros; len -= sizeof zeros)
        if (fwrite(zeros, 1, sizeof zeros, fp) != sizeof zeros)
            return;
    fwrite(zeros, 1, len, fp);
}
