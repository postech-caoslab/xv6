// ftl_kit.c -- the entry of the FTL.  DO NOT MODIFY.
//
// bio.c calls ftlrw() where the original xv6 called iderw(), so the file
// system always runs on the FTL of ftl_direct.c: xv6 boots to the shell only
// when the FTL works.  The tests (make dmtest) do not need the file system.

#include "types.h"
#include "defs.h"
#include "param.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "fs.h"
#include "buf.h"
#include "ftl_direct.h"

static struct sleeplock ftllock;

// At boot, after flashinit(): pages 0..FSSIZE-1 hold the file system.
void
ftlinit(void)
{
  initsleeplock(&ftllock, "ftl");
  ftl_init();
}

// No lock for the tests: they run at boot, before the first process.
void
ftl_lock(void)
{
  if(myproc())
    acquiresleep(&ftllock);
}

void
ftl_unlock(void)
{
  if(myproc())
    releasesleep(&ftllock);
}

// Set valid[] from the device (given).
void
ftl_init(void)
{
  uint p;

  for(p = 0; p < FLASH_NPAGES; p++)
    valid[p] = flash_programmed(p)? PG_VALID : PG_ERASED;
}

// Like iderw(): write buf if B_DIRTY is set, else read it.
void
ftlrw(struct buf *b)
{
  uint lba = b->blockno;

  if(!holdingsleep(&b->lock))
    panic("ftlrw: buf not locked");
  if((b->flags & (B_VALID|B_DIRTY)) == B_VALID)
    panic("ftlrw: nothing to do");
  if(b->dev != ROOTDEV){                   // not the file system disk
    iderw(b);
    return;
  }
  if(lba >= FSSIZE)
    panic("ftlrw: blockno");

  acquiresleep(&ftllock);
  if(b->flags & B_DIRTY){
    ftl_write(lba, b->data);
    if(valid[lba] != PG_VALID || !flash_programmed(lba)){
      cprintf("ftl: after ftl_write(%d): valid[%d] = %d, page %d %s\n",
              lba, lba, valid[lba], lba, flash_programmed(lba)? "holds data" : "is erased");
      panic("ftl_write");
    }
    b->flags |= B_VALID;
    b->flags &= ~B_DIRTY;
  } else {
    ftl_read(lba, b->data);
    b->flags |= B_VALID;
  }
  releasesleep(&ftllock);
}
