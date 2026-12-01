// wl.h -- the memory workloads of the post-project quiz.  DO NOT MODIFY.
// Used by wl.c and policytest.c.
//
//   mode 1: sequential         pages p, p+1, p+2, ... around the first 672 pages
//   mode 2: Zipfian            hot/cold: 256 hot pages get 90% of the touches
//
// Every page holds a pattern keyed by (seed, page, version); a read checks the
// whole page, so a page that comes back from swap with wrong data is caught.
//
// The page to touch next is chosen without a branch, so the CPU never runs ahead on a
// wrong guess and touches another page: its PTE_A would be set without a real touch,
// and Clock's numbers could then depend on the CPU.

#define PGSIZE   4096
#define WORDS    (PGSIZE/4)
#define NPAGES   832            // 3.25MB heap: more than fits (policytest leaves 560 free frames)
#define NHOT     256            // mode 2: hot pages
#define SEQPAGES 672            // mode 1 loops over the first SEQPAGES pages (2.6MB)
#define HOTPCT   90             // mode 2: % of the touches that go to a hot page
#define SEQOPS   (2*SEQPAGES)   // measured touches, mode 1: exactly two rounds (each touch can swap)
#define ZIPFOPS  (4*SEQPAGES)   // measured touches, mode 2 (few swaps: the hot pages stay in)
#define WARMUP   SEQPAGES       // unmeasured touches first, with the same pattern

static char *base;
static ushort ver[NPAGES];      // per-page write version (0 = untouched)
static ushort perm[NPAGES];     // seed-derived page permutation
static uint rstate, seed0;
static uint checksum;
static int nreads, nwrites, ops;
static int verbose = 1;
static int limit;               // touches to do in this phase

static uint
rnd(void)
{
  rstate ^= rstate << 13;
  rstate ^= rstate >> 17;
  rstate ^= rstate << 5;
  return rstate;
}

static uint
pagehash(uint page, uint v)
{
  uint h = seed0 ^ (page * 0x85EBCA6Bu);
  h = (h ^ (h >> 13)) * 0xC2B2AE35u;
  h ^= v * 0x27D4EB2Fu;
  return h ^ (h >> 16);
}

static void
wpage(uint p)
{
  uint *w = (uint*)(base + p*PGSIZE);
  uint h, j;

  if(++ver[p] == 0)             // version 0 is reserved for "untouched"
    ver[p] = 1;
  h = pagehash(p, ver[p]);
  for(j = 0; j < WORDS; j++)
    w[j] = h ^ (j * 0x9E3779B9u);
  checksum = checksum*31 + h;
  nwrites++;
}

static void
rpage(uint p)
{
  uint *w = (uint*)(base + p*PGSIZE);
  uint h, j, expect;

  h = ver[p] ? pagehash(p, ver[p]) : 0;
  for(j = 0; j < WORDS; j++){
    expect = ver[p] ? (h ^ (j * 0x9E3779B9u)) : 0;
    if(w[j] != expect){
      printf(1, "wl: CORRUPT page %d word %d\n", p, j);
      exit();
    }
  }
  checksum = checksum*31 + (h ^ 0xABCD);
  nreads++;
}

static void
touch(uint p)
{
  if(p >= NPAGES)
    p %= NPAGES;
  if(rnd() & 1)
    wpage(p);
  else
    rpage(p);
  ops++;
  if(verbose && ops % 4096 == 0)
    printf(1, "wl: %d/%d\n", ops, limit);
}

// mode 1: cyclic sweep upward (page p, p+1, p+2, ...), origin random.
// The page about to be reused soonest is exactly the oldest one.
static void
wl_sweep(void)
{
  uint p;

  p = rnd() % SEQPAGES;
  rnd();                        // (kept: the old direction draw)
  while(ops < limit){
    touch(p);
    p = (p + 1) % SEQPAGES;     // no branch on the next page
  }
}

// mode 2: Zipfian (hot/cold).  256 hot pages get 90% of the touches; the other 576 pages
// are touched now and then.  The hot pages fit in memory, so a policy that
// keeps the hot set keeps all of it.
static void
wl_hotset(void)
{
  uint hot, r, a, b;

  while(ops < limit){
    hot = rnd() % 100 < HOTPCT;
    r = rnd();
    a = perm[r % NHOT];                         // a hot page
    b = perm[NHOT + r % (NPAGES - NHOT)];       // a cold page
    touch((a & -hot) | (b & (hot - 1)));        // hot ? a : b, without a branch
  }
}

// Run one workload in this process (call it once per process: the heap is not freed).
// Sets *in / *out to the swap-ins / swap-outs of the measured part.
// Returns 0, or -1 if the heap cannot be allocated.
static int
wl_run(int mode, uint seed, int *in, int *out)
{
  int i, in0, out0, in1, out1;
  uint j, t;

  seed0 = seed;
  rstate = seed | 1;
  base = sbrk(0);
  for(i = 0; i < NPAGES; i += 256)
    if(sbrk(256*PGSIZE) == (char*)-1)
      return -1;
  for(j = 0; j < NPAGES; j++)
    perm[j] = j;
  for(j = NPAGES-1; j > 0; j--){
    ushort tmp;
    t = rnd() % (j+1);
    tmp = perm[j]; perm[j] = perm[t]; perm[t] = tmp;
  }

  // Warm-up (not measured): write every page once, then run the same pattern
  // for a while, so every policy starts the measurement from its own steady state.
  for(j = 0; j < NPAGES; j++)
    wpage(j);
  ops = 0; limit = WARMUP;
  if(mode == 1)
    wl_sweep();
  else
    wl_hotset();

  swapstat(&out0, &in0);
  ops = 0; nreads = 0; nwrites = 0; checksum = 0; limit = mode == 1 ? SEQOPS : ZIPFOPS;
  if(mode == 1)
    wl_sweep();
  else
    wl_hotset();

  swapstat(&out1, &in1);
  *in  = in1 - in0;
  *out = out1 - out0;
  return 0;
}
