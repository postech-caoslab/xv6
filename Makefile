OBJS = \
	bio.o\
	console.o\
	exec.o\
	file.o\
	flash.o\
	fs.o\
	ftl_kit.o\
	ftl_log.o\
	ftlunit.o\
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
	wear.o\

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
NM = $(TOOLPREFIX)nm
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
ftl_log.o wear.o: CFLAGS += -Wno-unused-variable -Wno-unused-but-set-variable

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

kernel: $(OBJS) entry.o entryother initcode kernel.ld ftl_log.ok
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
	_logtest\
	_ls\
	_mkdir\
	_rm\
	_sh\
	_shutdown\
	_sleep\
	_stressfs\
	_usertests\
	_wc\
	_wearstat\
	_zombie\
	_memtest\

# "make qemu-nox init=usertests" bakes an /initrc into the disk image;
# init runs that program once and then powers the machine off.  Plain
# "make qemu" leaves it empty, so init starts the usual shell.
.PHONY: force
HASH := \#
setting = $(shell printf '$(2)' | cmp -s - $(1) || { printf '$(2)' > $(1); \
	rm -f $$(grep -l '$(1)' *.d 2>/dev/null | sed 's/\.d$$/.o/') $(3); })
$(call setting,initrc,$(init)\n,fs.img)

fs.img: mkfs README initrc $(UPROGS)
	./mkfs fs.img README initrc $(UPROGS)

# The flash medium that QEMU runs on.  Every run starts from a fresh copy
# of fs.img: a run reprograms flash pages, and the device state that says
# which pages are programmed is not saved across boots (see flash.c).
flash.img: fs.img force
	cp fs.img flash.img

# The flash geometry (geom.h, included by param.h): make GEOM=small builds
# for the small device the tests also use.  geom.h is rewritten only when the
# geometry changes, and everything that depends on it is then rebuilt.
GEOM = standard
ifeq ($(GEOM),standard)
GEOM_SIZES = 14336 16384 32
else ifeq ($(GEOM),small)
GEOM_SIZES = 3584 4096 16
else
$(error GEOM must be standard or small)
endif
GEOMH = // geom.h -- made by the Makefile (GEOM=$(GEOM)).  DO NOT EDIT.\n$(HASH)define FSSIZE       $(word 1,$(GEOM_SIZES))\n$(HASH)define FLASH_NPAGES $(word 2,$(GEOM_SIZES))\n$(HASH)define PAGES_PER_EB $(word 3,$(GEOM_SIZES))\n
$(call setting,geom.h,$(GEOMH),kernel xv6.img ftl_log.ok mkfs fs.img $(UPROGS))

# The GC victim policy the kernel boots with: make qemu-nox POLICY=fifo.
# POLICY=simple is the kit's simple policy (for trying gc() before FIFO
# and greedy are written).
# (A program can switch later with ftlpolicy().)
POLICY = greedy
$(call setting,gcpolicy.h,$(HASH)define BOOT_GC_POLICY "$(POLICY)"\n,kernel xv6.img)
ftl_kit.o: gcpolicy.h

# make logtest-check builds the kernel with UNIT=n: it tests TODO n at boot
# and powers off (see ftlunit.c).  UNIT=0 (the default) is a normal kernel.
UNIT = 0
$(call setting,ftlunit.h,$(HASH)define FTLUNIT $(UNIT)\n,kernel xv6.img)
ftl_kit.o: ftlunit.h
ftlunit.o: CFLAGS += -Wno-stringop-overflow

WLGAP = 16
WLGAPN = $(if $(filter off,$(WLGAP)),1000000,$(WLGAP))
WLGAPH = // wlgap.h -- made by the Makefile (WLGAP=$(WLGAP)).  DO NOT EDIT.\n$(HASH)define WL_GAP $(WLGAPN)\n
$(call setting,wlgap.h,$(WLGAPH),kernel xv6.img ftl_log.ok)

SCREEN = on
SCREENN = $(if $(filter off,$(SCREEN)),0,1)
SCREENH = // screen.h -- made by the Makefile (SCREEN=$(SCREEN)).  DO NOT EDIT.\n$(HASH)define CONSOLE_SCREEN $(SCREENN)\n
$(call setting,screen.h,$(SCREENH),kernel xv6.img)

# The tests (see ftlrun.sh).  make logtest-check [TEST=n] checks TODO n
# (n = 1..8; all of them without TEST) on its own, with no score.
# make logtest1, make logtest2: the graded tests test1 and test2 (what the
# judge runs).
logtest-check:
	@sh ftlrun.sh check $(TEST)
logtest1 logtest2:
	@sh ftlrun.sh main test$(subst logtest,,$@)
.PHONY: logtest-check logtest1 logtest2

# ftl_log.c is the file students submit.  Check that it uses only what
# an FTL may use before the kernel is linked (see student-check.sh).
weartest1 weartest2:
	@sh ftlrun.sh $@
.PHONY: weartest1 weartest2

ftl_log.ok: ftl_log.o wear.o student-check.sh
	@NM='$(NM)' sh student-check.sh ftl_log.c ftl_log.o wear.c wear.o
	@touch ftl_log.ok

-include *.d

clean: 
	rm -f *.tex *.dvi *.idx *.aux *.log *.ind *.ilg \
	*.o *.d *.asm *.sym vectors.S bootblock entryother \
	initcode initcode.out kernel xv6.img fs.img flash.img kernelmemfs \
	xv6memfs.img mkfs initrc .gdbinit ftl_log.ok gcpolicy.h ftlunit.h geom.h wlgap.h screen.h \
	$(UPROGS)
	rm -rf ftlout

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

# The command of make qemu-nox (ftlrun.sh runs QEMU itself, to stop it).
qemu-nox-cmd:
	@echo $(QEMU) -nographic $(QEMUOPTS)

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
