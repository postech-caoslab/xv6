// policy.c -- the swappolicy() system call and swap_rand().  DO NOT MODIFY.

#include "types.h"
#include "defs.h"
#include "policy.h"

#define RAND_SEED 12345

int swap_policy = POLICY_FIFO;          // week-2 behaviour until it is changed
static uint rstate = RAND_SEED;

// Set the replacement policy.  Returns the previous one, or -1 if p is unknown.
int
swappolicy(int p)
{
  int old = swap_policy;

  if(p < 0 || p >= NPOLICY)
    return -1;
  swap_policy = p;
  rstate = RAND_SEED;                   // the random sequence starts over
  return old;
}

// xorshift32, then 0 .. n-1.
// Called from list_pick(), inside swap_out()'s pushcli: no lock needed (1 CPU).
int
swap_rand(int n)
{
  if(n <= 0)
    return 0;                           // nothing to pick from
  rstate ^= rstate << 13;
  rstate ^= rstate >> 17;
  rstate ^= rstate << 5;
  return rstate % n;
}
