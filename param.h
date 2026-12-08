#define NPROC        64  // maximum number of processes
#define KSTACKSIZE 4096  // size of per-process kernel stack
#define NCPU          8  // maximum number of CPUs
#define NOFILE       16  // open files per process
#define NFILE       100  // open files per system
#define NINODE       50  // maximum number of active i-nodes
#define NDEV         10  // maximum major device number
#define ROOTDEV       1  // device number of file system root disk
#define MAXARG       32  // max exec arguments
#define MAXOPBLOCKS  10  // max # of blocks any FS op writes
#define LOGSIZE      (MAXOPBLOCKS*3)  // max data blocks in on-disk log
#define NBUF         (MAXOPBLOCKS*3)  // size of disk block cache
#include "geom.h"          // the flash geometry, made by the Makefile (make GEOM=standard|small):
                           //   FSSIZE        size of the file system in blocks (what the FS sees)
                           //   FLASH_NPAGES  physical flash pages: FSSIZE + 12.5% over-provisioning
                           //   PAGES_PER_EB  pages in one erase block
                           // standard: 14336 / 16384 / 32;  small: 3584 / 4096 / 16
#define NINIT         1024  // flash pages [0, NINIT) hold the mkfs image at boot

