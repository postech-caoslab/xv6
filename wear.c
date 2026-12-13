// wear.c -- the post quiz: erase counts (Q1) and wear leveling (Q2).
// You write this file and two lines in your ftl_log.c (step (0) of each
// question).
//
//   - Submit this file and your ftl_log.c: changes to other files are not
//     used.
//   - erasecnt[], WL_GAP and the rule R8 are in ftl_log.h.
//   - Use only flash.h, ftl_log.h, panic and cprintf.  Never write the
//     device's sizes as numbers: the tests also run on a smaller device
//     (make GEOM=small).

#include "types.h"
#include "defs.h"
#include "param.h"
#include "fs.h"
#include "flash.h"
#include "ftl_log.h"

// ---------------------------------------------------------------- Q1: erase counts

// Print the erase counts of all FLASH_NBLKS erase blocks (the free blocks
// and the boot image's blocks too; a block never erased counts 0).  The
// system call ftlwear() calls it (the program wearstat, and make weartest1).
void
ftl_wearstat(void)
{
  uint blk;
  uint min = 0, max = 0;    // the smallest and the largest erase count
  uint sum = 0;             // all erase counts added up
  uint never = 0;           // the blocks never erased (erase count 0)
  uint avg_int = 0;         // the average: its integer part,
  uint avg_d1 = 0;          //   its first decimal digit,
  uint avg_d2 = 0;          //   and its second decimal digit

  // TODO Q1
  panic("TODO Q1: ftl_wearstat");     // delete this line when you do Q1

  cprintf("erase count: min %d, max %d, avg %d.%d%d, never erased %d of %d\n",
          min, max, avg_int, avg_d1, avg_d2, never, FLASH_NBLKS);
}

// ---------------------------------------------------------------- Q2: wear leveling

// Static wear leveling.  Greedy GC never picks a block full of cold data,
// so such a block is never erased while the others wear out.  After each
// gc(), rewrite the least-erased data block while it is WL_GAP or more
// erases behind the most-erased block.                               [R8]
void
wear_level(void)
{
  uint blk;
  uint max;                 // the largest erase count of all blocks
  int c;                    // the least-erased data block, or -1

  // TODO Q2
  panic("TODO Q2: wear_level");       // delete this line when you do Q2
}
