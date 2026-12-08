// init: The initial user-level program

#include "types.h"
#include "stat.h"
#include "user.h"
#include "fcntl.h"

char *shargv[] = { "sh", 0 };
char initline[128];
char *initargv[16];

// /initrc, if it exists and is non-empty, holds a command to run once
// instead of the shell: a program and its arguments, separated by spaces
// ("init" itself is taken by this binary, so the file is called initrc).
// Splits it into initargv[]; returns the number of words.
int
readinitrc(void)
{
  int fd, n, i, argc;

  if((fd = open("initrc", O_RDONLY)) < 0)
    return 0;
  n = read(fd, initline, sizeof(initline) - 1);
  close(fd);
  if(n <= 0)
    return 0;
  initline[n] = 0;

  argc = 0;
  for(i = 0; initline[i] && argc < 15; ){
    while(initline[i] == ' ' || initline[i] == '\t' || initline[i] == '\n' || initline[i] == '\r')
      initline[i++] = 0;
    if(initline[i] == 0)
      break;
    initargv[argc++] = &initline[i];
    while(initline[i] && initline[i] != ' ' && initline[i] != '\t' &&
          initline[i] != '\n' && initline[i] != '\r')
      i++;
  }
  initargv[argc] = 0;
  return argc;
}

// Run the command once, wait for it, then power the machine off.
void
runinit(char **argv)
{
  char *prog = argv[0];
  int pid, wpid;

  printf(1, "init: starting %s\n", prog);
  pid = fork();
  if(pid < 0){
    printf(1, "init: fork failed\n");
    exit();
  }
  if(pid == 0){
    exec(prog, argv);
    printf(1, "init: exec %s failed\n", prog);
    exit();
  }
  while((wpid=wait()) >= 0 && wpid != pid)
    ;
  printf(1, "init: %s finished, powering off\n", prog);
  shutdown();
  printf(1, "init: shutdown failed\n");
}

int
main(void)
{
  int pid, wpid;

  if(open("console", O_RDWR) < 0){
    mknod("console", 1, 1);
    open("console", O_RDWR);
  }
  dup(0);  // stdout
  dup(0);  // stderr

  if(readinitrc() > 0)
    runinit(initargv);

  for(;;){
    printf(1, "init: starting sh\n");
    pid = fork();
    if(pid < 0){
      printf(1, "init: fork failed\n");
      exit();
    }
    if(pid == 0){
      exec("sh", shargv);
      printf(1, "init: exec sh failed\n");
      exit();
    }
    while((wpid=wait()) >= 0 && wpid != pid)
      printf(1, "zombie!\n");
  }
}
