// wearstat -- print the erase counts of the erase blocks: the smallest, the
// largest, the average and how many were never erased (the system call
// ftlwear(): the kernel's ftl_wearstat(), the post quiz's Q1, prints them).

#include "types.h"
#include "user.h"

int
main(void)
{
  if(ftlwear() < 0)
    printf(2, "wearstat: ftlwear failed\n");
  exit();
}
