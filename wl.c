// wl: run one memory workload and print its swap counts.  DO NOT MODIFY.
//
//   usage: wl <mode> <seed> [policy]
//     mode   1: sequential   2: Zipfian (hot/cold pages)
//     policy 0: FIFO  1: RANDOM  2: CLOCK   (default: keep the current one)

#include "types.h"
#include "stat.h"
#include "user.h"
#include "wl.h"

static char *pname[] = { "FIFO", "RANDOM", "CLOCK" };

int
main(int argc, char *argv[])
{
  int mode, policy, in, out;

  if(argc < 3){
    printf(1, "usage: wl <mode 1|2> <seed> [policy 0-2]\n");
    exit();
  }
  mode = atoi(argv[1]);
  if(mode != 1 && mode != 2){
    printf(1, "wl: bad mode\n");
    exit();
  }
  if(argc >= 4 && swappolicy(atoi(argv[3])) < 0){
    printf(1, "wl: bad policy\n");
    exit();
  }
  policy = swappolicy(0);                  // read the current policy ...
  swappolicy(policy);                      // ... and put it back
  printf(1, "wl: mode %d seed %s policy %s start\n", mode, argv[2], pname[policy]);
  if(wl_run(mode, atoi(argv[2]), &in, &out) < 0){
    printf(1, "wl: sbrk failed\n");
    exit();
  }
  printf(1, "wl: DONE mode=%d policy=%s checksum=%x  swap-in=%d swap-out=%d\n",
         mode, pname[policy], checksum, in, out);
  exit();
}
