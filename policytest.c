// policytest2, policytest3: check Quiz 2 and Quiz 3.  DO NOT MODIFY.
//
//   usage: policytest2         Quiz 2: RANDOM   (no arguments: the judge runs init=policytest2)
//          policytest3         Quiz 3: CLOCK    (init=policytest3)
//          policytest2 all     every policy on both workloads (the table on the slides; not graded)
// The Makefile builds this file twice, with QUIZ=2 and QUIZ=3.  The last line is PASS or FAIL.
//
// A quiz passes when both checks pass:
//   1. list_pick() on a small use_list of the test's own (pickcheck(), in the kernel):
//      each call must take exactly the page the rule takes
//   2. one workload (Quiz 2: Sequential, Quiz 3: Zipfian): the swap-outs and swap-ins,
//      counted by your Quiz 1, must be under the limit below.
// Our answer gives the same numbers on every machine (one CPU, the same seed, the
// random numbers start over at every swappolicy(), the free memory is fixed before
// the runs), well under the limits.  Each quiz takes a few seconds.
//
// Each run is a fresh child process, so the counts of one run do not leak into
// the next.  A page with wrong data (wl: CORRUPT) fails the run.
//
// Before the runs, a helper process takes free frames until exactly FREE_TARGET are
// left and holds them until policytest ends (its pages are below 1MB, which is never
// swapped out).  So every run starts from the same free memory, with or without a
// shell or other programs in memory, and gives the same numbers.

#include "types.h"
#include "stat.h"
#include "user.h"
#include "wl.h"
#include "policy.h"

#define SEED 12345
#define FREE_TARGET 560     // free frames at the start of every run
#define PINTOP 0x100000     // SWAPMINVA in swap.c: pages below 1MB are never swapped out
#define LIMIT_RANDOM 700    // Sequential.  Our answer 568, FIFO 842
#define LIMIT_CLOCK  250    // Zipfian.     Our answer 189, FIFO 308

// The workloads: 1 Sequential, 2 Zipfian.  Each quiz runs one of them, and both the swap-outs
// and the swap-ins must be under the limit: Random must beat FIFO on Sequential, Clock must
// beat FIFO on Zipfian (policytest2 all shows every policy on both).
static char *wname[] = { "", "Sequential", "Zipfian" };
static int qmode[NPOLICY]  = { 0, 1, 2 };        // RANDOM: Sequential, CLOCK: Zipfian
static int maxswaps[NPOLICY] = { 0, LIMIT_RANDOM, LIMIT_CLOCK };

static char *pname[] = { "FIFO", "RANDOM", "CLOCK" };
static int holdfd[2];       // the helper holds its frames until this pipe is closed

// Leave exactly FREE_TARGET free frames.  Returns the free frames seen before.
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
    read(holdfd[0], &n, 1);             // wait until policytest is done
    exit();
  }
  close(holdfd[0]);
  close(ready[1]);
  if(read(ready[0], &f, sizeof(f)) != sizeof(f))
    f = -1;
  close(ready[0]);
  return f;
}

// One workload under one policy, in a child: c[0] = swap-outs, c[1] = swap-ins.
// Returns 0, or -1 if the run failed (crash, wrong data).
static int
run(int policy, int mode, int *c)
{
  int fd[2], r[2], in, out;

  if(pipe(fd) < 0)
    return -1;
  if(fork() == 0){
    close(fd[0]);
    verbose = 0;
    swappolicy(policy);
    if(wl_run(mode, SEED, &in, &out) == 0){
      r[0] = out;
      r[1] = in;
      write(fd[1], r, sizeof(r));
    }
    exit();
  }
  close(fd[1]);
  if(read(fd[0], r, sizeof(r)) != sizeof(r)){
    r[0] = -1;
    r[1] = -1;
  }
  close(fd[0]);
  wait();
  c[0] = r[0];
  c[1] = r[1];
  return r[0] < 0 ? -1 : 0;
}

static void
pad(int n)
{
  while(n-- > 0)
    printf(1, " ");
}

static int
ndigit(int x)
{
  int n = 1;

  if(x < 0)
    return 2;
  while(x >= 10){
    x /= 10;
    n++;
  }
  return n;
}

// "1684/1684", padded to a column of width 16 unless it is the last column
static void
outin(int *c, int last)
{
  if(c[0] < 0){
    printf(1, last ? "crashed" : "crashed         ");
    return;
  }
  printf(1, "%d/%d", c[0], c[1]);
  if(!last)
    pad(16 - ndigit(c[0]) - 1 - ndigit(c[1]));
}

// policytest2 all: every policy on both workloads (not graded)
static void
table(void)
{
  int p, m, c[2];

  printf(1, "policytest: swap-outs/swap-ins of each policy\n");
  printf(1, "  policy  Sequential      Zipfian\n");
  for(p = 0; p < NPOLICY; p++){
    printf(1, "  %s", pname[p]);
    pad(8 - strlen(pname[p]));
    for(m = 1; m <= 2; m++){
      run(p, m, c);
      outin(c, m == 2);
    }
    printf(1, "\n");
  }
}

// Quiz 2 (p = 1) or Quiz 3 (p = 2).  Returns 1 if it passes.
static int
quiz(int p)
{
  int bad, c[2] = { 0, 0 }, ran = 0, crashed = 0, under = 1, m = qmode[p];

  printf(1, "Quiz %d (%s)\n", p + 1, pname[p]);
  bad = pickcheck(p);
  if(bad == 0){
    ran = 1;
    crashed = run(p, m, c) < 0;
    under = c[0] < maxswaps[p] && c[1] < maxswaps[p];
    printf(1, "  %s workload: ", wname[m]);
    if(crashed)
      printf(1, "crashed");
    else
      printf(1, "swap-outs %d, swap-ins %d", c[0], c[1]);
    printf(1, "  (must be < %d)%s\n", maxswaps[p], crashed || under ? "" : "  <- over the limit");
  }
  if(bad != 0)
    printf(1, "  Quiz %d (%s): FAIL (list_pick() did not take the pages above)\n", p + 1, pname[p]);
  else if(ran && crashed)
    printf(1, "  Quiz %d (%s): FAIL (the run crashed or lost data)\n", p + 1, pname[p]);
  else if(c[0] == 0 || c[1] == 0)
    printf(1, "  Quiz %d (%s): FAIL (the counts are 0: do Quiz 1 first)\n", p + 1, pname[p]);
  else if(!under)
    printf(1, "  Quiz %d (%s): FAIL (more swaps than the limit)\n", p + 1, pname[p]);
  else
    return 1;
  return 0;
}

#ifndef QUIZ
#define QUIZ 2
#endif

int
main(int argc, char *argv[])
{
  int q = QUIZ, old, f, pass = 0;

  if(argc > 1)
    q = strcmp(argv[1], "all") == 0 ? 1 : atoi(argv[1]);
  if(q < 1 || q > 3){
    printf(1, "usage: policytest%d [all]\n", QUIZ);
    exit();
  }
  if(swappolicy(NPOLICY) != -1 || (old = swappolicy(0)) < 0 || swappolicy(old) != 0){
    printf(1, "policytest: swappolicy() does not work\n");
    exit();
  }

  f = hold_extra();
  if(f < FREE_TARGET)
    printf(1, "policytest: only %d free frames (need %d): run it alone, from a fresh xv6\n",
           f, FREE_TARGET);
  if(q == 1)
    table();
  else
    pass = quiz(q == 2 ? POLICY_RANDOM : POLICY_CLOCK);
  swappolicy(old);
  close(holdfd[1]);                     // the helper exits
  wait();
  if(q != 1)
    printf(1, pass ? "PASS\n" : "FAIL\n");  // the last line: PASS or FAIL only
  exit();
}
