// ftlcheck.c -- runs the tests (ftlcases_direct.c) in the kernel.  DO NOT MODIFY.
//
//   make dmtest1 .. make dmtest4   one quiz, at boot (what the judge runs)
//   make dmtest                    all quizzes
// Quiz 4 has no code of its own: it is the workload (ftlwork.c) on Quiz 1-3.
// The last line is PASS or FAIL.
//
// The tests call ftl_direct.c on the test device, never on the disk of the
// file system.  A function that never returns cannot be stopped: quit QEMU
// (Ctrl-A, then x).

#include "types.h"
#include "defs.h"
#include "param.h"
#include "x86.h"
#include "ftlcheck.h"

struct sim sim;

static char out[4096];                      // message and details of a test
static int  outn;

// make dmtest1 .. dmtest4, make dmtest: main() calls this before the first process
// (no file system, no FTL on/off), then QEMU powers off.
void
ftltest_boot(int quiz)
{
  idtinit();                                // a fault in the quiz code must reach panic()
  ftlcheck(quiz);
  outw(0x604, 0x2000);                      // power off QEMU
  outw(0xB004, 0x2000);
  for(;;)
    ;
}

// ---------------------------------------------------------------- text

#define PUT(ch) do { if(n < size - 1) buf[n] = (ch); n++; } while(0)

int
kvsnprintf(char *buf, int size, const char *fmt, __builtin_va_list ap)
{
  static const char digits[] = "0123456789abcdef";
  char  num[24];
  const char *s;
  int   n = 0, left, width, len, i, neg;
  uint  x, base;

  for(; *fmt; fmt++){
    if(*fmt != '%'){
      PUT(*fmt);
      continue;
    }
    fmt++;
    left = width = 0;
    if(*fmt == '-'){
      left = 1;
      fmt++;
    }
    if(*fmt == '*'){
      width = __builtin_va_arg(ap, int);
      fmt++;
    } else
      for(; *fmt >= '0' && *fmt <= '9'; fmt++)
        width = width * 10 + (*fmt - '0');
    s = num;
    len = 0;
    switch(*fmt){
    case 'd': case 'u': case 'x':
      neg = 0;
      base = *fmt == 'x'? 16 : 10;
      if(*fmt == 'd'){
        i = __builtin_va_arg(ap, int);
        neg = i < 0;
        x = neg? -(uint)i : (uint)i;
      } else
        x = __builtin_va_arg(ap, uint);
      i = sizeof num;
      do {
        num[--i] = digits[x % base];
        x /= base;
      } while(x);
      if(neg)
        num[--i] = '-';
      s = num + i;
      len = (int)sizeof num - i;
      break;
    case 's':
      if((s = __builtin_va_arg(ap, const char*)) == 0)
        s = "(null)";
      len = strlen(s);
      break;
    case 'c':
      num[0] = (char)__builtin_va_arg(ap, int);
      len = 1;
      break;
    case '%':
      num[0] = '%';
      len = 1;
      break;
    default:                                // unknown: print it as it is
      num[0] = '%';
      num[1] = *fmt;
      len = *fmt? 2 : 1;
      if(*fmt == 0)
        fmt--;
      break;
    }
    for(i = len; !left && i < width; i++)
      PUT(' ');
    for(i = 0; i < len; i++)
      PUT(s[i]);
    for(i = len; left && i < width; i++)
      PUT(' ');
  }
  if(size > 0)
    buf[n < size? n : size - 1] = 0;
  return n;
}

int
ksnprintf(char *buf, int size, const char *fmt, ...)
{
  __builtin_va_list ap;
  int n;

  __builtin_va_start(ap, fmt);
  n = kvsnprintf(buf, size, fmt, ap);
  __builtin_va_end(ap);
  return n;
}

static void
vsay(const char *fmt, __builtin_va_list ap)
{
  if(outn >= (int)sizeof out)
    return;
  outn += kvsnprintf(out + outn, sizeof out - outn, fmt, ap);
  if(outn > (int)sizeof out)
    outn = sizeof out;
}

void
say(const char *fmt, ...)
{
  __builtin_va_list ap;

  __builtin_va_start(ap, fmt);
  vsay(fmt, ap);
  __builtin_va_end(ap);
}

void
sim_vfail(const char *fmt, __builtin_va_list ap)
{
  static char msg[512];

  if(sim.error)                      // keep the first error
    return;
  kvsnprintf(msg, sizeof msg, fmt, ap);
  sim.error = msg;
}

void
sim_fail(const char *fmt, ...)
{
  __builtin_va_list ap;

  __builtin_va_start(ap, fmt);
  sim_vfail(fmt, ap);
  __builtin_va_end(ap);
}

// ---------------------------------------------------------------- test support

#define MAGIC0 'F'
#define MAGIC1 'T'
#define MAGIC2 'L'
#define MAGIC3 '!'

static void
put32(uchar *p, uint x)
{
  p[0] = x & 0xff; p[1] = (x >> 8) & 0xff; p[2] = (x >> 16) & 0xff; p[3] = x >> 24;
}

static uint
get32(const uchar *p)
{
  return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint)p[3] << 24);
}

// the data of block lba, version ver: a header, then a pattern
void
sim_data(uchar *buf, uint lba, uint ver)
{
  int k;

  buf[0] = MAGIC0; buf[1] = MAGIC1; buf[2] = MAGIC2; buf[3] = MAGIC3;
  put32(buf + 4, lba);
  put32(buf + 8, ver);
  for(k = 12; k < FLASH_PAGE; k++)
    buf[k] = (uchar)(lba * 31 + ver * 17 + k);
}

void
sim_reset(void)
{
  memset(&sim, 0, sizeof sim);
  tdev_reset();
  memset(valid, 0xFF, sizeof valid);         // every int -1: PG_ERASED
  memset(page_buf, 0, sizeof page_buf);
  memset(buf_flag, 0, sizeof buf_flag);
}

void
sim_counts(void)
{
  sim.nevent = sim.nread = sim.nprog = 0;
  sim.us = 0;
}

void
sim_put(uint ppn, uint ver)
{
  static uchar data[FLASH_PAGE];

  sim_data(data, ppn, ver);
  if(tdev_put(ppn, data) < 0)
    panic("sim_put");
}

void
sim_fill(uint first, uint n)
{
  uint p;

  for(p = first; p < first + n; p++)
    sim_put(p, 0);
}

void
sim_setvalid(void)
{
  uint p;

  for(p = 0; p < FLASH_NPAGES; p++)
    valid[p] = tdev_programmed(p)? PG_VALID : PG_ERASED;
}

int
sim_programmed(uint ppn)
{
  return tdev_programmed(ppn);
}

int
sim_holds(uint ppn, uint lba, uint ver)
{
  static uchar want[FLASH_PAGE];
  const uchar *have = tdev_data(ppn);

  if(have == 0)
    return 0;
  sim_data(want, lba, ver);
  return memcmp(have, want, FLASH_PAGE) == 0;
}

// what a page of data is, in words
const char*
sim_what(const uchar *buf)
{
  static char ring[4][96];
  static int  next;
  char *s = ring[next++ % 4];
  static uchar want[FLASH_PAGE];
  uint  lba, ver;
  int   k, ff = 1, zero = 1;

  for(k = 0; k < FLASH_PAGE; k++){
    if(buf[k] != FLASH_ERASED)
      ff = 0;
    if(buf[k] != 0)
      zero = 0;
  }
  if(ff)
    return "0xFF bytes";
  if(zero)
    return "zeros";
  if(buf[0] == MAGIC0 && buf[1] == MAGIC1 && buf[2] == MAGIC2 && buf[3] == MAGIC3){
    lba = get32(buf + 4);
    ver = get32(buf + 8);
    sim_data(want, lba, ver);
    if(memcmp(buf, want, FLASH_PAGE) == 0){
      ksnprintf(s, 96, "the %sdata of page %u", ver? "new " : "", lba);
      return s;
    }
  }
  return "other data";
}

// 0 if valid[] agrees with the device: PG_VALID for a page that holds data,
// PG_ERASED for an erased page.
const char*
sim_check(void)
{
  static char msg[200];
  uint p;
  int  prog;

  for(p = 0; p < FLASH_NPAGES; p++){
    prog = tdev_programmed(p);
    if(valid[p] != PG_VALID && valid[p] != PG_ERASED){
      ksnprintf(msg, sizeof msg, "valid[%u] = %d (not PG_VALID or PG_ERASED)", p, valid[p]);
      return msg;
    }
    if((valid[p] == PG_VALID) != prog){
      if(prog)
        ksnprintf(msg, sizeof msg, "valid[%u] = PG_ERASED, but page %u holds data", p, p);
      else
        ksnprintf(msg, sizeof msg, "valid[%u] = PG_VALID, but page %u is erased", p, p);
      return msg;
    }
  }
  return 0;
}

// ---------------------------------------------------------------- the output of a case

#define WIDTH   80                          // columns of the output
#define CALLW   31                          // "      call   what it did   PASS"
#define WHATW   27
#define NAMEW   12                          // "        name   who   cells"
#define CELLCOL (8 + 2 * NAMEW)             // the column of offset 0 in a picture

static char call[64];                       // the call of the case that runs

void
t_case(const char *fmt, ...)
{
  __builtin_va_list ap;

  __builtin_va_start(ap, fmt);
  kvsnprintf(call, sizeof call, fmt, ap);
  __builtin_va_end(ap);
}

int
t_pass(const char *fmt, ...)
{
  char what[64];
  __builtin_va_list ap;

  __builtin_va_start(ap, fmt);
  kvsnprintf(what, sizeof what, fmt, ap);
  __builtin_va_end(ap);
  say("      %-*s%-*sPASS\n", CALLW, call, WHATW, what);
  return 0;
}

int
t_fail(void)
{
  say("      %-*s%-*sFAIL\n", CALLW, call, WHATW, "");
  return 1;
}

void
t_line(const char *fmt, ...)
{
  __builtin_va_list ap;

  say("        ");
  __builtin_va_start(ap, fmt);
  vsay(fmt, ap);
  __builtin_va_end(ap);
  say("\n");
}

// the offsets of erase block blk, in two lines: the tens, then the units
void
t_ruler(uint blk)
{
  char name[32], tens[PAGES_PER_EB + 1], units[PAGES_PER_EB + 1];
  uint first = blk * PAGES_PER_EB;
  int  i;

  for(i = 0; i < PAGES_PER_EB; i++){
    tens[i] = i % 10 == 0? '0' + i / 10 : ' ';
    units[i] = '0' + i % 10;
  }
  tens[i] = units[i] = 0;
  while(i > 0 && tens[i - 1] == ' ')        // no spaces at the end of the line
    tens[--i] = 0;
  ksnprintf(name, sizeof name, "erase block %u, offset", blk);
  say("        %-*s%s\n", 2 * NAMEW, name, tens);
  ksnprintf(name, sizeof name, "(pages %u..%u)", first, first + PAGES_PER_EB - 1);
  say("        %-*s%s\n", 2 * NAMEW, name, units);
}

void
t_row(const char *name, const char *who, const char *cells)
{
  say("        %-*s%-*s%s\n", NAMEW, name, NAMEW, who, cells);
}

int
t_diff(const char *want, const char *have)
{
  int i;

  for(i = 0; want[i]; i++)
    if(want[i] != have[i])
      return i;
  return -1;
}

int
t_rows(const char *name, const char *want, const char *have)
{
  t_row(name, "expected", want);
  t_row("", "yours", have);
  return t_diff(want, have);
}

// the text goes right of the ^, or left of it when the line would be too long
void
t_mark(int off, const char *fmt, ...)
{
  char msg[64];
  int  len, col = CELLCOL + off;
  __builtin_va_list ap;

  __builtin_va_start(ap, fmt);
  len = kvsnprintf(msg, sizeof msg, fmt, ap);
  __builtin_va_end(ap);
  if(col + 2 + len < WIDTH)
    say("%*s^ %s\n", col, "", msg);
  else
    say("%*s%s ^\n", col - len - 1 > 0? col - len - 1 : 0, "", msg);
}

// ---------------------------------------------------------------- runner

static void
puts_(const char *s)
{
  cprintf("%s", (char*)s);
}

// print one line, wrapped at WIDTH columns; a line that starts with a label
// ("error: ...") goes on under the text after the label
static void
putline(char *line)
{
  static char row[WIDTH + 2];
  int  ind = 0, room, cut;
  char *s;

  while(line[ind] == ' ')
    ind++;
  for(s = line + ind; *s && *s != ' '; s++)
    ;
  if(s > line && s[-1] == ':')              // a label: indent the rest under its text
    for(; *s == ' '; s++)
      ;
  else
    s = line + ind;
  room = WIDTH - (s - line);
  cut = s - line;
  ksnprintf(row, sizeof row, "%*s", cut, "");
  while(strlen(s) > room){
    for(cut = room; cut > 0 && s[cut] != ' '; cut--)
      ;
    if(cut == 0)                            // one long word: keep it whole
      break;
    s[cut] = 0;
    puts_(line);
    puts_("\n");
    line = row;
    for(s += cut + 1; *s == ' '; s++)
      ;
    puts_(row);
    line = s;
  }
  puts_(line);
  puts_("\n");
}

// run one test on the test device; 1 if it passed
static int
run(const struct test *t)
{
  static char hint[256];
  char head[WIDTH + 1], pts[16];
  char *line, *end;
  int  r;

  outn = 0;
  if(t->fn == 0)                            // the workload sets up the device itself
    r = !ftl_workload_run();
  else {
    ftl_lock();
    flash_testmode(1);
    r = t->fn();
    flash_testmode(0);
    ftl_unlock();
  }

  ksnprintf(pts, sizeof pts, "%d/%d", r == 0? t->pts : 0, t->pts);
  ksnprintf(head, sizeof head, "  [%s] %-*s%6s  %s", t->id, CALLW + WHATW - 8, t->name, pts,
            r == 0? "PASS" : "FAIL");
  cprintf("%s\n", head);
  if(t->fn == 0)
    ftl_workload_print();
  out[outn < (int)sizeof out? outn : (int)sizeof out - 1] = 0;
  for(line = out; *line; line = end){
    for(end = line; *end && *end != '\n'; end++)
      ;
    if(*end)
      *end++ = 0;
    if(*line)
      putline(line);
  }
  if(r != 0){
    ksnprintf(hint, sizeof hint, "      check: %s", t->hint);
    putline(hint);
  }
  return r == 0;
}

// quiz 0 runs all tests, 1..4 one test.  Returns the score.
int
ftlcheck(int quiz)
{
  int i, score = 0, total = 0, pass = 1;

  cprintf("%s\n", (char*)title);
  for(i = 0; i < ntests; i++){
    if(quiz != 0 && tests[i].id[0] - '0' != quiz)
      continue;
    total += tests[i].pts;
    if(run(&tests[i]))
      score += tests[i].pts;
    else
      pass = 0;
  }
  if(total == 0)
    pass = 0;                               // no such test
  cprintf("  SCORE : %d/%d\n", score, total);
  cprintf("%s\n", pass? "PASS" : "FAIL");
  return score;
}
