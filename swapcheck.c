// swapcheck: does swapstat() count exactly the real swaps?  DO NOT MODIFY.
//
// One process at a time, no fork inside a test, so for that process:
//   slots in use (swapslots) = swap-outs - swap-ins          (exactly)
// because a swap-out fills one slot and a swap-in frees one.
//
// 2.5MB (640 pages) with 560 free frames, two sweeps (write, then read):
//   counts > 0, data intact, the equation holds, and enough swap-ins
//   (each sweep over N pages, at most F of them in memory, faults >= N - F times).
// The swap area never fills up here (640 pages, 2,048 slots): every swap-out succeeds.
// A few seconds, even under KVM.

#include "types.h"
#include "stat.h"
#include "user.h"

#define PGSIZE  4096
#define FREE_TARGET 560             // free frames at the start (as in policytest)
#define PINTOP  0x100000            // SWAPMINVA in swap.c: pages below 1MB are never swapped out
#define NPAGES  640                 // 2.5MB: more than the 560 free frames
#define CHUNKPG 128

static char *base;

static int
check(int i)
{
  return *(int*)(base + i*PGSIZE) == (i ^ 0x5A5A5A5A);
}

// The test.  Returns 0 if it passed.
static int
test(void)
{
  int i, f, s0, s1, out0, in0, out1, in1, dout, din, bad = 0;

  f = freemem();
  s0 = swapslots();
  swapstat(&out0, &in0);
  base = sbrk(0);
  for(i = 0; i < NPAGES; i += CHUNKPG)
    if(sbrk(CHUNKPG*PGSIZE) == (char*)-1){
      printf(1, "swapcheck: sbrk failed (is swap working?)\n");
      return 1;
    }
  for(i = 0; i < NPAGES; i++)                     // sweep 1: write
    *(int*)(base + i*PGSIZE) = i ^ 0x5A5A5A5A;
  for(i = 0; i < NPAGES; i++)                     // sweep 2: read
    if(!check(i))
      bad++;
  swapstat(&out1, &in1);
  s1 = swapslots();
  dout = out1 - out0;
  din  = in1 - in0;

  printf(1, "swapcheck: %d pages, %d free frames: swap-out %d, swap-in %d, slots in use %d\n",
         NPAGES, f, dout, din, s1 - s0);
  if(bad){
    printf(1, "swapcheck: FAIL (%d pages lost their data)\n", bad);
    return 1;
  }
  if(dout <= 0 || din <= 0){
    printf(1, "swapcheck: FAIL (counts must not be 0)\n");
    return 1;
  }
  if(s1 - s0 != dout - din){
    printf(1, "swapcheck: FAIL (slots in use %d, but swap-out - swap-in = %d: "
           "a swap counted twice, or not at all)\n", s1 - s0, dout - din);
    return 1;
  }
  if(din < 2 * (NPAGES - f)){
    printf(1, "swapcheck: FAIL (too few swap-ins: at least %d)\n", 2 * (NPAGES - f));
    return 1;
  }
  return 0;
}

static int holdfd[2];               // the helper holds its frames until this pipe is closed

// A helper process takes free frames until exactly FREE_TARGET are left and holds
// them until swapcheck ends (its pages are below 1MB: never swapped out), so the
// output is the same with or without a shell in memory.  Returns the free frames before.
static int
hold_extra(void)
{
  int ready[2], f = -1, n;
  char *top;

  if(pipe(holdfd) < 0 || pipe(ready) < 0)
    return -1;
  if(fork() == 0){
    close(holdfd[1]);
    close(ready[0]);
    f = freemem();
    n = f - FREE_TARGET;
    top = sbrk(0);
    if(n > 0 && top + n * PGSIZE <= (char*)PINTOP)
      sbrk(n * PGSIZE);                 // frames taken now (xv6 sbrk maps at once)
    write(ready[1], &f, sizeof(f));
    read(holdfd[0], &n, 1);             // wait until swapcheck is done
    exit();
  }
  close(holdfd[0]);
  close(ready[1]);
  if(read(ready[0], &f, sizeof(f)) != sizeof(f))
    f = -1;
  close(ready[0]);
  return f;
}

// Run one test in a child process; its memory is freed when it exits.
static int
run(int (*test)(void))
{
  int fd[2], r = 1;

  if(pipe(fd) < 0)
    return 1;
  if(fork() == 0){
    close(fd[0]);
    r = test();
    write(fd[1], &r, sizeof(r));
    exit();
  }
  close(fd[1]);
  if(read(fd[0], &r, sizeof(r)) != sizeof(r))
    r = 1;                                        // the child was killed
  close(fd[0]);
  wait();
  return r;
}

int
main(void)
{
  int fail = 0, f;

  f = hold_extra();
  if(f < FREE_TARGET)
    printf(1, "swapcheck: only %d free frames (need %d): run it alone, from a fresh xv6\n",
           f, FREE_TARGET);
  fail += run(test);
  close(holdfd[1]);                     // the helper exits
  wait();
  printf(1, fail ? "FAIL\n" : "PASS\n");                // the last line: PASS or FAIL only
  exit();
}
