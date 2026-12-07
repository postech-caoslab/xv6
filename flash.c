// flash.c -- the NAND flash device.  DO NOT MODIFY.
//
// Two devices of the same size:
//   the disk         page p is sector p of flash.img (a fresh copy of fs.img at
//                    every start of QEMU)
//   the test device  in memory, used by ftltest
// The operations of flash.h work on the disk, or on the test device during a test.
// Which pages are programmed is kept in memory.  An erased page reads as 0xFF.

#include "types.h"
#include "defs.h"
#include "param.h"
#include "mmu.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "fs.h"
#include "buf.h"
#include "flash.h"
#include "ftlcheck.h"

struct state {
  uchar prog[FLASH_NPAGES];          // 1: programmed, 0: erased
};

static struct state disk;            // the disk (flash.img)
static struct state tdev;            // the test device
static struct state *S = &disk;      // the device the operations work on
static int testing;                  // 1: the test device

// the disk (the caller holds the FTL lock)
static struct buf fbuf;

// the test device: an erase block gets memory at its first program
#define TPER  (PGSIZE / FLASH_PAGE)              // flash pages per kalloc() page: 8
#define TKPG  ((PAGES_PER_EB + TPER - 1) / TPER) // kalloc() pages per erase block
static char *tmem[FLASH_NBLKS][TKPG];            // 0: no memory yet

// Switch to the test device and back (the caller holds the FTL lock).
void
flash_testmode(int on)
{
  testing = on;
  S = on? &tdev : &disk;
}

// The FTL broke the rule.  In a test: the test fails.  Otherwise: panic.
static void
fail(const char *fmt, ...)
{
  static char msg[256];
  __builtin_va_list ap;

  __builtin_va_start(ap, fmt);
  if(testing){
    sim_vfail(fmt, ap);
    __builtin_va_end(ap);
    return;
  }
  kvsnprintf(msg, sizeof msg, fmt, ap);
  __builtin_va_end(ap);
  cprintf("flash: %s\n", msg);
  panic("flash");
}

static void
logev(int type, uint addr)
{
  if(testing && sim.nevent < MAXEVENT){
    sim.events[sim.nevent].type = type;
    sim.events[sim.nevent].addr = addr;
    sim.nevent++;
  }
}

// Copy one page, 4 bytes at a time (memmove() is too slow for the workload).
static void
pgcopy(void *dst, const void *src)
{
  uint n = FLASH_PAGE / 4;

  asm volatile("cld; rep movsl" : "+D"(dst), "+S"(src), "+c"(n) : : "memory", "cc");
}

// Add the time of one operation.
static void
spent(uint us)
{
  if(testing)
    sim.us += us;
}

// The memory of a page of the test device (0: none yet).
static uchar*
tpage(uint ppn, int alloc)
{
  uint pbn = ppn / PAGES_PER_EB, off = ppn % PAGES_PER_EB, k;

  if(tmem[pbn][0] == 0){
    if(!alloc)
      return 0;
    for(k = 0; k < TKPG; k++)
      if((tmem[pbn][k] = kalloc()) == 0)
        panic("flash: no memory for the test device");
  }
  return (uchar*)tmem[pbn][off / TPER] + (off % TPER) * FLASH_PAGE;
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
  logev(EV_READ, ppn);
  if(ppn >= FLASH_NPAGES){
    fail("flash_read(%u): no such page (0..%d)", ppn, FLASH_NPAGES - 1);
    return;
  }
  if(!S->prog[ppn])
    memset(buf, FLASH_ERASED, FLASH_PAGE);
  else if(testing)
    pgcopy(buf, tpage(ppn, 0));
  else
    diskio(ppn, buf, 0);
  if(testing)
    sim.nread++;
  spent(FLASH_T_READ);
}

// Write buf into the erased page ppn.
void
flash_program(uint ppn, const uchar *buf)
{
  uchar *dst;

  logev(EV_PROG, ppn);
  if(ppn >= FLASH_NPAGES){
    fail("flash_program(%u): no such page (0..%d)", ppn, FLASH_NPAGES - 1);
    return;
  }
  if(S->prog[ppn]){
    fail("flash_program(%u): page %u holds data (no overwrite)", ppn, ppn);
    return;
  }
  if(testing){
    dst = tpage(ppn, 1);
    pgcopy(dst, buf);
    sim.nprog++;
  } else {
    diskio(ppn, (uchar*)buf, 1);
  }
  S->prog[ppn] = 1;
  spent(FLASH_T_PROG);
}

// Erase block pbn: all its pages become erased.
void
flash_erase(uint pbn)
{
  uint first, i;

  logev(EV_ERASE, pbn);
  if(pbn >= FLASH_NBLKS){
    fail("flash_erase(%u): no such erase block (0..%d)", pbn, FLASH_NBLKS - 1);
    return;
  }
  first = pbn * PAGES_PER_EB;
  for(i = 0; i < PAGES_PER_EB; i++)
    S->prog[first + i] = 0;
  spent(FLASH_T_ERASE);
}

// At boot: pages 0..FSSIZE-1 hold the file system, the others are erased.
void
flashinit(void)
{
  uint p;

  initsleeplock(&fbuf.lock, "flash");
  for(p = 0; p < FLASH_NPAGES; p++)
    disk.prog[p] = p < FSSIZE;
  tdev_reset();
  cprintf("flash: %d erase blocks x %d pages (flash.img), file system in pages 0..%d\n",
          FLASH_NBLKS, PAGES_PER_EB, FSSIZE - 1);
}

// 1 if page ppn holds data, on the device in use.  Not a flash operation.
int
flash_programmed(uint ppn)
{
  return ppn < FLASH_NPAGES && S->prog[ppn];
}

// ---------------------------------------------------------------- the test device
// For the tests (ftlcheck.h): not flash operations, no rule, not counted.

void
tdev_reset(void)                     // every page erased
{
  uint p, pbn;

  uint k;

  for(p = 0; p < FLASH_NPAGES; p++)
    tdev.prog[p] = 0;
  for(pbn = 0; pbn < FLASH_NBLKS; pbn++)
    for(k = 0; k < TKPG && tmem[pbn][k]; k++){
      kfree(tmem[pbn][k]);
      tmem[pbn][k] = 0;
    }
}

int
tdev_put(uint ppn, const uchar *data)      // page ppn holds data; -1: no memory
{
  uchar *dst;

  if(ppn >= FLASH_NPAGES || (dst = tpage(ppn, 1)) == 0)
    return -1;
  pgcopy(dst, data);
  tdev.prog[ppn] = 1;
  return 0;
}

int
tdev_programmed(uint ppn)
{
  return ppn < FLASH_NPAGES && tdev.prog[ppn];
}

const uchar*
tdev_data(uint ppn)                  // the data of a programmed page, 0 if erased
{
  if(ppn >= FLASH_NPAGES || !tdev.prog[ppn])
    return 0;
  return tpage(ppn, 0);
}
