// flash.h -- the NAND flash device.  DO NOT MODIFY.
//
// Page p is at offset p % PAGES_PER_EB of erase block p / PAGES_PER_EB.
// The sizes are in geom.h (made by the Makefile).
//
// Rule: program only an erased page (no overwrite).  To change a page that
// holds data, erase its whole erase block first.
// Breaking the rule fails the test (make dmtest), and panics in the file system.

#ifndef FLASH_H
#define FLASH_H

#include "geom.h"     // FSSIZE, FLASH_NPAGES, PAGES_PER_EB

#define FLASH_PAGE    512                             // bytes per page
#define FLASH_NBLKS   (FLASH_NPAGES / PAGES_PER_EB)   // erase blocks
#define FLASH_ERASED  0xFF                            // a byte of an erased page

#if FSSIZE % PAGES_PER_EB != 0 || FLASH_NPAGES % PAGES_PER_EB != 0 || FLASH_NPAGES < FSSIZE
#error "geom.h: FSSIZE and FLASH_NPAGES must be multiples of PAGES_PER_EB, FLASH_NPAGES >= FSSIZE"
#endif

// Time of each operation on a real chip, in microseconds (added up, not waited)
#define FLASH_T_READ    50
#define FLASH_T_PROG   500
#define FLASH_T_ERASE 4000

void flash_read(uint ppn, uchar *buf);            // page ppn -> buf (erased: all 0xFF)
void flash_program(uint ppn, const uchar *buf);   // buf -> page ppn (must be erased)
void flash_erase(uint pbn);                       // erase block pbn

#endif
