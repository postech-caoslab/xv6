# The sizes of the file system and the flash device.  make writes them to geom.h.
#   FSSIZE        blocks of the file system
#   FLASH_NPAGES  pages of the flash device (flash.img)
#   PAGES_PER_EB  pages per erase block
FSSIZE       := 14336
FLASH_NPAGES := 16384
PAGES_PER_EB := 32
GEOM := $(shell printf '// geom.h -- made by the Makefile\n\043define FSSIZE       %s\n\043define FLASH_NPAGES %s\n\043define PAGES_PER_EB %s\n' \
	$(FSSIZE) $(FLASH_NPAGES) $(PAGES_PER_EB) > geom.tmp; \
	cmp -s geom.tmp geom.h || cp geom.tmp geom.h; rm -f geom.tmp)

OBJS = \
	bio.o\
	console.o\
	exec.o\
	file.o\
	flash.o\
	fs.o\
	ftl_kit.o\
	ftl_direct.o\
	ftlcheck.o\
	ftlcases_direct.o\
	ftlwork.o\
	ide.o\
	ioapic.o\
	kalloc.o\
	kbd.o\
	lapic.o\
	log.o\
	main.o\
	mp.o\
	picirq.o\
	pipe.o\
	proc.o\
	sleeplock.o\
	spinlock.o\
	string.o\
	swtch.o\
	syscall.o\
	sysfile.o\
	sysproc.o\
	trapasm.o\
	trap.o\
	uart.o\
	vectors.o\
	vm.o\

# Cross-compiling (e.g., on Mac OS X)
# TOOLPREFIX = x86_64-elf-

# Using native tools (e.g., on X86 Linux)
#TOOLPREFIX =

# Try to infer the correct TOOLPREFIX if not set
ifndef TOOLPREFIX
TOOLPREFIX := $(shell if x86_64-elf-objdump -i 2>&1 | grep 'elf64-x86-64' >/dev/null 2>&1; \
	then echo 'x86_64-elf-'; \
	elif objdump -i 2>&1 | grep 'elf64-x86-64' >/dev/null 2>&1; \
	then echo ''; \
	else echo "***" 1>&2; \
	echo "*** Error: Couldn't find an x86_64-*-elf version of GCC/binutils." 1>&2; \
	echo "*** Is the directory with x86_64-elf-gcc in your PATH?" 1>&2; \
	echo "*** If your x86_64-*-elf toolchain is installed with a command" 1>&2; \
	echo "*** prefix other than 'x86_64-elf-', set your TOOLPREFIX" 1>&2; \
	echo "*** environment variable to that prefix and run 'make' again." 1>&2; \
	echo "*** To turn off this error, run 'gmake TOOLPREFIX= ...'." 1>&2; \
	echo "***" 1>&2; exit 1; fi)
endif

# If the makefile can't find QEMU, specify its path here
# QEMU = qemu-system-x86_64

# Try to infer the correct QEMU
ifndef QEMU
QEMU = $(shell if which qemu-system-x86_64 > /dev/null 2>&1; \
	then echo qemu-system-x86_64; exit; \
	elif which qemu > /dev/null 2>&1; \
	then echo qemu; exit; \
	else \
	echo "***" 1>&2; \
	echo "*** Error: Couldn't find a working QEMU executable." 1>&2; \
	echo "*** Is the directory containing the qemu binary in your PATH" 1>&2; \
	echo "*** or have you tried setting the QEMU variable in Makefile?" 1>&2; \
	echo "***" 1>&2; exit 1; fi)
endif

CC = $(TOOLPREFIX)gcc
AS = $(TOOLPREFIX)gas
LD = $(TOOLPREFIX)ld
OBJCOPY = $(TOOLPREFIX)objcopy
OBJDUMP = $(TOOLPREFIX)objdump
CFLAGS = -fno-pic -fno-pie -static -fno-builtin -fno-strict-aliasing -O2 -Wall -MD -ggdb -m64 -march=x86-64 -Werror -fno-omit-frame-pointer -fcf-protection=none -mno-mmx -mno-sse -mno-sse2 -Wno-array-bounds -Wno-infinite-recursion
CFLAGS += $(shell $(CC) -fno-stack-protector -E -x c /dev/null >/dev/null 2>&1 && echo -fno-stack-protector)
# The kernel is linked in the top 2GB of the address space and must not
# rely on the (interrupt-unsafe) red zone.
KCFLAGS = -mcmodel=kernel -mno-red-zone
ASFLAGS = -m64 -gdwarf-2 -Wa,-divide
# Everything here is linked with -N (omagic), so a single RWX LOAD segment is expected; binutils >= 2.39 warns about it, so turn that warning off.
LDWARNFLAGS := $(shell $(LD) --no-warn-rwx-segments --version >/dev/null 2>&1 && echo --no-warn-rwx-segments)
LDFLAGS += -m elf_x86_64 -z max-page-size=0x1000 $(LDWARNFLAGS)

# Flags for the boot block, which runs in 32-bit protected mode.
BOOTCFLAGS = -fno-pic -fno-pie -static -fno-builtin -fno-strict-aliasing -Os -Wall -Werror -m32 -march=i686 -fcf-protection=none -fno-stack-protector -fno-asynchronous-unwind-tables
BOOTLDFLAGS = -m elf_i386 $(LDWARNFLAGS)

# Kernel objects need the kernel code model; user programs use the default.
$(OBJS): CFLAGS += $(KCFLAGS)
# The skeleton declares variables that it does not use yet.
ftl_direct.o: CFLAGS += -Wno-unused-variable -Wno-unused-but-set-variable

xv6.img: bootblock kernel
	cat bootblock kernel > xv6.img
	truncate -s 5120000 xv6.img

xv6memfs.img: bootblock kernelmemfs
	cat bootblock kernelmemfs > xv6memfs.img
	truncate -s 5120000 xv6memfs.img

bootblock: bootasm.S bootmain.c
	$(CC) $(BOOTCFLAGS) -nostdinc -I. -c bootmain.c
	$(CC) $(BOOTCFLAGS) -nostdinc -I. -c bootasm.S
	$(LD) $(BOOTLDFLAGS) -N -e start -Ttext 0x7C00 -o bootblock.o bootasm.o bootmain.o
	$(OBJDUMP) -S bootblock.o > bootblock.asm
	$(OBJCOPY) -S -O binary -j .text bootblock.o bootblock
	./sign.pl bootblock

entryother: entryother.S
	$(CC) $(CFLAGS) -fno-pic -nostdinc -I. -c entryother.S
	$(LD) $(LDFLAGS) -N -e start -Ttext 0x7000 -o bootblockother.o entryother.o
	$(OBJCOPY) -S -O binary -j .text bootblockother.o entryother
	$(OBJDUMP) -S bootblockother.o > entryother.asm

initcode: initcode.S
	$(CC) $(CFLAGS) -nostdinc -I. -c initcode.S
	$(LD) $(LDFLAGS) -N -e start -Ttext 0 -o initcode.out initcode.o
	$(OBJCOPY) -S -O binary initcode.out initcode
	$(OBJDUMP) -S initcode.o > initcode.asm

kernel: $(OBJS) entry.o entryother initcode kernel.ld
	$(LD) $(LDFLAGS) -T kernel.ld -o kernel entry.o $(OBJS) -b binary initcode entryother
	$(OBJDUMP) -S kernel > kernel.asm
	$(OBJDUMP) -t kernel | sed '1,/SYMBOL TABLE/d; s/ .* / /; /^$$/d' > kernel.sym

# kernelmemfs is a copy of kernel that maintains the
# disk image in memory instead of writing to a disk.
# This is not so useful for testing persistent storage or
# exploring disk buffering implementations, but it is
# great for testing the kernel on real hardware without
# needing a scratch disk.
MEMFSOBJS = $(filter-out ide.o,$(OBJS)) memide.o
kernelmemfs: $(MEMFSOBJS) entry.o entryother initcode kernel.ld fs.img
	$(LD) $(LDFLAGS) -T kernel.ld -o kernelmemfs entry.o  $(MEMFSOBJS) -b binary initcode entryother fs.img
	$(OBJDUMP) -S kernelmemfs > kernelmemfs.asm
	$(OBJDUMP) -t kernelmemfs | sed '1,/SYMBOL TABLE/d; s/ .* / /; /^$$/d' > kernelmemfs.sym

tags: $(OBJS) entryother.S _init
	etags *.S *.c

vectors.S: vectors.pl
	./vectors.pl > vectors.S

ULIB = ulib.o usys.o printf.o umalloc.o

_%: %.o $(ULIB)
	$(LD) $(LDFLAGS) -S -N -e main -Ttext 0 -o $@ $^
	$(OBJDUMP) -S $@ > $*.asm
	$(OBJDUMP) -t $@ | sed '1,/SYMBOL TABLE/d; s/ .* / /; /^$$/d' > $*.sym

_forktest: forktest.o $(ULIB)
	# forktest has less library code linked in - needs to be small
	# in order to be able to max out the proc table.
	$(LD) $(LDFLAGS) -S -N -e main -Ttext 0 -o _forktest forktest.o ulib.o usys.o
	$(OBJDUMP) -S _forktest > forktest.asm

mkfs: mkfs.c fs.h param.h geom.h
	gcc -Werror -Wall -o mkfs mkfs.c

# Prevent deletion of intermediate files, e.g. cat.o, after first build, so
# that disk image changes after first build are persistent until clean.  More
# details:
# http://www.gnu.org/software/make/manual/html_node/Chained-Rules.html
.PRECIOUS: %.o

UPROGS=\
	_cat\
	_echo\
	_forktest\
	_grep\
	_init\
	_kill\
	_ln\
	_ls\
	_mkdir\
	_rm\
	_sh\
	_shutdown\
	_sleep\
	_stressfs\
	_usertests\
	_wc\
	_zombie\
	_memtest\

# "make qemu-nox init=usertests" bakes an /initrc into the disk image;
# init runs that program once and then powers the machine off.  Plain
# "make qemu" leaves it empty, so init starts the usual shell.
.PHONY: force
# make dmtest1 .. dmtest4: one quiz of the direct-mapped FTL at boot.  Quiz 4
# is the workload on Quiz 1-3.  make dmtest: all quizzes.  The kernel runs the
# test and powers off.  The judge runs the same tests in its usual form:
# make qemu-nox init=dmtest1 is make dmtest1.
ifneq ($(filter dmtest%,$(init)),)
FTLTEST := $(or $(patsubst dmtest%,%,$(init)),0)
endif
FTLTEST ?= -1
FTLT := $(shell printf '\043define FTLTEST %s\n' $(FTLTEST) > ftltest.tmp; \
	cmp -s ftltest.tmp ftltest.h || cp ftltest.tmp ftltest.h; rm -f ftltest.tmp)

# A build that fails also ends with FAIL.
dmtest:
	@$(MAKE) --no-print-directory qemu-nox FTLTEST=0 || echo FAIL
dmtest1 dmtest2 dmtest3 dmtest4:
	@$(MAKE) --no-print-directory qemu-nox FTLTEST=$(subst dmtest,,$@) || echo FAIL

.PHONY: dmtest dmtest1 dmtest2 dmtest3 dmtest4

initrc: force
	@echo "$(init)" | cmp -s - $@ || echo "$(init)" > $@

fs.img: mkfs README initrc $(UPROGS)
	./mkfs fs.img README initrc $(UPROGS)

# flash.img: the flash device, a fresh copy of fs.img every time QEMU starts.
flash.img: fs.img force
	@dd if=/dev/zero of=flash.img bs=512 count=$(FLASH_NPAGES) 2>/dev/null
	@dd if=fs.img of=flash.img conv=notrunc 2>/dev/null

-include *.d

clean: 
	rm -f *.tex *.dvi *.idx *.aux *.log *.ind *.ilg \
	*.o *.d *.asm *.sym vectors.S bootblock entryother \
	initcode initcode.out kernel xv6.img fs.img flash.img geom.h ftltest.h kernelmemfs \
	xv6memfs.img mkfs initrc .gdbinit \
	$(UPROGS)

# make a printout
FILES = $(shell grep -v '^\#' runoff.list)
PRINT = runoff.list runoff.spec README toc.hdr toc.ftr $(FILES)

xv6.pdf: $(PRINT)
	./runoff
	ls -l xv6.pdf

print: xv6.pdf

# run in emulators

bochs : fs.img xv6.img
	if [ ! -e .bochsrc ]; then ln -s dot-bochsrc .bochsrc; fi
	bochs -q

# try to generate a unique GDB port
GDBPORT = $(shell expr `id -u` % 5000 + 25000)
# QEMU's gdb stub command line changed in 0.11
QEMUGDB = $(shell if $(QEMU) -help | grep -q '^-gdb'; \
	then echo "-gdb tcp::$(GDBPORT)"; \
	else echo "-s -p $(GDBPORT)"; fi)
ifndef CPUS
CPUS := 2
endif
QEMUOPTS = -drive file=flash.img,index=1,media=disk,format=raw -drive file=xv6.img,index=0,media=disk,format=raw -smp sockets=$(CPUS) -m 512 $(QEMUEXTRA)

qemu: flash.img xv6.img
	$(QEMU) -serial mon:stdio $(QEMUOPTS)

qemu-memfs: xv6memfs.img
	$(QEMU) -drive file=xv6memfs.img,index=0,media=disk,format=raw -smp $(CPUS) -m 256

qemu-nox: flash.img xv6.img
	$(QEMU) -nographic $(QEMUOPTS)

.gdbinit: .gdbinit.tmpl
	sed "s/localhost:1234/localhost:$(GDBPORT)/" < $^ > $@

qemu-gdb: flash.img xv6.img .gdbinit
	@echo "*** Now run 'gdb'." 1>&2
	$(QEMU) -serial mon:stdio $(QEMUOPTS) -S $(QEMUGDB)

qemu-nox-gdb: flash.img xv6.img .gdbinit
	@echo "*** Now run 'gdb'." 1>&2
	$(QEMU) -nographic $(QEMUOPTS) -S $(QEMUGDB)

# CUT HERE
# prepare dist for students
# after running make dist, probably want to
# rename it to rev0 or rev1 or so on and then
# check in that version.

EXTRA=\
	mkfs.c ulib.c user.h cat.c echo.c forktest.c grep.c kill.c\
	ln.c ls.c mkdir.c rm.c stressfs.c usertests.c wc.c zombie.c\
	printf.c umalloc.c memtest.c\
	README dot-bochsrc *.pl toc.* runoff runoff1 runoff.list\
	.gdbinit.tmpl gdbutil\

dist:
	rm -rf dist
	mkdir dist
	for i in $(FILES); \
	do \
		grep -v PAGEBREAK $$i >dist/$$i; \
	done
	sed '/CUT HERE/,$$d' Makefile >dist/Makefile
	echo >dist/runoff.spec
	cp $(EXTRA) dist

dist-test:
	rm -rf dist
	make dist
	rm -rf dist-test
	mkdir dist-test
	cp dist/* dist-test
	cd dist-test; $(MAKE) print
	cd dist-test; $(MAKE) bochs || true
	cd dist-test; $(MAKE) qemu

# update this rule (change rev#) when it is time to
# make a new revision.
tar:
	rm -rf /tmp/xv6
	mkdir -p /tmp/xv6
	cp dist/* dist/.gdbinit.tmpl /tmp/xv6
	(cd /tmp; tar cf - xv6) | gzip >xv6-rev10.tar.gz  # the next one will be 10 (9/17)

.PHONY: dist-test dist
