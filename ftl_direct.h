// ftl_direct.h -- the direct-mapped FTL.  DO NOT MODIFY.
//
// Direct mapping: logical block lba is always in page lba.
// A write of block lba (ftl_write()):
//   page lba is erased:   program it
//   page lba holds data:  (1) ftl_load()     the other pages of its erase block -> page_buf[]
//                         (2) flash_erase()  the erase block
//                         (3) ftl_rewrite()  the new data and the saved pages

#ifndef FTL_DIRECT_H
#define FTL_DIRECT_H

#include "flash.h"

// valid[p]: the state of page p.  p is a page number: 0 .. FLASH_NPAGES-1
#define PG_ERASED   (-1)       // erased
#define PG_INVALID   0         // old data (not used by the direct-mapped FTL)
#define PG_VALID     1         // the data of its logical block

// page_buf[i], buf_flag[i]: memory for the page at offset i of one erase block.
// i is an offset in the erase block: 0 .. PAGES_PER_EB-1
struct page {
  uchar data[FLASH_PAGE];                     // the 512 bytes of one page
};

// defined in ftl_direct.c
extern int         valid[FLASH_NPAGES];
extern struct page page_buf[PAGES_PER_EB];    // the saved pages of one erase block
extern int         buf_flag[PAGES_PER_EB];    // 1: page_buf[i] holds the page at offset i

void ftl_init(void);                                         // given (ftl_kit.c)
void ftl_read(uint lba, uchar *data);                        // Quiz 1
void ftl_load(uint blk, uint lba);                           // Quiz 2
void ftl_rewrite(uint blk, uint lba, const uchar *data);     // Quiz 3
void ftl_write(uint lba, const uchar *data);                 // given

#endif
