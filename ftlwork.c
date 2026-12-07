// ftlwork.c -- the FTL workload (Quiz 4: make dmtest4, make dmtest): block writes sent
// straight to ftl_write(), without the file system.  DO NOT MODIFY.
//
//   fill      blocks 0..FSSIZE-1 once, in order (the device starts erased)
//   random    WL_WARM random writes (not counted), then WL_RAND counted
//   hot/cold  WL_SKEW writes, 80% of them to the first 20% of the blocks
//   check     every block must read back the data of its last write
// The writes are the same in every run.  WAF = programs / host writes.
//
// It needs only the three FTL functions below and the device hooks under them,
// so it runs on any FTL: for another flash.c, change the hooks.

#include "types.h"
#include "defs.h"
#include "param.h"
#include "flash.h"

// ---------------------------------------------------------------- the FTL
void ftl_init(void);                            // the FTL state of the device as it is
void ftl_write(uint lba, const uchar *data);
void ftl_read(uint lba, uchar *data);

// ---------------------------------------------------------------- device hooks
// This kit: the test device of flash.c, counted in sim (ftlcheck.h).
#include "ftlcheck.h"

static void   dev_start(void)  { ftl_lock(); flash_testmode(1); tdev_reset(); sim.error = 0; }  // every page erased
static void   dev_end(void)    { flash_testmode(0); ftl_unlock(); }
static void   dev_zero(void)   { sim_counts(); }                 // counters back to 0
static uint   dev_reads(void)  { return sim.nread; }             // flash reads since dev_zero()
static uint   dev_progs(void)  { return sim.nprog; }             // flash programs
static uint64 dev_us(void)     { return sim.us; }                // time of the operations, microseconds
static const char* dev_error(void) { return sim.error; }         // 0, or the rule the FTL broke

// ---------------------------------------------------------------- the workload
#define WL_LBAS    FSSIZE
#define WL_WARM    8192
#define WL_RAND    8192
#define WL_SKEW    16384
#define WL_HOT     (WL_LBAS / 5)  // the hot blocks: 0..WL_HOT-1
#define WL_SEED    20261204u

static ushort ver[WL_LBAS];      // the number of the last write of each block
static uchar  wbuf[FLASH_PAGE], want[FLASH_PAGE];
static uint   seed;

struct phase { uint host, nread, nprog; uint64 us; };

static uint
rnd(uint n)                       // 0..n-1
{
  seed = seed * 1103515245u + 12345u;
  return (seed >> 8) % n;
}

// the data of write number v of block lba
static void
wl_data(uchar *buf, uint lba, uint v)
{
  uint k;

  for(k = 0; k < FLASH_PAGE; k++)
    buf[k] = (uchar)(lba * 31 + v * 17 + k);
  buf[0] = lba; buf[1] = lba >> 8; buf[2] = v; buf[3] = v >> 8;
}

static void
take(struct phase *p, uint host)
{
  p->host = host;
  p->nread = dev_reads();
  p->nprog = dev_progs();
  p->us = dev_us();
  dev_zero();
}

// one write of block lba; 1 if the device refused an operation
static int
put(uint lba, uint v)
{
  ver[lba] = v;
  wl_data(wbuf, lba, v);
  ftl_write(lba, wbuf);
  return dev_error() != 0;
}

// 0, or 1 if the device refused an operation.  *bad: the first block that reads back wrong.
static int
run(struct phase *ph, uint *bad)
{
  uint lba, i;

  seed = WL_SEED;
  ftl_init();
  dev_zero();
  for(lba = 0; lba < WL_LBAS; lba++)
    if(put(lba, 0))
      return 1;
  take(&ph[0], WL_LBAS);

  for(i = 0; i < WL_WARM; i++){
    lba = rnd(WL_LBAS);
    if(put(lba, ver[lba] + 1))
      return 1;
  }
  dev_zero();
  for(i = 0; i < WL_RAND; i++){
    lba = rnd(WL_LBAS);
    if(put(lba, ver[lba] + 1))
      return 1;
  }
  take(&ph[1], WL_RAND);

  for(i = 0; i < WL_SKEW; i++){
    lba = rnd(10) < 8? rnd(WL_HOT) : WL_HOT + rnd(WL_LBAS - WL_HOT);
    if(put(lba, ver[lba] + 1))
      return 1;
  }
  take(&ph[2], WL_SKEW);

  *bad = WL_LBAS;
  for(lba = 0; lba < WL_LBAS; lba++){
    ftl_read(lba, wbuf);
    if(dev_error())
      return 1;
    wl_data(want, lba, ver[lba]);
    if(memcmp(wbuf, want, FLASH_PAGE) != 0){
      *bad = lba;
      break;
    }
  }
  return 0;
}

// print x right-aligned in w columns
static void
num(uint x, int w)
{
  uint t;

  for(t = x; t >= 10; t /= 10)
    w--;
  while(--w > 0)
    cprintf(" ");
  cprintf("%d", x);
}

static void
row(const char *name, struct phase *p)
{
  uint waf = (uint)((uint64)p->nprog * 10 / p->host);
  uint ds = (uint)(p->us / 100000);              // tenths of a second
  int  n;

  cprintf("      %s", (char*)name);
  for(n = strlen(name); n < 10; n++)
    cprintf(" ");
  num(p->host, 8);
  num(p->nread, 9);
  num(p->nprog, 10);
  num(waf / 10, 4);
  cprintf(".%d", waf % 10);
  num(ds / 10, 7);
  cprintf(".%d s\n", ds % 10);
}

// the line of the result: PASS or FAIL in column 64, as in the lines of the tests
static void
result(int pass)
{
  static const char text[] = "      every block reads back its last write";
  int n;

  cprintf("%s", (char*)text);
  for(n = sizeof text - 1; n < 64; n++)
    cprintf(" ");
  cprintf("%s\n", pass? "PASS" : "FAIL");
}

static struct phase ph[3];        // the result of the last run
static uint bad;                  // the first block that read back wrong, or WL_LBAS
static int  err;                  // 1: the device refused an operation

// Run the workload.  Returns 1 if it passed.
int
ftl_workload_run(void)
{
  bad = 0;
  dev_start();
  err = run(ph, &bad);
  dev_end();
  return !err && bad == WL_LBAS;
}

// Print the table of the last run and its result.
void
ftl_workload_print(void)
{
  cprintf("      blocks 0..%d in order, %d random writes (not counted),\n"
          "      %d random, %d hot/cold (80%% to blocks 0..%d)\n",
          WL_LBAS - 1, WL_WARM, WL_RAND, WL_SKEW, WL_HOT - 1);
  if(err){
    result(0);
    cprintf("        %s\n", (char*)dev_error());
    return;
  }
  cprintf("                  writes    reads  programs   WAF flash time\n");
  row("fill", &ph[0]);
  row("random", &ph[1]);
  row("hot/cold", &ph[2]);
  if(bad < WL_LBAS){
    result(0);
    cprintf("        block %d does not read back its last write\n", bad);
    return;
  }
  result(1);
}
