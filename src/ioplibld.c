/* ioplibld: make the import stubs that a link needs.

   Copyright (c) 2026 Joseph DiGiovanni
   SPDX-License-Identifier: MIT

   The symbols come from nm.  A static library's members are taken as a
   linker would, each when a symbol it defines is undefined; the symbols
   still undefined then are looked up in the ILB files. */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ilb.h"
#include "util.h"

#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#endif

/* An object file, or a member of a library. */
struct object {
    char *name;
    struct name *syms;
    size_t nsyms, capsyms;
    int linked;
};

struct name {
    char *name;
    int undefined;
};

struct archive {
    struct object *obj;
    size_t n, cap;
};

struct symbol {
    char *name;
    const struct object *def;   /* NULL while undefined */
    const struct object **ref;
    size_t nrefs, caprefs;
};

/* An entry of an ILB file. */
struct import {
    const char *name;
    const struct ilb *lib;
    int num;
    int used;
};

static const char *nm = "iop-nm";
static int verbose, debug;

static struct symbol *symbols;          /* by name */
static size_t nsymbols, capsymbols;
static struct import *imports;          /* by name */
static size_t nimports, capimports;
static struct archive *archives;
static char **dirs;
static int ndirs;

static void usage(const char *prog)
{
    printf("%s ($Revision: 1.6 $)\n"
           "  Usage:\n"
           "  \t%s [options] <object_file>... [ : <stub_ilb_data>...]\n"
           "\toptions:\n"
           "\t\t-v\n"
           "\t\t-L <lib-dir>\n"
           "\t\t-l <static-lib>\n"
           "\t\t-s <stub-source>\n"
           "\t\t--nm <nm_path>\n", prog, prog);
    exit(1);
}

static int readable(const char *name)
{
    FILE *fp = fopen(name, "rb");

    if (fp)
        fclose(fp);
    return fp != NULL;
}

/* The path of the file PREFIX NAME SUFFIX in one of the -L directories,
   or NULL. */
static char *search(const char *prefix, const char *name, const char *suffix)
{
    int i;

    for (i = 0; i < ndirs; i++) {
        size_t len = strlen(dirs[i]);
        const char *slash = len && dirs[i][len - 1] == '/' ? "" : "/";
        char *path = xmalloc(len + strlen(prefix) + strlen(name) + strlen(suffix) + 2);

        sprintf(path, "%s%s%s%s%s", dirs[i], slash, prefix, name, suffix);
        if (verbose)
            printf("  file search       %s \n", path);
        if (readable(path))
            return path;
        free(path);
    }
    return NULL;
}

/* The longest line of nm that is read at once, and its end. */
#define LINE_SIZE 160

/* The order of the names A and B: their first characters are signed. */
static int compare(const char *a, const char *b)
{
    int c = (signed char)*a - (signed char)*b;

    return c ? c : strcmp(a, b);
}

/* Does the line with the only word S, "libx.a[member.o]:", go before a
   member's symbols? */
static int is_member(const char *s)
{
    const char *open = strrchr(s, '['), *close = strrchr(s, ']'), *colon = strrchr(s, ':');

    return open && close && open < close && colon == close + 1;
}

static struct object *add_object(struct archive *a, const char *name)
{
    struct object *o;

    a->obj = grow(a->obj, a->n, &a->cap, sizeof *a->obj);
    o = &a->obj[a->n++];
    memset(o, 0, sizeof *o);
    o->name = xstrdup(name);
    return o;
}

static void rename_object(struct object *o, const char *name)
{
    free(o->name);
    o->name = xstrdup(name);
}

#ifdef _WIN32
static FILE *open_command(const char *command)
{
    return _popen(command, "r");
}

static void close_command(FILE *fp)
{
    _pclose(fp);
}
#else
static pid_t shell;

/* The output of the shell command COMMAND, NULL if it cannot be run.  Some
   popens let the shell take a command that starts with '-' for options, others
   do not; here it always does. */
static FILE *open_command(const char *command)
{
    int fd[2];
    FILE *fp;

    if (pipe(fd) != 0)
        return NULL;
    shell = fork();
    if (shell == 0) {
        dup2(fd[1], STDOUT_FILENO);
        if (fd[1] != STDOUT_FILENO)
            close(fd[1]);
        if (fd[0] != STDOUT_FILENO)
            close(fd[0]);
        execl("/bin/sh", "sh", "-c", command, (char *)NULL);
        _exit(127);
    }
    close(fd[1]);
    fp = shell > 0 ? fdopen(fd[0], "r") : NULL;
    if (!fp)
        close(fd[0]);
    return fp;
}

static void close_command(FILE *fp)
{
    fclose(fp);
    waitpid(shell, NULL, 0);
}
#endif

/* Add the symbols nm lists in FILE to A. */
static void read_symbols(struct archive *a, const char *file)
{
    static const char blanks[] = " \t\n";
    char *command = xmalloc(strlen(nm) + strlen(file) + 32), line[LINE_SIZE];
    struct object *o = add_object(a, file);
    FILE *fp;
    int members = 0;

    if (verbose)
        printf("  Read object file: %s\n", file);
    fflush(stdout);
    sprintf(command, "%s -f posix -g %s", nm, file);
    fp = open_command(command);
    free(command);
    if (!fp) {
        fprintf(stderr, "\"%s\" can't execute\n", nm);
        exit(1);
    }
    while (fgets(line, sizeof line, fp)) {
        char *name = strtok(line, blanks), *type = name ? strtok(NULL, blanks) : NULL;

        if (!type) {
            if (!name || !is_member(name)) {
                fputs("Input data unknown format !!!\n", stderr);
                break;
            }
            /* Before the first member, all symbols are its. */
            name[strlen(name) - 1] = 0;
            if (members++)
                o = add_object(a, name);
            else
                rename_object(o, name);
            continue;
        }
        o->syms = grow(o->syms, o->nsyms, &o->capsyms, sizeof *o->syms);
        o->syms[o->nsyms].name = xstrdup(name);
        o->syms[o->nsyms++].undefined = type[0] == 'U';
    }
    close_command(fp);
}

static struct symbol *find_symbol(const char *name, size_t *at)
{
    size_t lo = 0, hi = nsymbols;

    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int c = compare(name, symbols[mid].name);

        if (c == 0)
            return &symbols[mid];
        if (c < 0)
            hi = mid;
        else
            lo = mid + 1;
    }
    if (at)
        *at = lo;
    return NULL;
}

/* Take the object O into the link: a later definition of a symbol
   replaces an earlier one. */
static void link_object(struct object *o)
{
    size_t i, at;

    o->linked = 1;
    for (i = 0; i < o->nsyms; i++) {
        struct symbol *s = find_symbol(o->syms[i].name, &at);

        if (!s) {
            symbols = grow(symbols, nsymbols, &capsymbols, sizeof *symbols);
            s = &symbols[at];
            memmove(s + 1, s, (nsymbols++ - at) * sizeof *s);
            memset(s, 0, sizeof *s);
            s->name = o->syms[i].name;
        }
        if (o->syms[i].undefined) {
            s->ref = grow(s->ref, s->nrefs, &s->caprefs, sizeof *s->ref);
            s->ref[s->nrefs++] = o;
        } else {
            s->def = o;
        }
    }
}

/* Link the members of A that define an undefined symbol.  Returns the
   number of them. */
static int link_archive(struct archive *a)
{
    size_t i, k;
    int n = 0;

    for (i = 0; i < a->n; i++) {
        struct object *o = &a->obj[i];

        for (k = 0; k < o->nsyms && !o->linked; k++) {
            const struct symbol *s;

            if (!o->syms[k].undefined && (s = find_symbol(o->syms[k].name, NULL)) && !s->def) {
                link_object(o);
                n++;
            }
        }
    }
    return n;
}

/* Add the entry E of LIB.  Returns 0 if another has its symbol. */
static int add_import(const struct ilb *lib, const struct ilb_entry *e)
{
    size_t lo = 0, hi = nimports;

    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int c = compare(e->name, imports[mid].name);

        if (c == 0) {
            fprintf(stderr, "%s %d: multiple definition of `%s'\n"
                            "\t%s: first defined here\n",
                    lib->name, e->num, e->name, imports[mid].lib->name);
            return 0;
        }
        if (c < 0)
            hi = mid;
        else
            lo = mid + 1;
    }
    imports = grow(imports, nimports, &capimports, sizeof *imports);
    memmove(&imports[lo + 1], &imports[lo], (nimports++ - lo) * sizeof *imports);
    imports[lo].name = e->name;
    imports[lo].lib = lib;
    imports[lo].num = e->num;
    imports[lo].used = 0;
    return 1;
}

/* Read the ILB file NAME into the next of LIBS, unless it is malformed or
   already there. */
static void read_ilb(struct ilb *libs, char **paths, int *nlibs, char *name)
{
    char *path = readable(name) ? name : search("", name, "");
    struct ilb *lib = &libs[*nlibs];
    struct file f;
    int i;

    if (!path) {
        fprintf(stderr, "\"%s\" can't find\n", name);
        exit(1);
    }
    for (i = 0; i < *nlibs; i++) {
        if (strcmp(paths[i], path) == 0) {
            if (verbose)
                printf("  Skip ILB file: %s\n", path);
            return;
        }
    }
    if (verbose)
        printf("  Read ILB file   : %s\n", path);
    file_read(path, &f);
    if (!ilb_is(f.p, f.len)) {
        fprintf(stderr, "\"%s\" unknown file format !!!\n", path);
        free(f.p);
        return;
    }
    if (!ilb_parse(lib, (char *)f.p, f.len))
        return;
    if (strlen(lib->name) > LIBNAME_MAX)
        lib->name[LIBNAME_MAX] = 0;
    paths[(*nlibs)++] = path;
}

static void print_refs(const struct symbol *s)
{
    size_t i;

    fputs(" < ", stdout);
    for (i = 0; i < s->nrefs; i++)
        printf("%s ", s->ref[i]->name);
}

static void print_symbols(void)
{
    size_t i;

    puts("=== object file symbol list ===");
    for (i = 0; i < nsymbols; i++) {
        const struct symbol *s = &symbols[i];

        if (s->def && !verbose)
            continue;
        printf("%16s:%-24s", s->def ? s->def->name : "?", s->name);
        if (s->nrefs)
            print_refs(s);
        putchar('\n');
    }
    putchar('\n');
}

static void print_imports(void)
{
    size_t i;

    puts("=== ilb symbol list ===");
    for (i = 0; i < nimports; i++)
        printf("%-26s%s:%s\n", imports[i].name, imports[i].used ? "*" : " ",
               imports[i].lib->name);
    putchar('\n');
}

/* Mark the imports of undefined symbols.  Returns the number of symbols
   that no library has, after listing them. */
static int resolve(void)
{
    size_t i, k = 0;
    int n = 0;

    for (i = 0; i < nsymbols; i++) {
        const struct symbol *s = &symbols[i];

        if (s->def)
            continue;
        while (k < nimports && compare(imports[k].name, s->name) < 0)
            k++;
        if (k < nimports && strcmp(imports[k].name, s->name) == 0)
            imports[k].used = 1;
    }
    if (debug)
        print_imports();
    for (i = k = 0; i < nsymbols; i++) {
        const struct symbol *s = &symbols[i];

        if (s->def)
            continue;
        while (k < nimports && compare(imports[k].name, s->name) < 0)
            k++;
        if (k < nimports && strcmp(imports[k].name, s->name) == 0)
            continue;
        if (n++ == 0)
            puts(" Undefine symbols :");
        printf("    %-24s", s->name);
        print_refs(s);
        putchar('\n');
    }
    return n;
}

static void write_stubs(FILE *fp, const struct ilb *libs, int nlibs)
{
    int i;
    size_t k, m, n;

    fputs("\t.text\n\t.set noreorder\n\n", fp);
    for (i = 0; i < nlibs; i++) {
        const struct ilb *lib = &libs[i];

        for (k = n = 0; k < lib->entries; k++) {
            for (m = 0; m < nimports; m++)
                if (imports[m].used && imports[m].lib == lib && imports[m].num == lib->entry[k].num
                    && imports[m].name == lib->entry[k].name)
                    break;
            if (m == nimports)
                continue;
            if (n++ == 0) {
                size_t c;

                fprintf(fp, "/* ------------ %s ------------ */\n"
                            "\t.globl\t%s_stub\n%s_stub:\n"
                            "\t.word\t0x%08x\t/* stub magic */\n\t.word\t0\n"
                            "\t.short\t0x%04x\t\t/* version */\n"
                            "\t.short\t0x%04x\t\t/* flags */\n"
                            "\t.ascii\t\"%s", lib->name, lib->name, lib->name,
                        IMPORT_MAGIC, (unsigned int)lib->version, (unsigned int)lib->flags,
                        lib->name);
                for (c = strlen(lib->name); c < LIBNAME_MAX; c++)
                    fputs("\\0", fp);
                fputs("\"\n\t.align\t2\n\n", fp);
            }
            fprintf(fp, "\t.globl\t\t%s\n%s:\n\tj\t$31\n\taddiu\t$0, $0, %d\n\n",
                    imports[m].name, imports[m].name, imports[m].num);
        }
        if (n)
            fputs("\t.word\t0\n\t.word\t0\n\n", fp);
    }
}

/* Is the name LIST[I] also before I? */
static int given_before(char **list, int i)
{
    int k;

    for (k = 0; k < i; k++)
        if (strcmp(list[k], list[i]) == 0)
            return 1;
    return 0;
}

int main(int argc, char **argv)
{
    char **objs = xmalloc(argc * sizeof *objs), **ilbs = xmalloc(argc * sizeof *ilbs);
    char **statics = xmalloc(argc * sizeof *statics);
    int nobjs = 0, nilbs = 0, nstatics = 0, in_ilbs = 0, i = 1, k, n;
    int nlibs = 0, errors = 0;
    const char *stubs = NULL;
    struct archive objects = {0};
    struct ilb *libs;
    size_t m;
    char *arg, **paths;

    dirs = xmalloc(argc * sizeof *dirs);
    while (i < argc) {
        /* Not an option letter: the only long option. */
        if (strncmp(argv[i], "--nm", 4) == 0) {
            if (argv[i][4])
                nm = argv[i++] + 4;
            else if (i + 1 < argc)
                nm = argv[i + 1], i += 2;
            else
                usage(argv[0]);
            continue;
        }
        switch (next_option(&i, argc, argv, "dvL:l:s:", &arg)) {
        case 'd': debug = flag_value(arg); break;
        case 'v': verbose = flag_value(arg); break;
        case 'L': dirs[ndirs++] = arg; break;
        case 'l':
            statics[nstatics] = arg;
            nstatics += !given_before(statics, nstatics);
            break;
        case 's': stubs = arg; break;
        case 0:
            if (in_ilbs)
                ilbs[nilbs++] = arg;
            else if (strcmp(arg, ":") == 0)
                in_ilbs = 1;
            else
                objs[nobjs++] = arg;
            break;
        default:
            usage(argv[0]);
        }
    }
    if (nobjs == 0)
        usage(argv[0]);
    if (verbose)
        printf("%s: ($Revision: 1.6 $)\n", argv[0]);

    for (i = 0; i < nobjs; i++) {
        if (!readable(objs[i])) {
            fflush(stdout);
            fprintf(stderr, "\"%s\" can't read\n", objs[i]);
            return 1;
        }
        read_symbols(&objects, objs[i]);
    }
    archives = xcalloc(nstatics, sizeof *archives);
    for (i = 0; i < nstatics; i++) {
        char *path = search("lib", statics[i], ".a");

        if (!path) {
            fprintf(stderr, "static library \"%s\" can't find\n", statics[i]);
            return 1;
        }
        read_symbols(&archives[i], path);
        free(path);
    }
    for (m = 0; m < objects.n; m++)
        link_object(&objects.obj[m]);
    do
        for (k = nstatics, n = 0; k-- > 0;)
            n += link_archive(&archives[k]);
    while (n);
    if (debug)
        print_symbols();

    libs = xcalloc(nilbs, sizeof *libs);
    paths = xmalloc(nilbs * sizeof *paths);
    for (i = 0; i < nilbs; i++)
        read_ilb(libs, paths, &nlibs, ilbs[i]);
    for (i = 0; i < nlibs; i++)
        for (m = 0; m < libs[i].entries; m++)
            errors += !add_import(&libs[i], &libs[i].entry[m]);
    if (errors || resolve())
        return 1;
    if (stubs) {
        FILE *fp = strcmp(stubs, "-") == 0 ? stdout : fopen(stubs, "wb");

        if (!fp) {
            fprintf(stderr, "\"%s\" can't open\n", stubs);
            return 0;
        }
        write_stubs(fp, libs, nlibs);
        if (fp != stdout)
            fclose(fp);
    }
    return 0;
}
