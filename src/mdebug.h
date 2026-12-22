/* The section .mdebug: ECOFF debugging information.

   Copyright (c) 2026 Joseph DiGiovanni
   SPDX-License-Identifier: MIT

   A symbolic header of 96 bytes gives the number of elements and the file
   offset of each of the tables that follow it. */

#ifndef MDEBUG_H
#define MDEBUG_H

#include <stdio.h>

#include "elf32.h"

#define MDEBUG_HEAD 96
#define MDEBUG_SIZE (MDEBUG_HEAD + 11 * 4)  /* with an address of each table */

/* Read the section S of the file F: the header to S->data and the tables,
   wherever they are in the file, to S->debug. */
void mdebug_read(struct section *s, const struct file *f);

/* Set the offsets of the tables of S, whose own is TO.  That of the
   optimization symbols stays: they have the place they had.  Strings in the
   place of the contents, with S->debug NULL, are taken for the header. */
void mdebug_move(struct section *s, uint32_t to);

/* Write S to FP. */
void mdebug_write(const struct section *s, FILE *fp);

/* Print the contents of the section S. */
void mdebug_dump(const struct section *s);

#endif
