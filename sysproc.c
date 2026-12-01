#include "types.h"
#include "x86.h"
#include "defs.h"
#include "date.h"
#include "param.h"
#include "memlayout.h"
#include "mmu.h"
#include "proc.h"

// Power the machine off: the ACPI PM1a control register on QEMU's
// default 'pc'/'q35' machines, then the older isa-debug port.
long
sys_shutdown(void)
{
  outw(0x604, 0x2000);
  outw(0xB004, 0x2000);
  return -1;  // the emulator ignored us
}

long
sys_fork(void)
{
  return fork();
}

long
sys_exit(void)
{
  exit();
  return 0;  // not reached
}

long
sys_wait(void)
{
  return wait();
}

long
sys_kill(void)
{
  int pid;

  if(argint(0, &pid) < 0)
    return -1;
  return kill(pid);
}

long
sys_getpid(void)
{
  return myproc()->pid;
}

long
sys_sbrk(void)
{
  long addr;
  int n;

  if(argint(0, &n) < 0)
    return -1;
  addr = myproc()->sz;
  if(growproc(n) < 0)
    return -1;
  return addr;
}

long
sys_sleep(void)
{
  int n;
  uint ticks0;

  if(argint(0, &n) < 0)
    return -1;
  acquire(&tickslock);
  ticks0 = ticks;
  while(ticks - ticks0 < n){
    if(myproc()->killed){
      release(&tickslock);
      return -1;
    }
    sleep(&ticks, &tickslock);
  }
  release(&tickslock);
  return 0;
}

// return how many clock tick interrupts have occurred
// since start.
long
sys_uptime(void)
{
  uint xticks;

  acquire(&tickslock);
  xticks = ticks;
  release(&tickslock);
  return xticks;
}

long
sys_swapstat(void)
{
  int *nout, *nin;

  if(argptr(0, (char**)&nout, sizeof(int)) < 0 ||
     argptr(1, (char**)&nin, sizeof(int)) < 0)
    return -1;
  swapstat(nout, nin);
  return 0;
}

long
sys_freemem(void)
{
  return freemem();
}

long
sys_swapslots(void)
{
  return swapslots();
}

long
sys_swappolicy(void)
{
  int p;

  if(argint(0, &p) < 0)
    return -1;
  return swappolicy(p);
}

long
sys_pickcheck(void)
{
  int p;

  if(argint(0, &p) < 0)
    return -1;
  return pickcheck(p);
}
