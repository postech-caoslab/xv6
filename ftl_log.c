// ftl_log.c -- the log-structured flash translation layer (FTL): page
// mapping with garbage collection (greedy and FIFO victims).  This is the
// file you write (the pre-project quiz's was ftl_direct.c).
//
// The FTL state (l2p, valid, vcnt, active_blk, active_off, the free queue)
// and the rules R1-R7 are in ftl_log.h.  The flash device is in flash.h: it
// is the quiz's device plus the OOB (flash_oob()) and one more rule (pages
// in order inside a block).
//
//   - This is the only file you submit: changes to other files are not used.
//   - Use only flash.h, ftl_log.h, memset/memmove/memcpy/memcmp, panic and
//     cprintf.
//   - Keep the FTL state in ftl_log.h right at all times.  You may add
//     variables of your own (make them static, and keep them small), and
//     helper functions, only in ftl_log.c.
//   - Never write the device's sizes as numbers: use FSSIZE, FLASH_NPAGES,
//     FLASH_NBLKS, PAGES_PER_EB and NINIT.  The tests also run on a smaller
//     device (make GEOM=small).
//
// Do the TODOs in order.  After TODO 4, xv6 boots on your FTL (until the
// free blocks run out).  After TODO 6 it runs for good with the kit's simple
// policy (make qemu-nox POLICY=simple), and after TODO 7 and 8 with greedy
// and FIFO (POLICY=greedy, POLICY=fifo).

#include "types.h"
#include "defs.h"
#include "param.h"
#include "fs.h"
#include "flash.h"
#include "ftl_log.h"

// ---------------------------------------------------------------- Part 1: read, pages, valid pages

// Copy the current data of lba into data (FLASH_PAGE bytes).
// An LBA that was never written (l2p[lba] == UNMAPPED) reads as zeros.
void
ftl_read(uint lba, uchar *data)
{
  uint ppn;               // the page that holds lba's data

  // TODO 1
  // (1) Find lba's page: ppn = l2p[lba].
  // (2) UNMAPPED: fill data with zeros.                         Hint: memset()
  // (3) Otherwise read the page into data.                      Hint: flash_read()
  panic("TODO 1: ftl_read");      // delete this line when you do TODO 1
}

// Hand out the next page to program and return its ppn.             [R6]
// Pages come from the active erase block in order: offset 0, 1, ...,
// PAGES_PER_EB-1.  alloc_page() only picks the page: it does not program
// or erase anything, and it does not run GC.
uint
alloc_page(void)
{
  uint ppn;               // the page to hand out

  // TODO 2
  // (1) No active block (active_blk == -1): open the block at the head of
  //     the free queue: it becomes active_blk, with active_off = 0.
  //                                                             Hint: freeq_pop()
  //     (This is the one place where blocks are opened: record it here if
  //     your FIFO (TODO 8) needs the order.)
  // (2) The page is offset active_off of active_blk.            Hint: PPN()
  //     Move active_off on by one.
  // (3) That was the block's last page (active_off == PAGES_PER_EB):
  //     close the block: active_blk = -1.
  // (4) Return the page.
  panic("TODO 2: alloc_page");    // delete this line when you do TODO 2
}

// Page ppn now holds the current data of an LBA.
void
mark_valid(uint ppn)
{
  // TODO 3
  // Set valid[ppn] to PG_VALID and count the page in vcnt[] of its erase
  // block.                                                      Hint: PPN_BLK()
  panic("TODO 3: mark_valid");    // delete this line when you do TODO 3
}

// Page ppn's data is stale: the LBA was written again, or GC moved it.
void
mark_invalid(uint ppn)
{
  // TODO 3
  // Set valid[ppn] to PG_INVALID and take the page off vcnt[] of its erase
  // block.  (The page still holds the old data: it becomes PG_ERASED only
  // when its block is erased.)
  panic("TODO 3: mark_invalid");  // delete this line when you do TODO 3
}

// ---------------------------------------------------------------- Part 2: write

// Store data (FLASH_PAGE bytes) as the new data of lba, out of place: a
// fresh page gets the data, and lba's old page (if any) becomes invalid.
void
ftl_write(uint lba, const uchar *data)
{
  uint old;               // lba's old page, or UNMAPPED
  uint ppn;               // the fresh page

  // TODO 4
  // (1) Few free blocks left (freeq_count() <= GC_LOW): run GC first.  [R1]
  //                                                             Hint: gc()
  //     (gc() is TODO 6: until then it is not called, because there are
  //     plenty of free blocks.)
  // (2) old = l2p[lba].  Read it only now: GC may have moved lba's page.
  // (3) Get a fresh page and program data into it, with lba in its OOB.
  //                                                             Hint: alloc_page(), flash_program()
  // (4) If old is a page (not UNMAPPED), mark it invalid.       Hint: mark_invalid()
  // (5) Mark the fresh page valid and point l2p[lba] to it.     Hint: mark_valid()
  panic("TODO 4: ftl_write");     // delete this line when you do TODO 4
}

// ---------------------------------------------------------------- Part 3: garbage collection

// Collect erase block blk: move its valid pages out, erase it, and give it
// back to the free queue.
//   Its valid pages are copied in page order to pages from alloc_page(),
//   the same way host writes get pages.                              [R4, R7]
//   blk is erased right after its last valid page is copied (its pages
//   become PG_ERASED), and goes to the tail of the free queue.       [R5]
void
gc_collect(uint blk)
{
  uint off;               // page offset in blk
  uint ppn;               // the page being moved
  uint lba;               // the LBA it holds
  uint nppn;              // its new page

  // TODO 5
  // For each page of blk, off = 0 .. PAGES_PER_EB-1:            Hint: PPN()
  //   (1) Skip the page if it is not PG_VALID.                  Hint: valid[]
  //   (2) Find the LBA it holds: it is in its OOB.              Hint: flash_oob()
  //   (3) Read the page into gcbuf.                             Hint: flash_read()
  //   (4) Get a fresh page and program gcbuf into it, with the same LBA.
  //       Use alloc_page(), not ftl_write(): GC must not start GC.  [R7]
  //   (5) The old page becomes invalid, the new one valid, and l2p[lba]
  //       points to the new one.                                Hint: mark_invalid(), mark_valid()
  // Then:
  //   (6) Erase blk.                                             Hint: flash_erase()
  //   (7) Set valid[] of every page of blk to PG_ERASED (as the quiz's
  //       ftl_write() did after its erase).
  //   (8) Put blk at the tail of the free queue.                 Hint: freeq_push()
  panic("TODO 5: gc_collect");    // delete this line when you do TODO 5
}

// Garbage collection: collect victims until GC_HIGH blocks are free.  [R2]
// The victim comes from gc_pick_victim() (below), which runs the policy in
// force.  Until you write greedy and FIFO (TODO 7, 8), try gc() with the
// kit's simple policy: make qemu-nox POLICY=simple.
void
gc(void)
{
  int victim;             // the block to collect

  // TODO 6
  // While fewer than GC_HIGH blocks are free:                   Hint: freeq_count()
  //   (1) Pick a victim with the policy in force.               Hint: gc_pick_victim()
  //   (2) No victim (-1): panic("gc: no victim").  With 12.5% over-
  //       provisioning this cannot happen unless something else is wrong.
  //   (3) Collect it.                                           Hint: gc_collect()
  panic("TODO 6: gc");            // delete this line when you do TODO 6
}

// The victim policies.  Both look at the same candidates: every erase
// block that is neither free (blk_is_free()) nor the active block.  The
// blocks of the boot image are candidates too.  Both return the block
// number, or -1 if there is no candidate.

// Provided.  DO NOT MODIFY.
// The victim under the policy in force: gc_policy is set at boot
// (make qemu-nox POLICY=greedy, fifo or simple) or by ftlpolicy().
int
gc_pick_victim(void)
{
  switch(gc_policy){
  case GC_GREEDY:
    return pick_greedy();
  case GC_FIFO:
    return pick_fifo();
  case GC_SIMPLE:
    return pick_simple();       // the kit's (ftl_kit.c)
  }
  panic("gc_pick_victim: bad gc_policy");
}

// Greedy: the candidate with the fewest valid pages, so that GC copies
// as little as possible.                                             [R3]
//   Pick   the candidate with the smallest vcnt[]; on a tie, the lowest
//          block number.  Change nothing: only look.
int
pick_greedy(void)
{
  int victim;             // the best block so far, or -1
  uint blk;

  // TODO 7
  // (1) Go through the erase blocks in order: blk = 0 .. FLASH_NBLKS-1.
  // (2) Skip the free blocks and the active block.              Hint: blk_is_free()
  // (3) Keep the block with the smallest vcnt[].  On a tie keep the one
  //     you found first: going up, that is the lowest number.
  // (4) Return it (-1 if there was no candidate).
  panic("TODO 7: pick_greedy");   // delete this line when you do TODO 7
}

// FIFO: the candidate that was opened longest ago, i.e. the oldest.  [R3]
//   Pick   the candidate opened (taken from the free queue) longest ago.
//   FIFO does not look at vcnt[]: it may pick a block full of valid pages.
//   The kit does not record when blocks are opened: keep your own record
//   in static variables of this file (blocks are opened in alloc_page()),
//   for example the order number of each block, or a queue of the blocks
//   in the order you open them.  What counts is which block is picked.
int
pick_fifo(void)
{
  int victim;             // the best block so far, or -1
  uint blk;

  // TODO 8
  // (1) Keep a record of the order the blocks are opened in (static
  //     variables of your own, updated in alloc_page()).
  // (2) Among the candidates (as in TODO 7), keep the one opened longest
  //     ago.  Blocks never opened are the oldest; on a tie, the lowest
  //     block number.
  // (3) Return it (-1 if there was no candidate).
  panic("TODO 8: pick_fifo");     // delete this line when you do TODO 8
}
