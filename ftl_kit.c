// ftl_kit.c -- the entry of the FTL.  DO NOT MODIFY.
//
// bio.c calls ftlrw() where the original xv6 called iderw(), so the file
// system always runs on the FTL of ftl_log.c: xv6 boots to the shell only
// when the FTL works.
//
// The first part is laid out as the pre-project quiz's ftl_kit.c: ftlinit(),
// ftl_lock(), ftl_unlock(), ftl_init() (the boot state) and ftlrw().  The
// rest is what the log-structured FTL needs besides:
//
//   bio.c (buffer cache) ----- ftlrw(b) ----+
//   ftlread / ftlwrite system calls --------+--> hostio() --> ftl_read / ftl_write
//
// - The FTL state declared in ftl_log.h (defined here).
// - The free erase-block queue.
// - The GC victim policy (gc_policy): make POLICY=... picks it at boot,
//   ftlpolicy() later.  gc_pick_victim() in ftl_log.c reads it.
// - hostio(), the one entry point for host reads and writes.  It runs
//   one request at a time (the FTL lock), counts requests (the flash
//   device's guard against a runaway FTL counts host writes too), and
//   checks the FTL as it goes:
//     * every read must return exactly what was last written to that LBA;
//     * after a write during which a block was erased (GC ran), the whole
//       FTL state is checked against itself and the flash (check()).
//   On a problem it prints the cause, then panics.
// - Support for the check tests (ftlunit.c), the consistency check, and the
//   system calls ftlwrite, ftlread, ftlstat, ftlcheck and ftlpolicy.

#include "types.h"
#include "defs.h"
#include "param.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "fs.h"
#include "buf.h"
#include "flash.h"
#include "ftl_log.h"
#include "ftlstat.h"
#include "gcpolicy.h"   // BOOT_GC_POLICY, from make POLICY=...
#include "ftlunit.h"    // FTLUNIT, from make UNIT=... (make logtest-check)

static struct sleeplock ftllock;  // held while a host request runs

// FTL state (see ftl_log.h).
uint   l2p[FSSIZE];
int    valid[FLASH_NPAGES];
ushort vcnt[FLASH_NBLKS];
int    active_blk;
uint   active_off;
uchar  gcbuf[FLASH_PAGE];
int    gc_policy;
uint   erasecnt[FLASH_NBLKS];

static char *policyname[] = {
[GC_FIFO]   "fifo",
[GC_GREEDY] "greedy",
[GC_SIMPLE] "simple",
};

static struct {
  uint  blk[FLASH_NBLKS];  // circular queue of erase block numbers
  uint  head;              // position of the first block
  uint  n;                 // number of blocks in the queue
  uchar in[FLASH_NBLKS];   // in[blk] is 1 if blk is in the queue
} freeq;

static uint nhostwrite;  // host writes so far
static uint nhostread;   // host reads so far

// What each LBA must read back: a hash of the data last written to it,
// and which host write wrote it (0: the data it held at boot).
static uint expect[FSSIZE];
static uint written[FSSIZE];
static int started;            // has the first host request run?
static uchar page[FLASH_PAGE]; // scratch page, used with ftllock held

static int check(int verbose);
static char *pgname(int v);
static uint *pushlog;   // ftlunit_logpush(): the blocks pushed, in order
static int npushlog, maxpushlog;
static int setpolicy(char *name);
static void hostio(uint lba, void *data, int write);
static uint nprog(uint blk);

// Called once by main(), before any process exists, so it only sets up
// memory.
void
ftlinit(void)
{
  initsleeplock(&ftllock, "ftl");
  ftl_init();
  if(setpolicy(BOOT_GC_POLICY) < 0)
    panic("ftlinit: unknown POLICY (make ... POLICY=fifo, greedy or simple)");
  cprintf("ftl: GC policy %s; flash %d pages in %d erase blocks of %d; file system %d blocks; boot image %d pages",
          policyname[gc_policy], FLASH_NPAGES, FLASH_NBLKS, PAGES_PER_EB, FSSIZE, NINIT);
  if(WL_GAP < 1000000)
    cprintf("; wear leveling WL_GAP %d\n", WL_GAP);
  else
    cprintf("; wear leveling off\n");
}

// The FTL lock: one host request at a time.  Every caller runs in a
// process (the file system, the system calls, and the check tests, which
// run inside the first host request).
static void
ftl_lock(void)
{
  acquiresleep(&ftllock);
}

static void
ftl_unlock(void)
{
  releasesleep(&ftllock);
}

// The FTL state at boot, from the device (given): pages [0, NINIT)
// hold LBAs [0, NINIT) (the image made by mkfs, see flash.c) and all other
// erase blocks are free, in order.  Like the quiz's ftl_init(), valid[] is
// set from what the device holds.  Memory only.
void
ftl_init(void)
{
  uint lba, ppn, blk;

  freeq.head = freeq.n = 0;
  memset(freeq.in, 0, sizeof(freeq.in));
  for(lba = 0; lba < FSSIZE; lba++)
    l2p[lba] = (lba < NINIT) ? lba : UNMAPPED;
  for(ppn = 0; ppn < FLASH_NPAGES; ppn++)
    valid[ppn] = flash_programmed(ppn) ? PG_VALID : PG_ERASED;
  for(blk = 0; blk < FLASH_NBLKS; blk++){
    if(PPN(blk, 0) < NINIT){
      vcnt[blk] = PAGES_PER_EB;
    } else {
      vcnt[blk] = 0;
      freeq.blk[freeq.n++] = blk;
      freeq.in[blk] = 1;
    }
  }
  active_blk = -1;
  active_off = 0;
}

// Read or write a buffer-cache block through the FTL (bio.c calls this
// instead of iderw).  Same contract as iderw(): if B_DIRTY is set, write
// b to the disk and clear B_DIRTY; otherwise read b.  Then set B_VALID.
void
ftlrw(struct buf *b)
{
  if(!holdingsleep(&b->lock))
    panic("ftlrw: buf not locked");
  if((b->flags & (B_VALID|B_DIRTY)) == B_VALID)
    panic("ftlrw: nothing to do");
  if(b->dev != ROOTDEV || b->blockno >= FSSIZE)
    panic("ftlrw: bad block");

  hostio(b->blockno, b->data, (b->flags & B_DIRTY) != 0);
  b->flags |= B_VALID;
  b->flags &= ~B_DIRTY;
}

//PAGEBREAK!
// ---------------------------------------------------------------- the rest
// Not in the quiz's kit: what the log-structured FTL needs besides.

// Free erase-block queue.  Called by the FTL with the FTL lock held.

void
freeq_push(uint blk)
{
  if(blk >= FLASH_NBLKS){
    cprintf("freeq_push: erase block %d is out of range (0..%d)\n", blk, FLASH_NBLKS - 1);
    panic("freeq_push");
  }
  if(freeq.in[blk]){
    cprintf("freeq_push: erase block %d is already in the free queue\n", blk);
    panic("freeq_push");
  }
  if((int)blk == active_blk){
    cprintf("freeq_push: erase block %d is the active block\n", blk);
    panic("freeq_push");
  }
  if(nprog(blk) != 0){
    cprintf("freeq_push: erase block %d is not erased (%d pages programmed); erase it first\n",
            blk, nprog(blk));
    panic("freeq_push");
  }
  if(vcnt[blk] != 0){
    cprintf("freeq_push: erase block %d still has %d valid pages (vcnt); "
            "they must be moved before it is erased\n", blk, vcnt[blk]);
    panic("freeq_push");
  }
  freeq.blk[(freeq.head + freeq.n) % FLASH_NBLKS] = blk;
  freeq.n++;
  freeq.in[blk] = 1;
  if(pushlog && npushlog < maxpushlog)    // make logtest-check (TODO 8)
    pushlog[npushlog++] = blk;
}

uint
freeq_pop(void)
{
  uint blk;

  if(freeq.n == 0){
    cprintf("freeq_pop: out of free erase blocks; GC must free blocks before the queue runs out\n");
    panic("freeq_pop");
  }
  blk = freeq.blk[freeq.head];
  freeq.head = (freeq.head + 1) % FLASH_NBLKS;
  freeq.n--;
  freeq.in[blk] = 0;
  return blk;
}

uint
freeq_count(void)
{
  return freeq.n;
}

int
blk_is_free(uint blk)
{
  return blk < FLASH_NBLKS && freeq.in[blk];
}

// Number of programmed pages of erase block blk (they are its first ones:
// pages are programmed in order).
static uint
nprog(uint blk)
{
  uint off, n;

  n = 0;
  for(off = 0; off < PAGES_PER_EB; off++)
    n += flash_programmed(PPN(blk, off));
  return n;
}

//PAGEBREAK!
// GC victim policy.

static int
setpolicy(char *name)
{
  int i;

  for(i = 0; i < NELEM(policyname); i++){
    if(strncmp(name, policyname[i], 16) == 0){
      gc_policy = i;
      return 0;
    }
  }
  return -1;
}

// The simple policy (POLICY=simple), provided so that gc() can be tried
// before FIFO and greedy are written: the lowest-numbered candidate (neither
// free nor active) that has an invalid page.  When GC runs there always is
// one (over-provisioning), and collecting it always gains space, so GC
// always ends.  Returns -1 if there is no such block.
int
pick_simple(void)
{
  uint blk;

  for(blk = 0; blk < FLASH_NBLKS; blk++)
    if(!blk_is_free(blk) && (int)blk != active_blk && vcnt[blk] < PAGES_PER_EB)
      return blk;
  return -1;
}

//PAGEBREAK!
// Host requests.

// 32-bit FNV-1a hash of a page.
static uint
pagehash(const void *p)
{
  const uchar *s;
  uint h;
  int i;

  s = p;
  h = 2166136261U;
  for(i = 0; i < FLASH_PAGE; i++)
    h = (h ^ s[i]) * 16777619U;
  return h;
}

static uint
nerases(void)
{
  struct flashstat st;

  flash_getstat(&st);
  return st.erases;
}

// Runs in the first host request, in a process (flash calls may sleep,
// so this cannot be done in ftlinit).  Checks that the FTL state agrees
// with the flash and records what each LBA holds at boot.
static void
start(void)
{
  uint lba, zero;

  if(FTLUNIT)
    ftlunit_run(FTLUNIT);   // make logtest-check: test TODO n, then power off

  if(check(0) != 0){
    check(1);
    panic("ftl: initial state does not match the flash");
  }
  for(lba = 0; lba < NINIT; lba++){
    flash_read(lba, page);
    expect[lba] = pagehash(page);
  }
  memset(page, 0, FLASH_PAGE);
  zero = pagehash(page);
  for(lba = NINIT; lba < FSSIZE; lba++)
    expect[lba] = zero;
  started = 1;
}

// A read returned the wrong data: explain and panic.
static void
badread(uint lba)
{
  uint ppn;

  cprintf("ftl_read: lba %d returned wrong data: ", lba);
  if(written[lba] != 0)
    cprintf("not what host write #%d wrote (now at host write #%d)\n",
            written[lba], nhostwrite);
  else if(lba < NINIT)
    cprintf("not what it held at boot (it was never written)\n");
  else
    cprintf("it was never written, so it must read as all zeros\n");

  ppn = l2p[lba];
  if(ppn == UNMAPPED)
    cprintf("  l2p[%d] = UNMAPPED\n", lba);
  else if(ppn >= FLASH_NPAGES)
    cprintf("  l2p[%d] = %d, which is not a page number\n", lba, ppn);
  else
    cprintf("  l2p[%d] = ppn %d (erase block %d, offset %d); OOB of ppn %d = lba %d; valid[%d] = %s\n",
            lba, ppn, PPN_BLK(ppn), PPN_OFF(ppn), ppn, flash_oob(ppn), ppn, pgname(valid[ppn]));
  panic("ftl_read");
}

// The one entry point for host requests (see the top of this file).
static void
hostio(uint lba, void *data, int write)
{
  uint erases;

  ftl_lock();
  if(!started)
    start();

  if(write){
    nhostwrite++;
    flash_hostwrite();
    erases = nerases();
    ftl_write(lba, data);
    expect[lba] = pagehash(data);
    written[lba] = nhostwrite;
    if(nerases() != erases && check(0) != 0){
        check(1);
      cprintf("ftl_write: FTL state is wrong after GC (host write #%d, lba %d); the ftlcheck: lines tell what is wrong\n",
              nhostwrite, lba);
      panic("ftl_write");
    }
  } else {
    nhostread++;
    ftl_read(lba, data);
    if(pagehash(data) != expect[lba])
      badread(lba);
  }

  ftl_unlock();
}

//PAGEBREAK!
// For the check tests (ftlunit.c) only.  They build small states by hand
// (ftlunit.c checks that each is one a real run can reach), so these do no
// checking of their own.

// Put the FTL back in its boot state, and erase every block outside the
// boot image that has been programmed.  The flash device's runaway guard
// starts over (a check test programs pages without host writes).
void
ftlunit_reset(void)
{
  uint blk;

  for(blk = NINIT / PAGES_PER_EB; blk < FLASH_NBLKS; blk++)
    if(nprog(blk) != 0)
      flash_erase(blk);
  ftl_init();
  memset(erasecnt, 0, sizeof(erasecnt));
  flash_guardreset();
}

// Make the free queue exactly blks[0..n-1], head first.
void
ftlunit_setfree(const uint *blks, int n)
{
  int i;

  freeq.head = freeq.n = 0;
  memset(freeq.in, 0, sizeof(freeq.in));
  for(i = 0; i < n; i++){
    freeq.blk[freeq.n++] = blks[i];
    freeq.in[blks[i]] = 1;
  }
}

// Copy the free queue, head first, into out[]; returns its length.
int
ftlunit_getfree(uint *out)
{
  uint i;

  for(i = 0; i < freeq.n; i++)
    out[i] = freeq.blk[(freeq.head + i) % FLASH_NBLKS];
  return freeq.n;
}

// Record every block pushed to the free queue (GC's victims, in the order
// they are erased) in buf, up to max (buf 0: stop).  Returns how many were
// recorded since the last call.
int
ftlunit_logpush(uint *buf, int max)
{
  int n;

  n = npushlog;
  pushlog = buf;
  maxpushlog = max;
  npushlog = 0;
  return n;
}

// The kit's check of the FTL state (as ftlcheck()): prints the first
// problems and returns how many there are.
int
ftlunit_check(void)
{
  return check(1);
}

// A hash of the whole FTL state (to see that a function changed nothing).
uint
ftlunit_statehash(void)
{
  uint h, i;

  h = 2166136261U;
#define MIX(x) (h = (h ^ (uint)(x)) * 16777619U)
  for(i = 0; i < FSSIZE; i++)
    MIX(l2p[i]);
  for(i = 0; i < FLASH_NPAGES; i++)
    MIX(valid[i]);
  for(i = 0; i < FLASH_NBLKS; i++)
    MIX(vcnt[i]);
  MIX(active_blk);
  MIX(active_off);
  MIX(freeq.n);
  for(i = 0; i < freeq.n; i++)
    MIX(freeq.blk[(freeq.head + i) % FLASH_NBLKS]);
#undef MIX
  return h;
}

//PAGEBREAK!
// Consistency check of the FTL state.

// The name of a page state, for messages.
static char*
pgname(int v)
{
  switch(v){
  case PG_VALID:   return "PG_VALID";
  case PG_INVALID: return "PG_INVALID";
  case PG_ERASED:  return "PG_ERASED";
  }
  return "not a page state";
}

static int nproblem;  // problems found by the current check
static int loud;      // print them?

// Count one problem; returns 1 if it should be printed.
static int
problem(void)
{
  nproblem++;
  return loud && nproblem <= 5;
}

// Check the FTL state against itself and against the flash.  With verbose
// set, print the first few problems.  Returns the number of problems.
// Caller holds the FTL lock.
static int
check(int verbose)
{
  uint lba, ppn, blk, off, oob, wp, n, mapped, nvalid;
  int v;

  nproblem = 0;
  loud = verbose;

  if(active_blk != -1 && (active_blk < 0 || active_blk >= FLASH_NBLKS)){
    if(problem())
      cprintf("ftlcheck: active_blk = %d is not an erase block (or -1)\n", active_blk);
    return nproblem;
  }

  // Each mapped LBA points to a PG_VALID page whose OOB names that LBA.
  mapped = 0;
  for(lba = 0; lba < FSSIZE; lba++){
    ppn = l2p[lba];
    if(ppn == UNMAPPED)
      continue;
    mapped++;
    if(ppn >= FLASH_NPAGES){
      if(problem())
        cprintf("ftlcheck: l2p[%d] = %d is not a page number\n", lba, ppn);
      continue;
    }
    if(valid[ppn] != PG_VALID && problem())
      cprintf("ftlcheck: l2p[%d] = ppn %d, but valid[%d] = %s\n", lba, ppn, ppn, pgname(valid[ppn]));
    oob = flash_oob(ppn);
    if(oob == FLASH_NO_LBA){
      if(problem())
        cprintf("ftlcheck: l2p[%d] = ppn %d, but ppn %d is erased\n", lba, ppn, ppn);
    } else if(oob != lba){
      if(problem())
        cprintf("ftlcheck: l2p[%d] = ppn %d, but the OOB of ppn %d says lba %d\n",
                lba, ppn, ppn, oob);
    }
  }

  // Each page is PG_ERASED exactly when it is erased on the flash; each
  // PG_VALID page is the current page of the LBA in its OOB; vcnt[] counts
  // the PG_VALID pages of each erase block.
  nvalid = 0;
  for(blk = 0; blk < FLASH_NBLKS; blk++){
    n = 0;
    for(off = 0; off < PAGES_PER_EB; off++){
      ppn = PPN(blk, off);
      v = valid[ppn];
      if(v != PG_VALID && v != PG_INVALID && v != PG_ERASED){
        if(problem())
          cprintf("ftlcheck: valid[%d] = %d is not PG_VALID, PG_INVALID or PG_ERASED\n", ppn, v);
        continue;
      }
      if(!flash_programmed(ppn)){         // erased on the flash
        if(v != PG_ERASED && problem())
          cprintf("ftlcheck: valid[%d] = %s, but ppn %d is erased (PG_ERASED)\n",
                  ppn, pgname(v), ppn);
        continue;
      }
      oob = flash_oob(ppn);
      if(v == PG_ERASED){
        if(problem())
          cprintf("ftlcheck: valid[%d] = PG_ERASED, but ppn %d holds data (lba %d)\n", ppn, ppn, oob);
        continue;
      }
      if(v != PG_VALID)
        continue;
      n++;
      if(l2p[oob] != ppn && problem())
        cprintf("ftlcheck: ppn %d is PG_VALID and holds lba %d, but l2p[%d] = %d\n",
                ppn, oob, oob, l2p[oob]);
    }
    nvalid += n;
    if(vcnt[blk] != n && problem())
      cprintf("ftlcheck: vcnt[%d] = %d, but erase block %d has %d PG_VALID pages\n",
              blk, vcnt[blk], blk, n);
  }
  if(nvalid != mapped && problem())
    cprintf("ftlcheck: %d pages are PG_VALID, but %d LBAs are mapped\n", nvalid, mapped);

  // Free blocks are erased, the active block is filled up to active_off,
  // and every other block is full.
  if(active_blk != -1 && active_off >= PAGES_PER_EB && problem())
    cprintf("ftlcheck: active_off = %d; a full block must be closed (active_blk = -1)\n",
            active_off);
  for(blk = 0; blk < FLASH_NBLKS; blk++){
    wp = nprog(blk);
    if(freeq.in[blk]){
      if(wp != 0 && problem())
        cprintf("ftlcheck: erase block %d is in the free queue, but %d of its pages are programmed\n",
                blk, wp);
      if((int)blk == active_blk && problem())
        cprintf("ftlcheck: erase block %d is both active and in the free queue\n", blk);
    } else if((int)blk == active_blk){
      if(wp != active_off && problem())
        cprintf("ftlcheck: active_off = %d, but the active erase block %d has %d programmed pages\n",
                active_off, blk, wp);
    } else if(wp != PAGES_PER_EB){
      if(problem())
        cprintf("ftlcheck: erase block %d is neither free nor active, but only %d of its %d pages are programmed\n",
                blk, wp, PAGES_PER_EB);
    }
  }

  if(loud && nproblem > 5)
    cprintf("ftlcheck: %d problems in all\n", nproblem);
  return nproblem;
}

//PAGEBREAK!
// System calls.  ftlwrite and ftlread give logtest raw access to the FTL,
// bypassing the file system.  They accept only LBAs [NINIT, FSSIZE),
// which the file system has not used yet right after boot (logtest runs
// alone on a fresh image).  The buffer is used in place: argptr() checked
// that it lies in the process's memory, which the kernel can address.

long
sys_ftlwrite(void)
{
  int lba;
  char *buf;

  if(argint(0, &lba) < 0 || argptr(1, &buf, FLASH_PAGE) < 0)
    return -1;
  if(lba < NINIT || lba >= FSSIZE)
    return -1;
  hostio(lba, buf, 1);
  return 0;
}

long
sys_ftlread(void)
{
  int lba;
  char *buf;

  if(argint(0, &lba) < 0 || argptr(1, &buf, FLASH_PAGE) < 0)
    return -1;
  if(lba < NINIT || lba >= FSSIZE)
    return -1;
  hostio(lba, buf, 0);
  return 0;
}

long
sys_ftlstat(void)
{
  struct ftlstat *st;
  struct flashstat fs;

  if(argptr(0, (char**)&st, sizeof(*st)) < 0)
    return -1;
  ftl_lock();
  flash_getstat(&fs);
  st->host_writes = nhostwrite;
  st->host_reads = nhostread;
  st->programs = fs.programs;
  st->reads = fs.reads;
  st->erases = fs.erases;
  st->free_blks = freeq.n;
  st->hash = fs.hash;
  safestrcpy(st->policy, policyname[gc_policy], sizeof(st->policy));
  ftl_unlock();
  return 0;
}

// Switch the GC victim policy: "fifo", "greedy" or "simple".  Returns 0,
// or -1 if the name is unknown.
long
sys_ftlpolicy(void)
{
  char *name;
  int r;

  if(argstr(0, &name) < 0)
    return -1;
  ftl_lock();
  r = setpolicy(name);
  ftl_unlock();
  return r;
}

// Returns the number of problems found (0 if the FTL state is consistent)
// and prints the first few.
long
sys_ftlcheck(void)
{
  int n;

  ftl_lock();
  n = check(1);
  ftl_unlock();
  return n;
}

long
sys_ftlwear(void)
{
  ftl_lock();
  ftl_wearstat();
  ftl_unlock();
  return 0;
}
