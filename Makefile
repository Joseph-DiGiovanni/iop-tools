# iop-tools: the PlayStation 2's IOP module tools.
#
#   make                    build the programs with the system C compiler
#   make CC=i686-w64-mingw32-gcc EXE=.exe   build them for Windows
#   make install PREFIX=/usr/local

CC ?= cc
CFLAGS ?= -O2
WARNINGS = -std=c99 -Wall -Wextra -pedantic
EXE ?=
PREFIX ?= /usr/local
BINDIR ?= $(PREFIX)/bin

NAMES = ioplibgen
PROGS = $(NAMES:%=%$(EXE))
OBJDIR ?= build/$(notdir $(CC))

HDRS = $(wildcard src/*.h)
COMMON = $(OBJDIR)/util.o $(OBJDIR)/ilb.o

all: $(PROGS)

%$(EXE): $(OBJDIR)/%.o $(COMMON)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $< $(COMMON)

$(OBJDIR)/%.o: src/%.c $(HDRS) | $(OBJDIR)
	$(CC) $(CFLAGS) $(WARNINGS) -c -o $@ $<

$(OBJDIR):
	mkdir -p $@

install: $(PROGS)
	mkdir -p $(DESTDIR)$(BINDIR)
	cp $(PROGS) $(DESTDIR)$(BINDIR)

clean:
	rm -rf build $(PROGS)

.PHONY: all install clean
.PRECIOUS: $(OBJDIR)/%.o
