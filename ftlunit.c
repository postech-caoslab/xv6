// ftlunit.c -- the check tests (make logtest-check).  DO NOT MODIFY.
//
// Each TODO's function is tested on its own, on FTL states built for the
// test, against fixed expected values.  Every such state is one a real run
// can reach (settle() checks it; see "states" below).  The tests are built into every
// kernel but run only in one made with UNIT=n (make logtest-check does
// that, once per TODO): at the first disk access, before the file system
// starts, the kit calls ftlunit_run(n), which tests TODO n, prints the
// results and powers the machine off.  So TODO n can be checked even if
// the other TODOs are not done yet -- except that TODO 4 and TODO 5 call
// alloc_page() and mark_*() (TODO 2, 3), TODO 6 calls gc_collect() and
// ftl_write() too (with the kit's simple policy), and TODO 8 (FIFO) runs a
// whole workload on the small device (TODO 1-6).
//
// Each test prints its input and expected result before it runs: if the
// kernel panics, the last TEST line shows which test was running.

#include "types.h"
#include "defs.h"
#include "param.h"
#include "x86.h"
#include "fs.h"
#include "flash.h"
#include "ftl_log.h"

static int ntest, nok;
static uchar pg[FLASH_PAGE], want[FLASH_PAGE];
static uint q[FLASH_NBLKS];             // a free queue being built
static int nq;

// ---------------------------------------------------------------- helpers

// The data of version ver of lba.
static void
pattern(uchar *p, uint lba, uint ver)
{
  int i;

  for(i = 0; i < FLASH_PAGE; i++)
    p[i] = (lba * 7 + ver * 13 + i) & 0xFF;
}

static void
begin(char *id, char *name, char *input, char *expected)
{
  cprintf("TEST %s: %s\n", id, name);
  cprintf("  input:    %s\n", input);
  cprintf("  expected: %s\n", expected);
}

static void
verdict(int ok, char *hint)
{
  ntest++;
  if(ok)
    nok++;
  else if(hint)
    cprintf("  check:    %s\n", hint);
  cprintf("  -> %s\n", ok ? "OK" : "FAIL");
}

static uint
nprograms(void)
{
  struct flashstat st;

  flash_getstat(&st);
  return st.programs;
}

static uint
nerases(void)
{
  struct flashstat st;

  flash_getstat(&st);
  return st.erases;
}

static uchar ver[FSSIZE];       // the version of the data each LBA has now

// 1 if page ppn holds the data lba has now.
static int
holds(uint ppn, uint lba)
{
  flash_read(ppn, pg);
  pattern(want, lba, ver[lba]);
  return memcmp(pg, want, FLASH_PAGE) == 0;
}

// Write the next version of lba with ftl_write() (yours).
static void
hostwrite(uint lba)
{
  ver[lba]++;
  pattern(pg, lba, ver[lba]);
  ftl_write(lba, pg);
}

// The name of a page state, for the yours: lines.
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

// Number of programmed pages of erase block blk (its first ones).
static uint
nprog(uint blk)
{
  uint off, n;

  n = 0;
  for(off = 0; off < PAGES_PER_EB; off++)
    n += flash_programmed(PPN(blk, off));
  return n;
}

// ---------------------------------------------------------------- states
//
// A test's state is made by writing pages the way host writes and GC leave
// them (put()), never by setting counts, so it is one a real run can reach.
// settle() finishes it and checks that:
//   - the FTL state and the flash agree (the kit's check finds nothing);
//   - an open active block has at least one page (R6 opens a block only
//     to hand out its first page);
//   - every invalid page holds an old version of an LBA whose current page
//     is elsewhere (an LBA, once written, is never unwritten).
// A state that fails is a mistake in this file, not in yours.

#define KEEP(n)  ((1u << (n)) - 1)     // a block's first n pages stay valid
#define ALL      0xFFFFFFFFu            // all of them

static uint spill, spilloff;    // where rewrite() writes next (block, offset)
static uint padlba;             // the next LBA for filling up the last spill block

// The boot state.
static void
reset(void)
{
  ftlunit_reset();
  memset(ver, 0, sizeof(ver));
  spill = spilloff = 0;
  padlba = 14100;
}

// rewrite() writes to erase block blk, then the next ones.
static void
spillto(uint blk)
{
  spill = blk;
  spilloff = 0;
}

// Write the next version of lba into page ppn: ppn becomes PG_VALID and
// l2p[lba] = ppn; the old page of lba, if any, becomes PG_INVALID.
static void
put(uint ppn, uint lba)
{
  uint old;

  old = l2p[lba];
  ver[lba]++;
  pattern(pg, lba, ver[lba]);
  flash_program(ppn, pg, lba);
  if(old != UNMAPPED){
    valid[old] = PG_INVALID;
    vcnt[PPN_BLK(old)]--;
  }
  valid[ppn] = PG_VALID;
  vcnt[PPN_BLK(ppn)]++;
  l2p[lba] = ppn;
}

// Write lba again, to the next page of the spill blocks.
static void
rewrite(uint lba)
{
  if(spilloff == PAGES_PER_EB){
    spill++;
    spilloff = 0;
  }
  put(PPN(spill, spilloff++), lba);
}

// Write again (rewrite()) the LBA of every page of the full block blk
// whose bit is not set in keep: only the pages in keep stay valid.
static void
keeponly(uint blk, uint keep)
{
  uint off;

  for(off = 0; off < PAGES_PER_EB; off++)
    if(!(keep & (1u << off)))
      rewrite(flash_oob(PPN(blk, off)));
}

// Fill the erased block blk (page off gets lba0 + off), then keeponly(keep).
static void
block(uint blk, uint lba0, uint keep)
{
  uint off;

  for(off = 0; off < PAGES_PER_EB; off++)
    put(PPN(blk, off), lba0 + off);
  keeponly(blk, keep);
}

// The state is complete.  The last spill block is filled up with new LBAs
// (unless it is the active block act); act (-1: none) becomes the active
// block, filled up to its programmed pages; the free queue is every erased
// block after the boot image, lowest first.  Then check the state.
static void
settle(int act)
{
  uint ppn, blk;
  int bad;

  if(spilloff > 0 && (int)spill != act)
    while(spilloff < PAGES_PER_EB)
      put(PPN(spill, spilloff++), padlba++);
  active_blk = act;
  active_off = (act == -1) ? 0 : nprog(act);
  nq = 0;
  for(blk = NINIT / PAGES_PER_EB; blk < FLASH_NBLKS; blk++)
    if((int)blk != act && nprog(blk) == 0)
      q[nq++] = blk;
  ftlunit_setfree(q, nq);

  bad = ftlunit_check();
  if(active_blk != -1 && active_off == 0)
    bad++;
  for(ppn = 0; ppn < FLASH_NPAGES; ppn++)
    if(valid[ppn] == PG_INVALID && l2p[flash_oob(ppn)] == UNMAPPED)
      bad++;
  if(bad)
    panic("ftlunit: a test state no run can reach (a mistake in ftlunit.c)");
}

// The last block in the free queue.
static uint
freetail(void)
{
  int n;

  n = ftlunit_getfree(q);
  return n > 0 ? q[n - 1] : -1;
}

// ---------------------------------------------------------------- TODO 1

// After ftl_read(5000, pg) in tests 1-2 and 1-4: print what pg holds and
// return 1 if it is version ver of lba (the data of page ppn).
static int
seen(uint ppn, uint lba, uint v)
{
  pattern(want, lba, v);
  if(memcmp(pg, want, FLASH_PAGE) == 0){
    cprintf("  yours:    dst holds the data of ppn %d\n", ppn);
    return 1;
  }
  pattern(want, 9008, 1);
  if(memcmp(pg, want, FLASH_PAGE) == 0){
    cprintf("  yours:    dst holds the data of ppn 5000 (lba 9008): you read page lba, not page l2p[lba]\n");
    return 0;
  }
  pattern(want, 5000, 1);
  if(v != 1 && memcmp(pg, want, FLASH_PAGE) == 0){
    cprintf("  yours:    dst holds version 1 (the old page 1024), not version %d\n", v);
    return 0;
  }
  cprintf("  yours:    dst does not hold the data of ppn %d\n", ppn);
  return 0;
}

static void
todo1(void)
{
  int i;
  uint w;

  begin("1-1", "an LBA that was never written reads as zeros",
        "boot state: l2p[5000] = UNMAPPED; dst is filled with 0xaa",
        "ftl_read(5000, dst) sets all 512 bytes of dst to 0");
  reset();
  settle(-1);
  memset(pg, 0xaa, FLASH_PAGE);
  ftl_read(5000, pg);
  for(i = 0; i < FLASH_PAGE && pg[i] == 0; i++)
    ;
  if(i == FLASH_PAGE)
    cprintf("  yours:    all 512 bytes are 0\n");
  else
    cprintf("  yours:    byte %d of dst is 0x%x\n", i, pg[i]);
  verdict(i == FLASH_PAGE, "TODO 1: UNMAPPED = never written: fill dst with zeros (memset)");

  begin("1-2", "a written LBA reads the page that l2p points to",
        "erase block 156 is full of lbas 9000..9031, so ppn 5000 holds lba 9008; "
        "then lba 5000 was written to ppn 1024 (active block 32); l2p[5000] = 1024",
        "ftl_read(5000, dst) copies the data of ppn 1024 into dst");
  reset();
  block(156, 9000, ALL);           // ppn 5000 = PPN(156, 8) holds lba 9008
  put(1024, 5000);
  settle(32);
  memset(pg, 0, FLASH_PAGE);
  ftl_read(5000, pg);
  i = seen(1024, 5000, 1);
  verdict(i, "TODO 1: read page l2p[lba] into dst (flash_read), not page lba");

  begin("1-3", "an LBA of the boot image reads its page",
        "boot state: l2p[1] = 1 (LBA 1 is the superblock)",
        "ftl_read(1, dst): the first word of dst is 14336 (the file system size)");
  reset();
  settle(-1);
  memset(pg, 0, FLASH_PAGE);
  ftl_read(1, pg);
  w = *(uint*)pg;
  cprintf("  yours:    the first word of dst is %d\n", w);
  verdict(w == 14336, "TODO 1: read page l2p[lba] into dst (flash_read)");

  begin("1-4", "after an overwrite, the newest data is read",
        "as 1-2, then lba 5000 was written again: ppn 1024 holds version 1 (now invalid), "
        "ppn 1025 holds version 2; l2p[5000] = 1025 (both pages have lba 5000 in their OOB)",
        "ftl_read(5000, dst) copies version 2 (the data of ppn 1025) into dst");
  reset();
  block(156, 9000, ALL);           // ppn 5000 holds lba 9008
  put(1024, 5000);
  put(1025, 5000);
  settle(32);
  memset(pg, 0, FLASH_PAGE);
  ftl_read(5000, pg);
  i = seen(1025, 5000, 2);
  verdict(i, "TODO 1: the current page of lba is l2p[lba]; an older page with the same LBA in its OOB is stale");
}

// ---------------------------------------------------------------- TODO 2

static void
todo2(void)
{
  uint ppn, p0, e0, i, blk, first_eb, first_free;
  char *hint;

  begin("2-1", "one block: opened from the head of the free queue, handed out in order, closed when full",
        "boot state: no active block; free queue 32, 33, ..., 511",
        "32 calls return 1024, 1025, ..., 1055 (erase block 32, offsets 0..31); after the first call active_blk 32 "
        "and 479 free blocks; after the last call active_blk = -1; no page programmed, no block erased");
  reset();
  settle(-1);
  p0 = nprograms();
  e0 = nerases();
  hint = 0;
  ppn = alloc_page();
  first_eb = active_blk;
  first_free = freeq_count();
  if(ppn != 1024 || first_eb != 32 || first_free != 479){
    cprintf("  yours:    the first call returned %d; then active_blk %d, %d free blocks\n",
            ppn, first_eb, first_free);
    hint = "TODO 2 / R6: no active block -> active_blk = freeq_pop(), active_off = 0; "
           "hand out PPN(active_blk, active_off), then active_off++";
  }
  for(i = 1; hint == 0 && i < PAGES_PER_EB; i++){
    ppn = alloc_page();
    if(ppn != 1024 + i){
      cprintf("  yours:    call %d returned %d, not %d\n", i + 1, ppn, 1024 + i);
      hint = "TODO 2: pages come from the active block in order: PPN(active_blk, active_off++)";
    }
  }
  if(hint == 0 && active_blk != -1){
    cprintf("  yours:    they returned 1024, 1025, ..., 1055, but after the last call active_blk = %d, not -1\n",
            active_blk);
    hint = "TODO 2 / R6: when active_off reaches PAGES_PER_EB, close the block: active_blk = -1 "
           "(do not open the next block until a page is needed)";
  }
  if(hint == 0 && (nprograms() != p0 || nerases() != e0)){
    cprintf("  yours:    the pages are right, but alloc_page() did flash work: programs %d, erases %d\n",
            nprograms() - p0, nerases() - e0);
    hint = "TODO 2: alloc_page() only picks the page: it does not program, and it does not erase "
           "(the blocks in the free queue are already erased)";
  }
  if(hint == 0)
    cprintf("  yours:    they returned 1024, 1025, ..., 1055; active_blk 32 and 479 free blocks after the first, "
            "-1 after the last; 0 programmed, 0 erased\n");
  verdict(hint == 0, hint);

  begin("2-2", "the next call opens the next block in the free queue",
        "right after 2-1: no active block; free queue 33, 34, ..., 511",
        "returns 1056 (erase block 33, offset 0); then active_blk 33, active_off 1, 478 free blocks");
  ppn = alloc_page();
  cprintf("  yours:    returns %d; then active_blk %d, active_off %d, %d free blocks\n",
          ppn, active_blk, active_off, freeq_count());
  verdict(ppn == 1056 && active_blk == 33 && active_off == 1 && freeq_count() == 478,
          "TODO 2 / R6: open the next block only when a page is needed, from the head of the free queue, "
          "starting at offset 0 (active_off = 0)");

  begin("2-3", "the block at the HEAD of the free queue is opened, not the lowest number",
        "boot state, but free queue 40, 32, 33, ..., 39, 41, ..., 511",
        "returns 1280 (erase block 40, offset 0); then active_blk 40");
  reset();
  settle(-1);
  nq = 0;
  q[nq++] = 40;
  for(blk = NINIT / PAGES_PER_EB; blk < FLASH_NBLKS; blk++)
    if(blk != 40)
      q[nq++] = blk;
  ftlunit_setfree(q, nq);
  ppn = alloc_page();
  cprintf("  yours:    returns %d; then active_blk %d\n", ppn, active_blk);
  verdict(ppn == 1280 && active_blk == 40, "TODO 2 / R6: take the block at the head of the free queue (freeq_pop())");
}

// ---------------------------------------------------------------- TODO 3

// mark_valid() and mark_invalid() are called in the middle of a host write.
// The first part of a write of lba after boot, as ftl_write() does it:
// alloc_page() hands out ppn, the next page of erase block 32 (the first
// write opens it: it leaves the free queue), and ppn is programmed.
static void
startwrite(uint ppn, uint lba)
{
  if(ppn == 1024){
    reset();
    settle(-1);                       // free queue 32, 33, ..., 511
    ftlunit_setfree(q + 1, nq - 1);   // 33, ..., 511
  }
  active_blk = 32;
  active_off = PPN_OFF(ppn) + 1;
  ver[lba]++;
  pattern(pg, lba, ver[lba]);
  flash_program(ppn, pg, lba);
}

static void
todo3(void)
{
  uint old;

  begin("3-1", "mark_valid makes the page PG_VALID and adds it to its block's count",
        "two writes after boot: lba 5000 to ppn 1024, then lba 5001 to ppn 1025 (erase block 32); "
        "each write programs its page, then calls mark_valid on it",
        "valid[1024] = valid[1025] = PG_VALID, vcnt[32] = 2");
  startwrite(1024, 5000);
  mark_valid(1024);
  l2p[5000] = 1024;
  startwrite(1025, 5001);
  mark_valid(1025);
  l2p[5001] = 1025;
  cprintf("  yours:    valid[1024] = %s, valid[1025] = %s, vcnt[32] = %d\n",
          pgname(valid[1024]), pgname(valid[1025]), vcnt[32]);
  verdict(valid[1024] == PG_VALID && valid[1025] == PG_VALID && vcnt[32] == 2,
          "TODO 3: mark_valid: valid[ppn] = PG_VALID; vcnt[PPN_BLK(ppn)]++ (one more in the count of the page's erase block)");

  begin("3-2", "mark_invalid makes the page PG_INVALID and takes it off its block's count",
        "two writes after boot overwrite lbas 2 and 3 (ppns 2 and 3, erase block 0, the boot image: vcnt[0] = 32); "
        "each programs its new page (ppn 1024, 1025), then calls mark_invalid on the old page",
        "mark_invalid(2), then mark_invalid(3): valid[2] = valid[3] = PG_INVALID, vcnt[0] = 30");
  for(old = 2; old <= 3; old++){
    startwrite(1024 + old - 2, old);
    mark_invalid(old);
    valid[1024 + old - 2] = PG_VALID;     // the rest of the write
    vcnt[32]++;
    l2p[old] = 1024 + old - 2;
  }
  cprintf("  yours:    valid[2] = %s, valid[3] = %s, vcnt[0] = %d\n",
          pgname(valid[2]), pgname(valid[3]), vcnt[0]);
  verdict(valid[2] == PG_INVALID && valid[3] == PG_INVALID && vcnt[0] == 30,
          "TODO 3: mark_invalid: valid[ppn] = PG_INVALID (the page keeps its old data until its block is erased: "
          "not PG_ERASED); vcnt[PPN_BLK(ppn)]-- (one less in the count of the page's erase block)");
}

// ---------------------------------------------------------------- TODO 4

static void
todo4(void)
{
  uint p0, e0, lba;
  int ok;

  reset();
  settle(-1);
  p0 = nprograms();
  e0 = nerases();

  begin("4-1", "the first write of an LBA programs a fresh page",
        "boot state; lba 5000 was never written",
        "ftl_write(5000, data): 1 page programmed: ppn 1024 with OOB lba 5000 and the data; "
        "l2p[5000] = 1024, valid[1024] = PG_VALID, vcnt[32] = 1");
  hostwrite(5000);
  ok = nprograms() - p0 == 1 && l2p[5000] == 1024 && flash_oob(1024) == 5000 &&
       valid[1024] == PG_VALID && vcnt[32] == 1;
  cprintf("  yours:    %d programmed; l2p[5000] = %d, OOB of 1024 = %d, valid[1024] = %s, vcnt[32] = %d\n",
          nprograms() - p0, l2p[5000], flash_oob(1024), pgname(valid[1024]), vcnt[32]);
  if(ok && !holds(1024, 5000)){
    cprintf("  yours:    ppn 1024 does not hold the data\n");
    ok = 0;
  }
  verdict(ok, "TODO 4: ppn = alloc_page(); flash_program(ppn, src, lba); mark_valid(ppn); l2p[lba] = ppn");

  begin("4-2", "an overwrite goes to a fresh page; the old page becomes invalid",
        "right after 4-1",
        "ftl_write(5000, data v2): ppn 1025 with OOB 5000; l2p[5000] = 1025, "
        "valid[1024] = PG_INVALID, valid[1025] = PG_VALID, vcnt[32] = 1");
  hostwrite(5000);
  ok = l2p[5000] == 1025 && flash_oob(1025) == 5000 && valid[1024] == PG_INVALID &&
       valid[1025] == PG_VALID && vcnt[32] == 1;
  cprintf("  yours:    l2p[5000] = %d, OOB of 1025 = %d, valid[1024] = %s, valid[1025] = %s, vcnt[32] = %d\n",
          l2p[5000], flash_oob(1025), pgname(valid[1024]), pgname(valid[1025]), vcnt[32]);
  verdict(ok, "TODO 4: old = l2p[lba]; ...; if(old != UNMAPPED) mark_invalid(old)");

  begin("4-3", "an overwrite of an LBA of the boot image",
        "right after 4-2; lba 3 is in ppn 3 (erase block 0)",
        "ftl_write(3, data): ppn 1026 with OOB 3; l2p[3] = 1026, valid[3] = PG_INVALID, vcnt[0] = 31, vcnt[32] = 2");
  hostwrite(3);
  ok = l2p[3] == 1026 && flash_oob(1026) == 3 && valid[3] == PG_INVALID && vcnt[0] == 31 && vcnt[32] == 2;
  cprintf("  yours:    l2p[3] = %d, OOB of 1026 = %d, valid[3] = %s, vcnt[0] = %d, vcnt[32] = %d\n",
          l2p[3], flash_oob(1026), pgname(valid[3]), vcnt[0], vcnt[32]);
  verdict(ok, "TODO 4: invalidate the old page of lba wherever it is (mark_invalid(old))");

  begin("4-4", "writes fill the erase blocks in order",
        "right after 4-3",
        "30 writes of lbas 6000..6029: the last goes to ppn 1056 (erase block 33, offset 0); "
        "then active_blk 33, active_off 1, 478 free blocks, vcnt[32] = 31, vcnt[33] = 1");
  for(lba = 6000; lba < 6030; lba++)
    hostwrite(lba);
  ok = l2p[6029] == 1056 && active_blk == 33 && active_off == 1 && freeq_count() == 478 &&
       vcnt[32] == 31 && vcnt[33] == 1;
  cprintf("  yours:    l2p[6029] = %d; active_blk %d, active_off %d, %d free blocks, vcnt[32] = %d, vcnt[33] = %d\n",
          l2p[6029], active_blk, active_off, freeq_count(), vcnt[32], vcnt[33]);
  verdict(ok, "TODO 4: every write takes its page from alloc_page()");

  begin("4-5", "no GC while there are plenty of free blocks",
        "all the writes above (at least 478 free blocks)",
        "33 pages programmed in all, 0 blocks erased");
  cprintf("  yours:    %d pages programmed, %d blocks erased\n", nprograms() - p0, nerases() - e0);
  verdict(nprograms() - p0 == 33 && nerases() == e0,
          "TODO 4 / R1: run gc() only if freeq_count() <= GC_LOW");
}

// ---------------------------------------------------------------- TODO 5

// Block 40 is full of lbas 10000..10031; all of them except 10001, 10004
// and 10007 (offsets 1, 4, 7) were written again later, to block 45.  The
// active block 50 has its first n pages (lbas 11000, ...).
static void
victim40(int n)
{
  int i;

  reset();
  spillto(45);
  block(40, 10000, (1u << 1) | (1u << 4) | (1u << 7));
  for(i = 0; i < n; i++)
    put(PPN(50, i), 11000 + i);
  settle(50);
}

static void
todo5(void)
{
  uint p0, off, nerased;
  int ok;

  begin("5-1", "the valid pages are copied, in page order, to the active block",
        "block 40 is full of lbas 10000..10031, but all except 10001, 10004, 10007 were written again "
        "later (to block 45): its valid pages are offsets 1, 4, 7; the active block 50 has 1 page (active_off 1)",
        "gc_collect(40): 3 pages programmed: ppn 1601 (lba 10001), 1602 (10004), 1603 (10007); "
        "l2p of the three lbas = 1601, 1602, 1603, which are PG_VALID; vcnt[50] = 4, vcnt[40] = 0");
  victim40(1);
  p0 = nprograms();
  gc_collect(40);
  ok = nprograms() - p0 == 3 &&
       flash_oob(1601) == 10001 && flash_oob(1602) == 10004 && flash_oob(1603) == 10007 &&
       l2p[10001] == 1601 && l2p[10004] == 1602 && l2p[10007] == 1603 &&
       valid[1601] == PG_VALID && valid[1602] == PG_VALID && valid[1603] == PG_VALID &&
       vcnt[50] == 4 && vcnt[40] == 0;
  cprintf("  yours:    %d programmed; OOB of 1601, 1602, 1603 = %d, %d, %d; l2p = %d, %d, %d; "
          "valid = %s, %s, %s; vcnt[50] = %d, vcnt[40] = %d\n",
          nprograms() - p0, flash_oob(1601), flash_oob(1602), flash_oob(1603),
          l2p[10001], l2p[10004], l2p[10007], pgname(valid[1601]), pgname(valid[1602]),
          pgname(valid[1603]), vcnt[50], vcnt[40]);
  verdict(ok, "TODO 5 / R4: offset 0, 1, ... of blk; for each valid page: lba = flash_oob(); flash_read(); "
          "nppn = alloc_page(); flash_program(nppn, gcbuf, lba); mark_invalid(ppn); mark_valid(nppn); l2p[lba] = nppn");

  begin("5-2", "the copies hold the data",
        "right after 5-1",
        "ppn 1601, 1602, 1603 hold the data of lbas 10001, 10004, 10007");
  ok = holds(1601, 10001) && holds(1602, 10004) && holds(1603, 10007);
  cprintf("  yours:    the data %s\n", ok ? "is right" : "is not right");
  verdict(ok, "TODO 5: read the page into gcbuf (flash_read) and program gcbuf");

  begin("5-3", "the victim is erased, its pages are PG_ERASED, and it goes to the tail of the free queue",
        "right after 5-1",
        "block 40 is erased, valid[] of all its pages is PG_ERASED, and it is the last block in the free queue");
  for(off = 0, nerased = 0; off < PAGES_PER_EB; off++)
    if(valid[PPN(40, off)] == PG_ERASED)
      nerased++;
  ok = nprog(40) == 0 && nerased == PAGES_PER_EB && blk_is_free(40) && freetail() == 40;
  cprintf("  yours:    block 40 has %d programmed pages and %d PG_ERASED pages, is %sfree, "
          "the tail of the free queue is %d\n",
          nprog(40), nerased, blk_is_free(40) ? "" : "not ", freetail());
  verdict(ok, "TODO 5 / R5: after the copies, flash_erase(blk); valid[] of each page of blk = PG_ERASED; "
          "freeq_push(blk)");

  begin("5-4", "when the active block fills up during GC, the next block comes from the free queue",
        "as 5-1, but the active block 50 already has 30 pages (active_off 30); free queue 32, 33, ...",
        "copies to ppn 1630 (lba 10001), 1631 (10004), then 1024 (10007, erase block 32, offset 0); "
        "then active_blk 32, active_off 1");
  victim40(30);
  gc_collect(40);
  ok = flash_oob(1630) == 10001 && flash_oob(1631) == 10004 && flash_oob(1024) == 10007 &&
       l2p[10007] == 1024 && active_blk == 32 && active_off == 1;
  cprintf("  yours:    OOB of 1630, 1631, 1024 = %d, %d, %d; l2p[10007] = %d; active_blk %d, active_off %d\n",
          flash_oob(1630), flash_oob(1631), flash_oob(1024), l2p[10007], active_blk, active_off);
  verdict(ok, "TODO 5 / R4: get every new page from alloc_page(), as host writes do");

  begin("5-5", "a victim with no valid pages is just erased",
        "block 41 is full of lbas 12000..12031, all written again later (to block 45): none of its pages "
        "is valid; the active block 50 has 1 page",
        "gc_collect(41): 0 pages programmed; block 41 erased and last in the free queue");
  reset();
  spillto(45);
  block(41, 12000, 0);
  put(PPN(50, 0), 11000);
  settle(50);
  p0 = nprograms();
  gc_collect(41);
  ok = nprograms() == p0 && nprog(41) == 0 && freetail() == 41;
  cprintf("  yours:    %d programmed; block 41 has %d programmed pages; the tail of the free queue is %d\n",
          nprograms() - p0, nprog(41), freetail());
  verdict(ok, "TODO 5: copy only the PG_VALID pages (valid[]), then erase and free the block");
}

// ---------------------------------------------------------------- TODO 6

// The device nearly full, as a run leaves it right before GC.  Every block
// of data after the boot image is full (page p holds lba p), but in blocks
// 40..43 only these pages are still valid:
//   40: offsets 3, 17     (lbas 1283, 1297)
//   41: offsets 0, 1, 2   (1312, 1313, 1314)
//   42: offsets 5, 30     (1349, 1374)
//   43: offsets 0..4      (1376 .. 1380)
// their other LBAs were written again, and again, to blocks 440 and up,
// until only nfree blocks are free (the last ones) and the active block
// (the one before them) has 1 page.  So blocks 40..43 are the lowest-
// numbered blocks with invalid pages: the kit's simple policy picks them.
static void
nearfull(uint nfree)
{
  static const uint keep[4] = { (1u << 3) | (1u << 17), KEEP(3), (1u << 5) | (1u << 30), KEEP(5) };
  uint blk, lba, last;

  reset();
  spillto(440);
  for(blk = NINIT / PAGES_PER_EB; blk < 440; blk++)
    block(blk, PPN(blk, 0), (blk >= 40 && blk <= 43) ? keep[blk - 40] : ALL);
  last = FLASH_NBLKS - 1 - nfree;
  for(lba = PPN(40, 0); !(spill == last && spilloff == 1); lba = (lba + 1 < PPN(44, 0)) ? lba + 1 : PPN(40, 0))
    if(PPN_BLK(l2p[lba]) >= 44)           // not one of the valid pages of 40..43
      rewrite(lba);
  settle(last);
}

// The copies GC made: ppn base + i must hold lba wantlba[i] (i < n).
static int
copies(uint base, const uint *wantlba, int n)
{
  int i;

  for(i = 0; i < n; i++)
    if(flash_oob(base + i) != wantlba[i] || l2p[wantlba[i]] != base + i){
      cprintf("  yours:    copy %d: ppn %d holds lba %d, expected lba %d (l2p[%d] = %d)\n",
              i + 1, base + i, flash_oob(base + i), wantlba[i], wantlba[i], l2p[wantlba[i]]);
      return 0;
    }
  return 1;
}

// The free queue after GC, from position 4 on (the victims, in order).
static int
victims(const uint *want4)
{
  int n, i, ok;

  n = ftlunit_getfree(q);
  ok = (n == 8);
  for(i = 0; i < 4 && i + 4 < n; i++)
    if(q[i + 4] != want4[i])
      ok = 0;
  cprintf("  yours:    %d free blocks; the victims (the free queue after 508..511):", n);
  for(i = 4; i < n; i++)
    cprintf(" %d", q[i]);
  cprintf("\n");
  return ok;
}

static void
todo6(void)
{
  static const uint sv[] = { 40, 41, 42, 43 };
  static const uint sl[] = { 1283, 1297, 1312, 1313, 1314, 1349, 1374,
                             1376, 1377, 1378, 1379, 1380 };
  uint p0, e0, i;
  int ok;

  begin("6-1", "GC collects until GC_HIGH blocks are free",
        "the device nearly full: 4 free blocks (508..511); active block 507 has 1 page; "
        "the blocks with invalid pages are 40 (2 valid), 41 (3), 42 (2), 43 (5) and some from 440 on; "
        "policy simple (the kit's: the lowest-numbered block with an invalid page)",
        "gc(): victims 40, 41, 42, 43 (then 8 blocks are free); 12 copies to ppn 16225..16236 "
        "(block 507, offsets 1..12): lbas 1283 1297 1312 1313 1314 1349 1374 1376..1380");
  nearfull(4);
  gc_policy = GC_SIMPLE;
  p0 = nprograms();
  e0 = nerases();
  gc();
  ok = victims(sv) & copies(16225, sl, 12) & (nerases() - e0 == 4) & (nprograms() - p0 == 12);
  cprintf("  yours:    %d blocks erased, %d pages programmed\n", nerases() - e0, nprograms() - p0);
  verdict(ok, "TODO 6 / R2: while freeq_count() < GC_HIGH: victim = gc_pick_victim(); gc_collect(victim)");

  begin("6-2", "after GC every moved LBA still reads its data",
        "right after 6-1",
        "the new pages of the 12 moved lbas hold their data");
  ok = 1;
  for(i = 0; i < 12; i++)
    if(!holds(16225 + i, sl[i]))
      ok = 0;
  cprintf("  yours:    the data %s\n", ok ? "is right" : "is not right");
  verdict(ok, "TODO 5: copy the data of each valid page (flash_read into gcbuf, then flash_program)");

  begin("6-3", "ftl_write runs GC first when free blocks are down to GC_LOW",
        "as 6-1 (4 free blocks, policy simple); lba 1283 is valid in block 40",
        "ftl_write(1283, data): GC first (4 blocks erased; it moves lba 1283 to ppn 16225), "
        "then lba 1283 goes to ppn 16237 and ppn 16225 becomes invalid: "
        "l2p[1283] = 16237, valid[16225] = PG_INVALID, vcnt[507] = 13");
  nearfull(4);
  gc_policy = GC_SIMPLE;
  e0 = nerases();
  hostwrite(1283);
  ok = nerases() - e0 == 4 && l2p[1283] == 16237 && flash_oob(16237) == 1283 &&
       valid[16225] == PG_INVALID && valid[16237] == PG_VALID && vcnt[507] == 13;
  cprintf("  yours:    %d blocks erased; l2p[1283] = %d, valid[16225] = %s, valid[16237] = %s, vcnt[507] = %d\n",
          nerases() - e0, l2p[1283], pgname(valid[16225]), pgname(valid[16237]), vcnt[507]);
  verdict(ok, "TODO 4 / R1: at the START of ftl_write: if freeq_count() <= GC_LOW, gc(); "
          "read old = l2p[lba] only after that (GC may have moved it)");

  begin("6-4", "no GC while more than GC_LOW blocks are free",
        "as 6-1 but one block less written: 5 free blocks (507..511), active block 506 has 1 page",
        "ftl_write(14335, data) (a new lba): no block erased; lba 14335 goes to ppn 16193 (block 506, offset 1)");
  nearfull(5);
  gc_policy = GC_SIMPLE;
  e0 = nerases();
  hostwrite(14335);
  ok = nerases() == e0 && l2p[14335] == 16193;
  cprintf("  yours:    %d blocks erased; l2p[14335] = %d\n", nerases() - e0, l2p[14335]);
  verdict(ok, "TODO 4 / R1: gc() only if freeq_count() <= GC_LOW (not <, not always)");
}

// ---------------------------------------------------------------- TODO 7
//
// The blocks with fewer valid pages were filled, then most of their LBAs
// were written again, to blocks 100, 101, ... (full of valid pages).

// Fill block blk with lbas 10000 + 32 * (blk - 40), ..., and keep its
// first n pages valid.
static void
used(uint blk, int n)
{
  block(blk, 10000 + PAGES_PER_EB * (blk - 40), KEEP(n));
}

static void
todo7(void)
{
  int v;
  uint h0;

  begin("7-1", "the block with the fewest valid pages is picked",
        "not free: 0..31 (32 valid each), 40 (10 valid), 41 (3), 42 (20), 100.. (32); no active block",
        "pick_greedy() returns 41");
  reset();
  spillto(100);
  used(40, 10);
  used(41, 3);
  used(42, 20);
  settle(-1);
  v = pick_greedy();
  cprintf("  yours:    returns %d\n", v);
  verdict(v == 41, "TODO 7 / R3: among the candidates, the smallest vcnt[]");

  begin("7-2", "on a tie, the lowest block number",
        "not free: 0..31 (32 valid), 41 (3), 42 (20), 45 (3), 100.. (32); no active block",
        "pick_greedy() returns 41");
  reset();
  spillto(100);
  used(41, 3);
  used(42, 20);
  used(45, 3);
  settle(-1);
  v = pick_greedy();
  cprintf("  yours:    returns %d\n", v);
  verdict(v == 41, "TODO 7 / R3: on a tie keep the block found first (go up from 0, compare with <)");

  begin("7-3", "free blocks are not candidates",
        "not free: 0..31 (32 valid), 41 (3), 42 (20), 100.. (32); free blocks such as 50 have 0 valid pages",
        "pick_greedy() returns 41");
  reset();
  spillto(100);
  used(41, 3);
  used(42, 20);
  settle(-1);
  v = pick_greedy();
  cprintf("  yours:    returns %d\n", v);
  verdict(v == 41, "TODO 7 / R3: skip free blocks (blk_is_free())");

  begin("7-4", "the active block is not a candidate",
        "not free: 0..31 (32 valid), 41 (3), 100 (32); 50 is the active block with 1 valid page",
        "pick_greedy() returns 41");
  reset();
  spillto(100);
  used(41, 3);
  put(PPN(50, 0), 11000);
  settle(50);
  v = pick_greedy();
  cprintf("  yours:    returns %d\n", v);
  verdict(v == 41, "TODO 7 / R3: skip the active block (active_blk)");

  begin("7-5", "a block with no valid pages is the best victim",
        "not free: 0..31 (32 valid), 41 (3), 46 (0), 100.. (32); no active block",
        "pick_greedy() returns 46");
  reset();
  spillto(100);
  used(41, 3);
  used(46, 0);
  settle(-1);
  v = pick_greedy();
  cprintf("  yours:    returns %d\n", v);
  verdict(v == 46, "TODO 7 / R3: a candidate with 0 valid pages is picked like any other");

  begin("7-6", "the boot image blocks are candidates too",
        "not free: 0..31 (32 valid, but in block 5 only 2: lbas 162..191 were written again), 41 (3), "
        "100.. (32); no active block",
        "pick_greedy() returns 5");
  reset();
  spillto(100);
  keeponly(5, KEEP(2));
  used(41, 3);
  settle(-1);
  v = pick_greedy();
  cprintf("  yours:    returns %d\n", v);
  verdict(v == 5, "TODO 7 / R3: blocks 0..31 are candidates like any other");

  begin("7-7", "pick_greedy changes nothing",
        "the state of 7-1",
        "the FTL state is the same before and after the call");
  reset();
  spillto(100);
  used(40, 10);
  used(41, 3);
  used(42, 20);
  settle(-1);
  h0 = ftlunit_statehash();
  pick_greedy();
  v = (ftlunit_statehash() == h0);
  cprintf("  yours:    the state %s\n", v ? "did not change" : "changed");
  verdict(v, "TODO 7: pick_greedy() only looks");
}

// ---------------------------------------------------------------- TODO 8
//
// FIFO is checked the way the graded tests check it: a whole workload from
// the boot state, through your ftl_write() and gc(), so any way of keeping
// the FIFO order works (the order number of each block, a queue, ...).
// make logtest-check runs it on the small device (make GEOM=small: 256
// erase blocks of 16 pages; the boot image is blocks 0..63), where it takes
// a second or two.  The numbers expected are for that device.

#define FIFO_ERASES 466     // the reference FTL's numbers for this workload
#define FIFO_PROGS  10439
#define FIFO_TOTALS "466 blocks erased and 10439 pages programmed in all"
#define FW     1400         // LBAs NINIT .. NINIT+FW-1 are written once,
#define FN     6000         // then FN random overwrites of them
#define FMAXV  2048         // victims recorded

static ushort fver[FW];     // the version each LBA has now
static uint fv[FMAXV];      // the victims, in the order they were erased
static int nfv;
static uint frng;

static uint
frnd(void)
{
  frng = frng * 1103515245 + 12345;
  return frng >> 8;
}

// Write the next version of LBA NINIT+i with ftl_write().
static void
fwrite1(uint i)
{
  fver[i]++;
  pattern(pg, NINIT + i, fver[i]);
  ftl_write(NINIT + i, pg);
}

static void
todo8(void)
{
  uint i, nboot, bad;
  int k, first, nchk, ok;

  nboot = NINIT / PAGES_PER_EB;
  begin("8-1", "FIFO collects the blocks of the boot image first, lowest number first",
        "the small device (256 erase blocks of 16 pages; the boot image is blocks 0..63, never opened); "
        "policy FIFO; from the boot state, through ftl_write(): lbas 1024..2423 written once, "
        "then 6000 random overwrites of them",
        "the first 64 victims of GC are blocks 0, 1, 2, ..., 63");
  if(FLASH_NPAGES != 4096 || PAGES_PER_EB != 16){
    cprintf("  yours:    this kernel is not built for the small device\n");
    verdict(0, "make logtest-check runs this test on the small device (GEOM=small)");
    return;
  }
  reset();
  settle(-1);
  gc_policy = GC_FIFO;
  frng = 44;
  ftlunit_logpush(fv, FMAXV);     // the kit notes the victims (freeq_push)
  for(i = 0; i < FW; i++)
    fwrite1(i);
  for(i = 0; i < FN; i++)
    fwrite1(frnd() % FW);
  nfv = ftlunit_logpush(0, 0);
  first = -1;
  for(k = 0; k < nfv; k++)
    if(fv[k] != k % FLASH_NBLKS){
      first = k;
      break;
    }
  ok = nfv >= nboot && (first == -1 || first >= nboot);
  if(ok)
    cprintf("  yours:    the first 64 victims were 0, 1, ..., 63\n");
  else if(first >= 0)
    cprintf("  yours:    victim %d was block %d, not block %d\n", first + 1, fv[first], first % FLASH_NBLKS);
  else
    cprintf("  yours:    GC collected only %d blocks\n", nfv);
  verdict(ok, "TODO 8 / R3: the boot image blocks were never opened: they are the oldest "
          "of all; on a tie, the lowest number first");

  begin("8-2", "then the blocks in the order they were opened, around and around",
        "right after 8-1",
        "victim k is block k mod 256: after 0..63 come 64, 65, ..., 255 (opened in that order), "
        "then 0, 1, ... again (opened again in the order they were erased); "
        FIFO_TOTALS);
  ok = first == -1 && nfv == FIFO_ERASES && nerases() == FIFO_ERASES && nprograms() == FIFO_PROGS;
  if(first >= 0)
    cprintf("  yours:    victim %d was block %d, not block %d (the block opened longest ago)\n",
            first + 1, fv[first], first % FLASH_NBLKS);
  cprintf("  yours:    %d blocks erased, %d pages programmed\n", nerases(), nprograms());
  verdict(ok, "TODO 8 / R3: the candidate opened longest ago (keep your own record of the order "
          "blocks are opened, in static variables); free blocks and the active block are never victims");

  begin("8-3", "the data and the FTL state are right after all that GC",
        "right after 8-2",
        "every lba 1024..2423 reads back its last data (ftl_read); the kit's check of the FTL "
        "state finds no problem");
  bad = 0;
  for(i = 0; i < FW; i++){
    ftl_read(NINIT + i, pg);
    pattern(want, NINIT + i, fver[i]);
    if(memcmp(pg, want, FLASH_PAGE) != 0)
      bad++;
  }
  nchk = ftlunit_check();
  cprintf("  yours:    %d lbas read back wrong; %d problems in the FTL state\n", bad, nchk);
  verdict(bad == 0 && nchk == 0, "TODO 4-6 went wrong somewhere in this long run (check them with "
          "make logtest-check TEST=n), or a size is written as a number: this test runs on a smaller "
          "device, so use FLASH_NBLKS, PAGES_PER_EB, FSSIZE, NINIT");
}

// ---------------------------------------------------------------- run

void
ftlunit_run(int todo)
{
  static char *name[] = { "", "ftl_read()", "alloc_page()", "mark_valid(), mark_invalid()",
                          "ftl_write()", "gc_collect()", "gc()", "pick_greedy()", "pick_fifo()" };

  if(todo < 1 || todo > 8)
    panic("ftlunit_run: bad TODO number");
  cprintf("\nTODO %d: %s\n", todo, name[todo]);          // ftlrun.sh shows it as "[n] ..."
  switch(todo){
  case 1: todo1(); break;
  case 2: todo2(); break;
  case 3: todo3(); break;
  case 4: todo4(); break;
  case 5: todo5(); break;
  case 6: todo6(); break;
  case 7: todo7(); break;
  case 8: todo8(); break;
  }
  cprintf("TODO %d (%s): %s\n", todo, name[todo], nok == ntest ? "PASS" : "FAIL");
  outw(0x604, 0x2000);    // power off (QEMU)
  outw(0xB004, 0x2000);
  for(;;)
    ;
}
