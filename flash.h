// flash.h -- the NAND flash device.  DO NOT MODIFY.
//
// [log] The device of the pre-project quiz (the direct-mapped FTL), with
// what the log-structured FTL adds.  Everything it adds or changes is marked
// [log]; the rest is the quiz's.
//
// Page p is at offset p % PAGES_PER_EB of erase block p / PAGES_PER_EB.
// The sizes are in geom.h (made by the Makefile).
//
// Rule: program only an erased page (no overwrite).  To change a page that
// holds data, erase its whole erase block first.
// [log] Rule 2: inside an erase block, program the pages in order: offset 0,
// then 1, then 2, ... (no skipping, no going back).  A real NAND chip
// requires it, and it is why the FTL writes a fresh page at the end of a
// block instead of writing in place.
// [log] Breaking either rule panics.
//
// [log] The OOB (out-of-band area).  Each page of a real NAND chip has a few
// spare bytes next to its data, which the FTL may use for itself.  Here
// they hold one number, the LBA of the data in the page:
//   flash_program(ppn, buf, lba)  writes buf to the page and lba to its OOB
//   flash_oob(ppn)                reads the LBA back (FLASH_NO_LBA: erased)
// With page mapping any page may hold any LBA, so only the OOB tells which
// LBA a page holds.  GC needs that: when it moves the valid pages out of a
// victim block, it must point l2p[] of each page's LBA to the new page.
// The OOB is not data: flash_read() never returns it, and erasing the block
// clears it.

#ifndef FLASH_H
#define FLASH_H

#include "geom.h"     // FSSIZE, FLASH_NPAGES, PAGES_PER_EB

#define FLASH_PAGE    512                             // bytes per page
#define FLASH_NBLKS   (FLASH_NPAGES / PAGES_PER_EB)   // erase blocks
#define FLASH_ERASED  0xFF                            // a byte of an erased page
#define FLASH_NO_LBA  0xFFFFFFFF                      // [log] the OOB of an erased page

#if FSSIZE % PAGES_PER_EB != 0 || FLASH_NPAGES % PAGES_PER_EB != 0 || FLASH_NPAGES < FSSIZE
#error "geom.h: FSSIZE and FLASH_NPAGES must be multiples of PAGES_PER_EB, FLASH_NPAGES >= FSSIZE"
#endif

// Time of each operation on a real chip, in microseconds (added up, not waited)
#define FLASH_T_READ    50
#define FLASH_T_PROG   500
#define FLASH_T_ERASE 4000

void flash_read(uint ppn, uchar *buf);            // page ppn -> buf (erased: all 0xFF)
void flash_program(uint ppn, const uchar *buf, uint lba);
                                                  // buf -> page ppn (must be erased)
                                                  // [log] CHANGED: + lba -> its OOB;
                                                  // ppn must be the next page of its block
void flash_erase(uint pbn);                       // erase block pbn
uint flash_oob(uint ppn);                         // [log] the LBA in page ppn's OOB

// [log] Counted by the device itself, for the FTL kit (ftlstat); the FTL
// cannot change them.
struct flashstat {
  uint   programs;  // pages programmed
  uint   reads;     // pages read
  uint   erases;    // erase blocks erased
  uint   hash;      // hash of the whole sequence of programs and erases
  uint64 us;        // the time of all the operations (FLASH_T_*), microseconds
};

#endif
