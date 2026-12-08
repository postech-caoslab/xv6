// flash.c -- the NAND flash device.  DO NOT MODIFY.
//
// [log] The device of the pre-project quiz (the direct-mapped FTL), with
// what the log-structured FTL adds.  Everything it adds or changes is marked
// [log]; the rest is the quiz's.
//
//   the disk         page p is sector p of flash.img (a fresh copy of fs.img at
//                    every start of QEMU)
// [log] The quiz's second device (the test device in memory, used by its
// tests) is not here: these tests run on the disk.
// Which pages are programmed is kept in memory.  An erased page reads as 0xFF.
//
// [log] What the log-structured FTL adds:
//   - the OOB: flash_program() stores the LBA of the data with the page,
//     flash_oob() reads it back (flash.h);
//   - rule 2: pages are programmed in order inside an erase block;
//   - for the FTL kit (at the end of this file): counts of the operations
//     and a hash of the whole sequence of programs and erases (the tests
//     compare it with the reference FTL's), and a guard that stops an FTL
//     that never stops programming and erasing (an endless loop in GC).

#include "types.h"
#include "defs.h"
#include "param.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "fs.h"
#include "buf.h"
#include "flash.h"

#if FLASH_PAGE != BSIZE                                             // [log]
#error "a flash page holds one file system block: FLASH_PAGE must be BSIZE"
#endif
#if NINIT % PAGES_PER_EB != 0 || NINIT > FSSIZE                     // [log]
#error "NINIT must be a multiple of PAGES_PER_EB, at most FSSIZE"
#endif

struct state {
  uchar prog[FLASH_NPAGES];          // 1: programmed, 0: erased
  uint  oob[FLASH_NPAGES];           // [log] the OOB: the LBA of the data (FLASH_NO_LBA: erased)
};

static struct state disk;            // the disk (flash.img)
static struct state *S = &disk;      // the device the operations work on

// the disk (the caller holds the FTL lock)
static struct buf fbuf;

// [log] At the end of this file.
static int  inorder(uint ppn);                  // rule 2
static uint nextpage(uint pbn);
static void record(char op, uint a, uint b);    // count and hash an operation
static void spent(uint us);
static void statinit(void);

// The FTL broke the rule: panic.
// [log] CHANGED: the quiz's version failed the test instead when it ran on
// the test device.  (A macro: cprintf has no form that takes a va_list,
// and no %u.)
#define fail(...) do {                                                \
    cprintf("flash: ");                                               \
    cprintf(__VA_ARGS__);                                             \
    cprintf("\n");                                                    \
    panic("flash");                                                   \
  } while(0)

// Copy one page, 4 bytes at a time (memmove() is too slow for the workload).
static void
pgcopy(void *dst, const void *src)
{
  uint n = FLASH_PAGE / 4;

  asm volatile("cld; rep movsl" : "+D"(dst), "+S"(src), "+c"(n) : : "memory", "cc");
}

// Read or write sector ppn of flash.img.
static void
diskio(uint ppn, uchar *data, int write)
{
  acquiresleep(&fbuf.lock);
  fbuf.dev = ROOTDEV;
  fbuf.blockno = ppn;
  fbuf.flags = 0;
  if(write){
    pgcopy(fbuf.data, data);
    fbuf.flags = B_DIRTY;
  }
  iderw(&fbuf);
  if(!write)
    pgcopy(data, fbuf.data);
  releasesleep(&fbuf.lock);
}

// Copy the data of page ppn into buf.
void
flash_read(uint ppn, uchar *buf)
{
  if(ppn >= FLASH_NPAGES){
    fail("flash_read(%d): no such page (0..%d)", ppn, FLASH_NPAGES - 1);
    return;
  }
  if(!S->prog[ppn])
    memset(buf, FLASH_ERASED, FLASH_PAGE);
  else
    diskio(ppn, buf, 0);
  record('R', ppn, 0);                                        // [log] count it
  spent(FLASH_T_READ);
}

// Write buf into the erased page ppn.
// [log] CHANGED for the OOB: lba (the LBA of the data) goes to the page's
// OOB, and rule 2: ppn must be the next page of its erase block.
void
flash_program(uint ppn, const uchar *buf, uint lba)              // [log] + lba
{
  if(ppn >= FLASH_NPAGES){
    fail("flash_program(%d): no such page (0..%d)", ppn, FLASH_NPAGES - 1);
    return;
  }
  if(S->prog[ppn]){
    fail("flash_program(%d): page %d holds data (no overwrite)", ppn, ppn);
    return;
  }
  if(!inorder(ppn)){                                          // [log] rule 2
    fail("flash_program(%d): out of order: the next page of erase block %d is page %d "
         "(the pages of a block are programmed in order)",
         ppn, ppn / PAGES_PER_EB, nextpage(ppn / PAGES_PER_EB));
    return;
  }
  if(lba >= FSSIZE){                                          // [log] the OOB
    fail("flash_program(%d): lba %d is not an LBA (0..%d); the OOB must hold "
         "the LBA of the data", ppn, lba, FSSIZE - 1);
    return;
  }
  diskio(ppn, (uchar*)buf, 1);
  S->prog[ppn] = 1;
  S->oob[ppn] = lba;                                          // [log] the OOB
  record('P', ppn, lba);                                      // [log] count, hash
  spent(FLASH_T_PROG);
}

// Erase block pbn: all its pages become erased.
void
flash_erase(uint pbn)
{
  uint first, i;

  if(pbn >= FLASH_NBLKS){
    fail("flash_erase(%d): no such erase block (0..%d)", pbn, FLASH_NBLKS - 1);
    return;
  }
  first = pbn * PAGES_PER_EB;
  for(i = 0; i < PAGES_PER_EB; i++){
    S->prog[first + i] = 0;
    S->oob[first + i] = FLASH_NO_LBA;                         // [log] the OOB too
  }
  record('E', pbn, 0);                                        // [log] count, hash
  spent(FLASH_T_ERASE);
}

// At boot: pages 0..NINIT-1 hold the mkfs image (page p = LBA p), the rest
// are erased.  [log] CHANGED: the quiz's device had pages 0..FSSIZE-1.
void
flashinit(void)
{
  uint p;

  initsleeplock(&fbuf.lock, "flash");
  for(p = 0; p < FLASH_NPAGES; p++){
    disk.prog[p] = p < NINIT;
    disk.oob[p] = p < NINIT ? p : FLASH_NO_LBA;               // [log]
  }
  statinit();                                                 // [log]
  cprintf("flash: %d erase blocks x %d pages (flash.img), file system image in pages 0..%d\n",
          FLASH_NBLKS, PAGES_PER_EB, NINIT - 1);
}

// 1 if page ppn holds data, on the device in use.  Not a flash operation.
int
flash_programmed(uint ppn)
{
  return ppn < FLASH_NPAGES && S->prog[ppn];
}

//PAGEBREAK!
// ---------------------------------------------------------------- [log] added
// Everything below is new.  flash_oob() is for the FTL (flash.h); the rest
// is for this file and for the FTL kit (declared in defs.h, not in flash.h).

// The LBA in page ppn's OOB (FLASH_NO_LBA if the page is erased).  Not a
// flash operation: it is not counted.
uint
flash_oob(uint ppn)
{
  if(ppn >= FLASH_NPAGES){
    fail("flash_oob(%d): no such page (0..%d)", ppn, FLASH_NPAGES - 1);
    return FLASH_NO_LBA;
  }
  return S->oob[ppn];
}

// Rule 2.  The programmed pages of a block are always offsets 0..k-1 (a
// block is programmed in order and erased as a whole), so the erased page
// ppn is the next one exactly when it is offset 0 or the page before it is
// programmed.
static int
inorder(uint ppn)
{
  return ppn % PAGES_PER_EB == 0 || S->prog[ppn - 1];
}

// The next page to program in block pbn (for the message of rule 2).
static uint
nextpage(uint pbn)
{
  uint p = pbn * PAGES_PER_EB;

  while(p < (pbn + 1) * PAGES_PER_EB && S->prog[p])
    p++;
  return p;
}

// What the kit sees of the device: counts and a hash of every program and
// erase (32-bit FNV-1a of 'P', ppn, lba and 'E', pbn, each number as 4
// bytes, low byte first).
//
// The guard: an FTL that runs away (GC that never ends, or that copies the
// same data around and around) would run until the test is stopped from
// outside.  The reference FTL does fewer than 8 programs and erases per
// host write on every test (FIFO on hotcold: under 6), so more than
// RUNAWAY_PER_WRITE per host write, plus RUNAWAY_SLACK for what is not a
// host write (boot, the check tests), stops the kernel at once.

#define FNV_OFFSET        2166136261U
#define FNV_PRIME         16777619U
#define RUNAWAY_PER_WRITE 8
#define RUNAWAY_SLACK     65536

static struct flashstat stat;
static uint hostwrites;              // host writes, as the kit reports them
static uint base;                    // programs + erases not counted by the guard

static void
statinit(void)
{
  stat.hash = FNV_OFFSET;
}

static void
spent(uint us)
{
  stat.us += us;
}

static void
hashbyte(uint c)
{
  stat.hash = (stat.hash ^ (c & 0xFF)) * FNV_PRIME;
}

static void
hashword(uint x)
{
  hashbyte(x);
  hashbyte(x >> 8);
  hashbyte(x >> 16);
  hashbyte(x >> 24);
}

// Count one operation; programs and erases go into the hash.  The caller
// holds the FTL lock, so no operation can run meanwhile.
static void
record(char op, uint a, uint b)
{
  uint ops;

  if(op == 'R'){
    stat.reads++;
    return;
  }
  if(op == 'P')
    stat.programs++;
  else
    stat.erases++;
  hashbyte(op);
  hashword(a);
  if(op == 'P')
    hashword(b);

  ops = stat.programs + stat.erases - base;
  if(ops > RUNAWAY_PER_WRITE * hostwrites + RUNAWAY_SLACK)
    fail("runaway: %d programs and erases for %d host writes (more than %d per host write): "
         "an endless loop in GC?", ops, hostwrites, RUNAWAY_PER_WRITE);
}

// A host write, as the kit's entry point sees it (for the guard).
void
flash_hostwrite(void)
{
  hostwrites++;
}

// The check tests start each test afresh: the guard starts over too.
void
flash_guardreset(void)
{
  base = stat.programs + stat.erases;
  hostwrites = 0;
}

void
flash_getstat(struct flashstat *st)
{
  *st = stat;
}
