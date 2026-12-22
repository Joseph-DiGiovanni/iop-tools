# iop-tools: the PlayStation 2's IOP module tools.
#
#   make                    build the programs with the system C compiler
#   make CC=i686-w64-mingw32-gcc EXE=.exe   build them for Windows
#   make check              run the tests
#   make install PREFIX=/usr/local

CC ?= cc
CFLAGS ?= -O2
WARNINGS = -std=c99 -Wall -Wextra -pedantic
EXE ?=
PREFIX ?= /usr/local
BINDIR ?= $(PREFIX)/bin
PYTHON ?= python3

NAMES = iopfixup ioplibgen ioplibld ioplibdump
PROGS = $(NAMES:%=%$(EXE))
OBJDIR ?= build/$(notdir $(CC))

HDRS = $(wildcard src/*.h)
COMMON = $(OBJDIR)/util.o $(OBJDIR)/ilb.o $(OBJDIR)/elf32.o $(OBJDIR)/mdebug.o

all: $(PROGS)

%$(EXE): $(OBJDIR)/%.o $(COMMON)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $< $(COMMON)

$(OBJDIR)/%.o: src/%.c $(HDRS) | $(OBJDIR)
	$(CC) $(CFLAGS) $(WARNINGS) -c -o $@ $<

$(OBJDIR):
	mkdir -p $@

# The tests compare the programs' results with the recorded ones.
check: $(PROGS)
	$(PYTHON) tests/run.py --bin . --exe "$(EXE)"

install: $(PROGS)
	mkdir -p $(DESTDIR)$(BINDIR)
	cp $(PROGS) $(DESTDIR)$(BINDIR)

clean:
	rm -rf build $(PROGS)

.PHONY: all check install clean
.PRECIOUS: $(OBJDIR)/%.o
