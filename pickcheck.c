// pickcheck.c -- the pickcheck() system call: a functional test of list_pick()
// for Quiz 2 and 3.  DO NOT MODIFY.
//
// pickcheck(policy) gives your list_pick() a small use_list of its own: pages 1..n
// came in in that order (page 1 is the oldest), with PTE_A bits chosen here.  It
// calls list_pick() on the empty list, then until the list is empty, and checks
// which page each call took against the rules on the slides:
//   FIFO    the oldest page
//   RANDOM  the k-th page from the oldest, k = swap_rand(n), one call per pick
//   CLOCK   look at the oldest page: PTE_A = 1: clear PTE_A, make it the newest,
//           look again; PTE_A = 0: take it
// The pages and their page table belong to this test: no process uses them, so no
// CPU sets their PTE_A.  Meanwhile the real pages are taken off the use_list and put
// back afterwards in the same order, with your list_remove() and list_add() (so a
// count of the pages kept by them stays right), and nothing else runs (pushcli).
// Calls that must change nothing come with the test pages: the pages go on the list and
// come off once (as when a process exits), list_add() of a page below SWAPMINVA and
// list_remove() of a frame not on the list.
// Returns the number of cases that went wrong (0: all right).

#include "types.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "mmu.h"
#include "policy.h"

struct page {                   // the same as in swap.c
  pde_t *pgdir;
  uint64 va;
  struct page *prev;
  struct page *next;
};
extern struct page use_list;
pte_t* list_pick(void);
pte_t* walkpgdir(pde_t *pgdir, const void *va, int alloc);

#define MAXN 8
#define TVA  0x40000000UL       // page i is at TVA + (i-1)*PGSIZE: above SWAPMINVA
#define LOWVA 0x1000UL          // below SWAPMINVA (1MB): list_add() must leave it off the list

struct pcase {
  int n;                        // pages 1..n
  int abit[MAXN + 1];           // PTE_A of page i (abit[0] is not used)
  int showbits;
};

static struct pcase fifo_cases[]   = { { 5, { 0, 1, 0, 1, 1, 0 }, 0 } };
static struct pcase random_cases[] = { { 8, { 0, 1, 0, 1, 1, 0, 1, 0, 1 }, 0 } };
static struct pcase clock_cases[]  = { { 6, { 0, 1, 0, 1, 1, 0, 1 }, 1 },
                                       { 4, { 0, 1, 1, 1, 1 }, 1 } };

static pte_t *tpte[MAXN + 1];   // the PTE of page i
static uint64 tpa[MAXN + 1];    // the frame of page i
static struct page *saved[PHYSTOP / PGSIZE];   // the real pages, oldest first

// The pages the rules take, one per pick: want[1..n].  ks: RANDOM's numbers.
static void
expect(int policy, struct pcase *c, int *ks, int *want)
{
  int list[MAXN], abit[MAXN + 1], m, i, j, k, p;

  m = c->n;
  for(i = 0; i < m; i++)
    list[i] = i + 1;            // list[0] is the oldest
  for(i = 1; i <= m; i++)
    abit[i] = c->abit[i];
  for(k = 1; k <= c->n; k++){
    j = 0;
    if(policy == POLICY_RANDOM)
      j = ks[k];
    if(policy == POLICY_CLOCK){
      while(abit[list[0]]){     // a second chance: clear it, make it the newest
        p = list[0];
        abit[p] = 0;
        for(i = 0; i < m - 1; i++)
          list[i] = list[i + 1];
        list[m - 1] = p;
      }
    }
    want[k] = list[j];
    for(i = j; i < m - 1; i++)
      list[i] = list[i + 1];
    m--;
  }
}

static int
label(pte_t *pte, int n)
{
  int i;

  if(pte == 0)
    return 0;
  for(i = 1; i <= n; i++)
    if(pte == tpte[i])
      return i;
  return -1;
}

// Build the pages, let list_pick() take them.  got[0]: on the empty list,
// got[1..n]: one per pick (0: it returned 0, -1: a PTE that is none of the pages).
static uint64
frame_of(struct page *p)
{
  return PTE_ADDR(*walkpgdir(p->pgdir, (void*)p->va, 0));
}

static int
run(struct pcase *c, int *got)
{
  pde_t *pgdir;
  pte_t *lowpte;
  char *mem;
  uint64 lowpa;
  int i, k, m;

  if((pgdir = (pde_t*)kalloc()) == 0)
    return -1;
  memset(pgdir, 0, PGSIZE);
  if((mem = kalloc()) == 0 || (lowpte = walkpgdir(pgdir, (void*)LOWVA, 1)) == 0)
    panic("pickcheck: out of memory");
  memset(mem, 0, PGSIZE);
  lowpa = V2P(mem);             // the page at LOWVA
  *lowpte = lowpa | PTE_P | PTE_W | PTE_U;
  for(i = 1; i <= c->n; i++){
    if((mem = kalloc()) == 0)
      panic("pickcheck: out of memory");
    memset(mem, 0, PGSIZE);
    if((tpte[i] = walkpgdir(pgdir, (void*)(TVA + (i - 1)*PGSIZE), 1)) == 0)
      panic("pickcheck: out of memory");
    tpa[i] = V2P(mem);
    *tpte[i] = tpa[i] | PTE_P | PTE_W | PTE_U | (c->abit[i] ? PTE_A : 0);
  }

  pushcli();                    // nothing else runs until the real pages are back
  for(m = 0; use_list.prev != &use_list && m < NELEM(saved); m++){
    saved[m] = use_list.prev;   // the oldest real page: take it off
    list_remove(frame_of(saved[m]));
  }
  got[0] = label(list_pick(), c->n);
  for(i = 1; i <= c->n; i++)    // on and off once (as when a process exits): changes nothing
    list_add(pgdir, TVA + (i - 1)*PGSIZE);
  for(i = 1; i <= c->n; i++)
    list_remove(tpa[i]);
  for(i = 1; i <= c->n; i++)
    list_add(pgdir, TVA + (i - 1)*PGSIZE);
  list_add(pgdir, LOWVA);       // below SWAPMINVA: must not go on the list
  list_remove(lowpa);           // not on the list: must change nothing
  for(k = 1; k <= c->n; k++)
    got[k] = label(list_pick(), c->n);
  for(i = 1; i <= c->n; i++)
    list_remove(tpa[i]);        // whatever is left
  list_remove(lowpa);
  for(i = 0; i < m; i++)        // the real pages back, oldest first: the same order as before
    list_add(saved[i]->pgdir, saved[i]->va);
  popcli();

  for(i = 1; i <= c->n; i++)    // as built, whatever list_pick() did to the PTEs
    *tpte[i] = tpa[i] | PTE_P | PTE_W | PTE_U;
  freevm(pgdir, TVA + c->n*PGSIZE);
  return 0;
}

static void
show(char *what, int *a, int n)
{
  int k;

  cprintf("    %s", what);
  for(k = 1; k <= n; k++){
    if(a[k] > 0)
      cprintf(" %d", a[k]);
    else if(a[k] == 0)
      cprintf(" -");            // list_pick() returned 0
    else
      cprintf(" ?");            // not one of the pages
  }
  cprintf("\n");
}

int
pickcheck(int policy)
{
  struct pcase *c;
  int ncase, old, i, k, bad, ok;
  int ks[MAXN + 1], want[MAXN + 1], got[MAXN + 1];

  if(policy == POLICY_FIFO){
    c = fifo_cases; ncase = NELEM(fifo_cases);
  } else if(policy == POLICY_RANDOM){
    c = random_cases; ncase = NELEM(random_cases);
  } else if(policy == POLICY_CLOCK){
    c = clock_cases; ncase = NELEM(clock_cases);
  } else
    return -1;

  old = swappolicy(policy);
  bad = 0;
  for(i = 0; i < ncase; i++, c++){
    if(policy == POLICY_RANDOM){
      swappolicy(policy);       // the numbers start over ...
      for(k = 1; k <= c->n; k++)
        ks[k] = swap_rand(c->n - k + 1);
    }
    swappolicy(policy);         // ... and start over again for list_pick()
    expect(policy, c, ks, want);
    if(run(c, got) < 0){
      cprintf("  pickcheck: out of memory\n");
      bad++;
      continue;
    }
    cprintf("  list_pick(), %d pages (1 = the oldest)", c->n);
    if(c->showbits){
      cprintf(", PTE_A");
      for(k = 1; k <= c->n; k++)
        cprintf(" %d", c->abit[k]);
    }
    cprintf(":\n");
    show("expected:", want, c->n);
    show("yours   :", got, c->n);
    ok = 1;
    for(k = 1; k <= c->n; k++)
      if(got[k] != want[k])
        ok = 0;
    if(got[0] != 0){
      cprintf("    on an empty use_list, list_pick() must return 0\n");
      ok = 0;
    }
    if(!ok && policy == POLICY_RANDOM)
      cprintf("    rule: n = pages on the use_list, k = swap_rand(n), the k-th from the oldest\n");
    if(!ok && policy == POLICY_CLOCK)
      cprintf("    rule: look at the oldest; A = 1: clear, make it newest; A = 0: take it\n");
    if(!ok)
      bad++;
  }
  swappolicy(old);
  return bad;
}
