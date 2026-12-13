// ftl_log.h -- the log-structured FTL.  DO NOT MODIFY.

#ifndef FTL_LOG_H
#define FTL_LOG_H

#include "flash.h"

// valid[p]: the state of page p (as in the pre-project quiz; the
// direct-mapped FTL never had old data, but this one does)
#define PG_ERASED   (-1)      // erased: no data (it can be programmed)
#define PG_INVALID    0       // old data: its LBA was written again, or GC moved it
#define PG_VALID      1       // the current data of the LBA in its OOB

// defined in ftl_kit.c, set up at boot by the kit, and always kept right
// by the FTL: the kit checks it against the flash, and make logtest-check
// sets it up directly.
//
//   valid[ppn]     the state of page ppn: PG_VALID, PG_INVALID or PG_ERASED
//                  (a page goes PG_ERASED -> PG_VALID when it is programmed
//                  with new data, PG_VALID -> PG_INVALID when that data
//                  becomes old, and back to PG_ERASED when its block is erased)
//   l2p[lba]       the page that holds lba's current data, or UNMAPPED
//   vcnt[blk]      number of valid pages in erase block blk (its PG_VALID pages)
//   active_blk     the erase block new pages come from, or -1 (none open)
//   active_off     the next page offset to hand out in active_blk
//   gcbuf          a page buffer for GC (kernel stacks are too small for one)
extern int    valid[FLASH_NPAGES];
extern uint   l2p[FSSIZE];
extern ushort vcnt[FLASH_NBLKS];
extern int    active_blk;
extern uint   active_off;
extern uchar  gcbuf[FLASH_PAGE];
extern int    gc_policy;            // GC_FIFO, GC_GREEDY or GC_SIMPLE: set by the
                                    // kit; only gc_pick_victim() reads it

// The functions in ftl_log.c, in the order to write them (TODO 1-8).
// The kit calls ftl_read() and ftl_write() for every block that the file
// system or logtest reads or writes, one call at a time.
void ftl_init(void);                        // given (ftl_kit.c)
void ftl_read(uint lba, uchar *data);       // TODO 1  read lba's data
uint alloc_page(void);                      // TODO 2  next page to program
void mark_valid(uint ppn);                  // TODO 3  ppn holds current data
void mark_invalid(uint ppn);                // TODO 3  ppn's data is stale
void ftl_write(uint lba, const uchar *data); // TODO 4  write lba out of place
void gc_collect(uint blk);                  // TODO 5  move valid pages, erase blk
void gc(void);                              // TODO 6  collect until enough free
int  gc_pick_victim(void);                  // provided: the policy in force
int  pick_greedy(void);                     // TODO 7  greedy victim, or -1
int  pick_fifo(void);                       // TODO 8  FIFO victim, or -1
int  pick_simple(void);                     // the kit's simple policy, or -1

// ---------------------------------------------------------------- page numbers

#define PPN(blk, off) ((blk) * PAGES_PER_EB + (off))  // (erase block, offset) -> ppn
#define PPN_BLK(ppn)  ((ppn) / PAGES_PER_EB)          // ppn -> erase block
#define PPN_OFF(ppn)  ((ppn) % PAGES_PER_EB)          // ppn -> offset in its erase block

#define UNMAPPED  0xFFFFFFFF  // l2p[] value of an LBA that has no page

// ---------------------------------------------------------------- GC

#define GC_LOW    4           // run GC when free erase blocks <= GC_LOW
#define GC_HIGH   8           // GC collects until free erase blocks >= GC_HIGH

// GC victim policies (R3).  The kernel boots with the one given to make
// (make qemu-nox POLICY=fifo; the default is greedy), and a program can
// switch with ftlpolicy("fifo"), ftlpolicy("greedy") or ftlpolicy("simple").
#define GC_FIFO   0           // the block opened longest ago (TODO 8)
#define GC_GREEDY 1           // the block with the fewest valid pages (TODO 7)
#define GC_SIMPLE 2           // provided by the kit: the lowest-numbered block
                              // with an invalid page, to try gc() before
                              // FIFO and greedy are written (POLICY=simple)

// Queue of free erase blocks (erased and unused), first in first out.
// Provided by the kit.
void freeq_push(uint blk);  // add erased block blk at the tail
uint freeq_pop(void);       // remove and return the block at the head
uint freeq_count(void);     // number of blocks in the queue
int  blk_is_free(uint blk); // 1 if blk is in the queue

// ---------------------------------------------------------------- post quiz: wear (wear.c)

// erasecnt[blk]  how many times erase block blk has been erased: 0 at boot,
//                counted by gc_collect() right after it erases blk (Q1).
//                Defined in ftl_kit.c.
// WL_GAP         wear leveling rewrites a block while the most-erased block
//                has WL_GAP or more erases than the least-erased data block
//                (Q2, R8).  From make: 16, or make WLGAP=n; make WLGAP=off
//                makes it so large that wear leveling never starts.
extern uint erasecnt[FLASH_NBLKS];
#include "wlgap.h"            // WL_GAP (made by the Makefile)

void ftl_wearstat(void);                    // Q1  print min, max, average, never erased
void wear_level(void);                      // Q2  called at the end of gc()

// ---------------------------------------------------------------- rules
//
// These rules decide the numbers that are graded (pages programmed, blocks
// erased, and the order of every program and erase).  Follow them exactly:
// another reasonable choice still changes the numbers.
//
//   R1  GC start    At the start of every ftl_write(), if
//                   freeq_count() <= GC_LOW, call gc().
//   R2  GC end      gc() collects victims while freeq_count() < GC_HIGH.
//   R3  Victim      The candidates are the erase blocks that are neither
//                   free nor active (the blocks of the boot image too).
//                   gc_pick_victim() picks one with the policy in force
//                   (gc_policy):
//                     GREEDY  the candidate with the fewest valid pages
//                             (vcnt[]); on a tie, the lowest number.
//                     FIFO    the candidate opened (taken from the free
//                             queue) longest ago.  Blocks never opened (the
//                             boot image's) are the oldest; on a tie, the
//                             lowest number.
//                     SIMPLE  (the kit's) the lowest-numbered candidate that
//                             has an invalid page.
//   R4  Copies      A victim's valid pages are copied in page order
//                   (offset 0, 1, ...) into pages from alloc_page(), the
//                   same active block that host writes use.
//   R5  Erase       The victim is erased right after its last valid page
//                   is copied (its pages become PG_ERASED), and goes to
//                   the TAIL of the free queue.
//   R6  Active      A block is opened (taken from the HEAD of the free
//                   queue) only when a page is needed, and closed
//                   (active_blk = -1) as soon as its last page is handed out.
//   R7  No GC in GC GC copies use alloc_page(), never ftl_write().
//   R8  Wear        (post quiz) At the end of gc(), wear_level() repeats:
//       leveling    let max be the largest erasecnt[] of all erase blocks,
//                   and c the data block (neither free nor active) with the
//                   smallest erasecnt[]; on a tie, the one with fewer valid
//                   pages (vcnt[]); then the lowest number.  If
//                   max - erasecnt[c] >= WL_GAP, gc_collect(c), else stop.
//                   It runs under every policy.

#endif
