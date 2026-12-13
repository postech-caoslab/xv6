// logtest -- the workloads of make logtest1 and logtest2.  DO NOT MODIFY.
//
//   logtest <workload> <policy>
//       One workload (make logtest1 and logtest2 run each one right after a
//       fresh boot).  Workloads:
//         test1-seq   write 6,000 LBAs, then the first 2,000 again (no GC)
//         test1-rand  write 4,000 LBAs, then 6,000 random overwrites (no GC)
//         hotcold     write 13,100 cold + 200 hot LBAs, then 30,000 random
//                     overwrites of the hot ones
//         random      write 8,000 LBAs, then 30,000 random overwrites
//         small-random  for the small device (make GEOM=small): write
//                     1,400 LBAs, then 6,000 random overwrites
//
// <policy> is fifo or greedy.  The LBAs are NINIT, NINIT+1, ...: blocks the
// file system has not used right after boot, written and read directly
// with ftlwrite() / ftlread().  The same arguments always give the same
// writes.  At the end every LBA is read back and checked (and one LBA that
// was never written, which must read as zeros), and the FTL state is
// checked (ftlcheck).  The numbers of the measured part (the overwrites)
// are printed.  A dot is printed every 1,000 writes, to show that the run
// goes on.

#include "types.h"
#include "stat.h"
#include "user.h"
#include "param.h"
#include "fs.h"
#include "ftlstat.h"

#define BASE   NINIT
#define MAXW   (FSSIZE - NINIT)

struct workload {
  char *name;
  int w;          // LBAs written first: BASE .. BASE+w-1
  int n;          // then n overwrites ...
  int seq;        // ... in order (1) or at random (0) ...
  int lo, range;  // ... of LBAs BASE+lo .. BASE+lo+range-1
  uint seed;
};

static struct workload graded[] = {
  { "test1-seq",  6000,  2000, 1,     0, 2000,  0 },
  { "test1-rand", 4000,  6000, 0,     0, 4000, 11 },
  { "hotcold",   13300, 30000, 0, 13100,  200, 22 },
  { "random",     8000, 30000, 0,     0, 8000, 33 },
  { "small-random", 1400, 6000, 0,     0, 1400, 55 },
  { "small-hotcold", 1400, 10000, 0, 1300,  100, 66 },
};

static ushort ver[MAXW];
static char buf[BSIZE], rbuf[BSIZE];
static uint rng, seqhash;
static int nwritten;

static uint
rnd(void)
{
  rng = rng * 1103515245 + 12345;
  return rng >> 8;
}

static void
fill(int lba, int v)
{
  int i;

  for(i = 0; i < BSIZE; i++)
    buf[i] = lba * 31 + v * 7 + i;
}

static void
write1(int lba)
{
  ver[lba - BASE]++;
  fill(lba, ver[lba - BASE]);
  if(ftlwrite(lba, buf) < 0){
    printf(1, "logtest: ftlwrite(%d) failed\n", lba);
    exit();
  }
  seqhash = (seqhash ^ lba) * 16777619;
  if(++nwritten % 1000 == 0)      // progress: make logtest1/2 stop a run that prints nothing for 60 s
    printf(1, ".");
}

static int
same(void)
{
  int i;

  for(i = 0; i < BSIZE; i++)
    if(buf[i] != rbuf[i])
      return 0;
  return 1;
}

static void
printx100(int x)
{
  printf(1, "%d.", x / 100);
  if(x % 100 < 10)
    printf(1, "0");
  printf(1, "%d", x % 100);
}

static void
usage(void)
{
  printf(1, "usage: logtest test1-seq|test1-rand|hotcold|random|small-random|small-hotcold fifo|greedy [wear]\n");
  exit();
}

int
main(int argc, char *argv[])
{
  struct workload *wl;
  struct ftlstat a, b;
  char *policy;
  int i, k, bad, nchk, h, p, wear;

  if(argc >= 3){
    wl = 0;
    for(i = 0; i < sizeof(graded) / sizeof(graded[0]); i++)
      if(strcmp(argv[1], graded[i].name) == 0)
        wl = &graded[i];
    if(wl == 0)
      usage();
    if(wl->w >= MAXW){            // one LBA must be left that is never written
      printf(1, "logtest: %s needs a larger device (at most %d LBAs here)\n", wl->name, MAXW);
      exit();
    }
    policy = argv[2];
    wear = argc >= 4 && strcmp(argv[3], "wear") == 0;
  } else
    usage();
  if(ftlpolicy(policy) < 0)
    usage();

  printf(1, "LOGTEST %s %s: write %d LBAs (%d..%d), then %d %s overwrites of LBAs %d..%d\n",
         wl->name, policy, wl->w, BASE, BASE + wl->w - 1, wl->n, wl->seq ? "sequential" : "random",
         BASE + wl->lo, BASE + wl->lo + wl->range - 1);
  rng = wl->seed;
  seqhash = 2166136261U;

  for(i = 0; i < wl->w; i++)
    write1(BASE + i);
  ftlstat(&a);
  for(i = 0; i < wl->n; i++){
    if(wl->seq)
      k = i % wl->range;
    else
      k = rnd() % wl->range;
    write1(BASE + wl->lo + k);
  }
  ftlstat(&b);

  printf(1, "\nSEQHASH %x\n", seqhash);
  printf(1, "FTLSTAT host %d programs %d erases %d free %d hash %x policy %s\n",
         b.host_writes, b.programs, b.erases, b.free_blks, b.hash, b.policy);
  h = b.host_writes - a.host_writes;
  p = b.programs - a.programs;
  printf(1, "WAF ");
  printx100(h ? (int)((uint)p * 100 / h) : 100);
  printf(1, " (measured part: %d host writes, %d programs, %d erases)\n", h, p, b.erases - a.erases);
  if(wear)
    ftlwear();

  bad = 0;
  for(i = 0; i < wl->w; i++){
    fill(BASE + i, ver[i]);
    if(ftlread(BASE + i, rbuf) < 0 || !same())
      bad++;
  }
  memset(buf, 0, BSIZE);         // an LBA that was never written reads as zeros
  if(ftlread(BASE + wl->w, rbuf) < 0 || !same())
    bad++;
  nchk = ftlcheck();
  printf(1, "logtest: data %s (%d LBAs read back and 1 never written, %d wrong), ftlcheck %d problems\n",
         bad == 0 ? "OK" : "WRONG", wl->w, bad, nchk);
  exit();
}
