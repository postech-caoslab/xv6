// FTL statistics, filled in by the ftlstat() system call (ftl_kit.c).
// Shared by the kernel and user programs.  All counts start at boot.
struct ftlstat {
  uint host_writes;  // blocks written to the FTL (file system and ftlwrite)
  uint host_reads;   // blocks read from the FTL (file system and ftlread)
  uint programs;     // flash pages programmed (host writes + GC copies)
  uint reads;        // flash pages read
  uint erases;       // erase blocks erased
  uint free_blks;    // erase blocks in the free queue now
  uint hash;         // hash of the sequence of programs and erases
  char policy[8];    // GC victim policy: "fifo", "greedy" or "simple"
};
