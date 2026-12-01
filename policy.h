// policy.h -- page replacement policies for the post-project quiz.  DO NOT MODIFY.
// The swappolicy() system call sets swap_policy; list_pick() must follow it.

#define POLICY_FIFO   0     // the oldest page (week 2)
#define POLICY_RANDOM 1     // a random page on the use_list (Quiz 2, rule below)
#define POLICY_CLOCK  2     // second chance with PTE_A                  (Quiz 3)
#define NPOLICY       3

extern int swap_policy;

// POLICY_RANDOM, exactly like this (policytest checks the pages it takes):
//   n = the number of pages on the use_list
//   k = swap_rand(n), one call per page picked
//   take the k-th page from the oldest: k = 0 is the oldest (use_list.prev),
//   k = 1 the one before it, ..., k = n-1 the newest (use_list.next)

// A random number k, 0 <= k < n (0 if n <= 0, and then no number is used up).
// The sequence starts over at every swappolicy() call, so one run of a workload
// gives the same numbers every time.
int swap_rand(int n);
