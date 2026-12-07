// ftl_direct.c -- the direct-mapped FTL.  Edit only this file.
//
//   Quiz 1: ftl_read()    Quiz 2: ftl_load()    Quiz 3: ftl_rewrite()
//   Quiz 4: no code, it runs a workload on Quiz 1-3
// The flash device and its rule are in flash.h, the page states in ftl_direct.h.

#include "types.h"
#include "defs.h"
#include "ftl_direct.h"

int         valid[FLASH_NPAGES];       // the state of each page: PG_ERASED or PG_VALID
struct page page_buf[PAGES_PER_EB];    // the saved pages of one erase block
int         buf_flag[PAGES_PER_EB];    // 1: page_buf[i] holds the page at offset i

// Quiz 1: read block lba into data.
// The block is in page lba.  If page lba is erased, data is all zeros.
void
ftl_read(uint lba, uchar *data)
{
  // TODO: Quiz 1
}

// Quiz 2: step (1) of a write.  Save the pages of erase block blk that hold
// data, except page lba, in page_buf[].  Set buf_flag[] of every offset.
void
ftl_load(uint blk, uint lba)
{
  // TODO: Quiz 2
}

// Quiz 3: step (3) of a write.  Erase block blk is already erased.
// Program data into page lba and the saved pages back into their pages.
// Set valid[] of every page programmed.
void
ftl_rewrite(uint blk, uint lba, const uchar *data)
{
  // TODO: Quiz 3
}

// Write block lba (given).
void
ftl_write(uint lba, const uchar *data)
{
  uint blk = lba / PAGES_PER_EB;
  uint first = blk * PAGES_PER_EB;
  uint i;

  // page lba is erased: program it
  if(valid[lba] == PG_ERASED){
    flash_program(lba, data);
    valid[lba] = PG_VALID;
    return;
  }

  ftl_load(blk, lba);            // (1) save
  flash_erase(blk);              // (2) erase
  for(i = 0; i < PAGES_PER_EB; i++)
    valid[first + i] = PG_ERASED;
  ftl_rewrite(blk, lba, data);   // (3) program
}
