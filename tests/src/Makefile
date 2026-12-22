# The objects of tests/in made of these sources:
#
#   make CPP=cpp CC1=cc1 AS=iop-elf-as LD=iop-elf-ld IOPFIXUP=iopfixup

OBJS = module.o plain.o undefined.o common.o unlinked.o clash.o module.x module.irx module.rel

all: $(OBJS:%=../in/fix-%)

module.s helper.s: %.s: %.c
	$(CPP) -P $< $*.i
	$(CC1) -quiet -O2 $(FLAGS) $*.i -o $@
module.o helper.o plain.o undefined.o clash.o: %.o: %.s
	$(AS) $(FLAGS) -o $@ $<
module.o helper.o helper.s plain.o: FLAGS = -G8
module.s: FLAGS = -G8 -g

../in/fix-module.o: module.o helper.o
	$(LD) -r -d -o $@ $^
../in/fix-common.o: module.o helper.o
	$(LD) -r -o $@ $^
../in/fix-plain.o: plain.o
	$(LD) -r -d -o $@ $^
../in/fix-undefined.o: undefined.o
	$(LD) -r -d -o $@ $^
../in/fix-unlinked.o: plain.o
	cp $< $@
../in/fix-clash.o: clash.o
	$(LD) -r -d -o $@ $^
../in/fix-module.irx: ../in/fix-module.o
	$(IOPFIXUP) -o $@ $<
../in/fix-module.rel: ../in/fix-module.o
	$(IOPFIXUP) -r $@ $<
../in/fix-module.x: module.o helper.o
	$(LD) -Ttext 0x20000 -e start -o $@ $^

clean:
	rm -f *.o *.i module.s helper.s

.SUFFIXES:
.PHONY: all clean
.SECONDARY:
