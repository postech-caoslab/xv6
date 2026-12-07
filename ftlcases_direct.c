// ftlcases_direct.c -- the tests of ftltest.  DO NOT MODIFY.
//   test 1: ftl_read()    test 2: ftl_load()    test 3: ftl_rewrite()

#include "types.h"
#include "defs.h"
#include "param.h"
#include "ftlcheck.h"

// The cases use erase blocks 1 and 2, and one near the end of the file system.
#define FARBLK         (FSSIZE / PAGES_PER_EB - 2)
#define PG(blk, off)   ((blk) * PAGES_PER_EB + (off))

// Offsets 0..n-1 of erase block blk hold data, the rest are erased.
// Erase blocks blk-1 and blk+1 are full.
static void
setup_block(uint blk, uint n)
{
  uint first = blk * PAGES_PER_EB;

  sim_reset();
  sim_fill(first - PAGES_PER_EB, PAGES_PER_EB + n);
  sim_fill(first + PAGES_PER_EB, PAGES_PER_EB);
  sim_setvalid();
  sim_counts();
}

// the name of the first flash operation called that is not of type keep
static const char*
otherop(int keep)
{
  int k;

  for(k = 0; k < sim.nevent; k++)
    if(sim.events[k].type != keep)
      return sim.events[k].type == EV_READ? "read" :
             sim.events[k].type == EV_PROG? "program" : "erase";
  return 0;
}

// the flash operations called, in words
static const char*
ops(void)
{
  static char s[80];
  int k, n = 0, cnt[4] = { 0, 0, 0, 0 };

  for(k = 0; k < sim.nevent; k++)
    cnt[sim.events[k].type]++;
  if(sim.nevent == 0)
    return "no flash operation";
  s[0] = 0;
  if(cnt[EV_READ])
    n += ksnprintf(s + n, sizeof s - n, "%d flash read%s", cnt[EV_READ], cnt[EV_READ] > 1? "s" : "");
  if(cnt[EV_PROG])
    n += ksnprintf(s + n, sizeof s - n, "%s%d program%s", n? ", " : "", cnt[EV_PROG],
                   cnt[EV_PROG] > 1? "s" : "");
  if(cnt[EV_ERASE])
    n += ksnprintf(s + n, sizeof s - n, "%s%d erase%s", n? ", " : "", cnt[EV_ERASE],
                   cnt[EV_ERASE] > 1? "s" : "");
  return s;
}

#define FILL 0x5A                // the bytes of data and page_buf[] before the call

// ---------------------------------------------------------------- Quiz 1

// what ftl_read() left in buf, and the flash operations it called
static const char*
did(const uchar *buf)
{
  static char s[160];
  int k, same = 1;

  for(k = 0; k < FLASH_PAGE; k++)
    if(buf[k] != FILL)
      same = 0;
  ksnprintf(s, sizeof s, "%s, %s", same? "data not filled" : sim_what(buf), ops());
  return s;
}

// read page lba, which holds data, then page nodata, which is erased
static int
read_case(uint blk, uint n, uint lba, uint nodata)
{
  static uchar buf[FLASH_PAGE], want[FLASH_PAGE];
  const char *chk;
  uint  k;
  int   zero = 1;

  setup_block(blk, n);
  t_case("ftl_read(%u)", lba);
  memset(buf, FILL, sizeof buf);
  ftl_read(lba, buf);
  sim_data(want, lba, 0);
  if(sim.error || memcmp(buf, want, FLASH_PAGE) != 0 || otherop(EV_READ) || sim.nread != 1){
    t_fail();
    t_line("page %u holds data", lba);
    t_line("expected: the data of page %u, 1 flash read", lba);
    t_line("yours:    %s", did(buf));
    if(sim.error)
      t_line("error:    %s", sim.error);
    return 1;
  }
  t_pass("data, 1 flash read");

  sim_counts();
  t_case("ftl_read(%u)", nodata);
  memset(buf, FILL, sizeof buf);
  ftl_read(nodata, buf);
  for(k = 0; k < FLASH_PAGE; k++)
    if(buf[k] != 0)
      zero = 0;
  chk = sim_check();
  if(sim.error || !zero || sim.nevent != 0 || chk){
    t_fail();
    t_line("page %u is erased", nodata);
    t_line("expected: zeros, no flash operation");
    t_line("yours:    %s", did(buf));
    if(sim.error)
      t_line("error:    %s", sim.error);
    else if(chk)
      t_line("error:    %s", chk);
    return 1;
  }
  return t_pass("zeros, no flash operation");
}

static int
t_read(void)
{
  return read_case(1, 10, PG(1, 5), PG(1, 18))
      || read_case(FARBLK, 5, PG(FARBLK, 3), PG(FARBLK, 10));
}

// ---------------------------------------------------------------- Quiz 2

// offsets 0..n-1 of erase block blk hold data, page lba gets new data
static int
load_case(uint blk, uint n, uint lba)
{
  static uchar data[FLASH_PAGE];
  static char  err[160];
  char  pg[PAGES_PER_EB + 1], wf[PAGES_PER_EB + 1], yf[PAGES_PER_EB + 1];
  char  wb[PAGES_PER_EB + 1], yb[PAGES_PER_EB + 1];
  const char *chk;
  uint  first = blk * PAGES_PER_EB, i, p;
  int   nwant = 0, k, at;

  setup_block(blk, n);
  for(i = 0; i < PAGES_PER_EB; i++)          // left over from the previous write
    buf_flag[i] = 1;
  memset(page_buf, FILL, sizeof page_buf);
  t_case("ftl_load(%u, %u)", blk, lba);
  ftl_load(blk, lba);

  // a flash operation that ftl_load() must not call
  err[0] = 0;
  if(otherop(EV_READ))
    ksnprintf(err, sizeof err, "ftl_load(%u, %u) called flash_%s()", blk, lba, otherop(EV_READ));
  for(k = 0; k < sim.nevent && !err[0]; k++){
    p = sim.events[k].addr;
    if(p < first || p >= first + PAGES_PER_EB)
      ksnprintf(err, sizeof err, "ftl_load(%u, %u) read page %u: erase block %u is pages %u..%u",
                blk, lba, p, blk, first, first + PAGES_PER_EB - 1);
  }
  if(!err[0] && sim.error)
    ksnprintf(err, sizeof err, "%s", sim.error);

  // one column for each offset: the page, buf_flag[] and page_buf[], expected and yours
  for(i = 0; i < PAGES_PER_EB; i++){
    p = first + i;
    pg[i] = p == lba? 'L' : i < n? 'D' : '.';
    wf[i] = i < n && p != lba? '1' : '0';
    yf[i] = buf_flag[i]? '1' : '0';
    nwant += wf[i] == '1';
    wb[i] = yb[i] = '-';
    if(wf[i] == '1'){
      sim_data(data, p, 0);
      wb[i] = 'D';
      yb[i] = memcmp(page_buf[i].data, data, FLASH_PAGE) == 0? 'D' : 'x';
    }
  }
  pg[i] = wf[i] = yf[i] = wb[i] = yb[i] = 0;
  chk = sim_check();
  if(!err[0] && t_diff(wf, yf) < 0 && t_diff(wb, yb) < 0 && sim.nread == nwant && !chk)
    return t_pass("%d flash reads", nwant);

  t_fail();
  t_ruler(blk);
  t_row("pages", "", pg);
  if((at = t_rows("buf_flag[]", wf, yf)) >= 0)
    t_mark(at, "buf_flag[%d] must be %c", at, wf[at]);
  if((at = t_rows("page_buf[]", wb, yb)) >= 0)
    t_mark(at, "page_buf[%d] must hold page %u", at, first + at);
  t_line("flash reads: expected %d, yours %d%s", nwant, sim.nread,
         sim.nread != nwant? "  <- differs" : "");
  t_line("D: data   L: page lba   .: erased   x: other data   -: not checked");
  if(err[0])
    t_line("error: %s", err);
  else if(chk)
    t_line("error: %s", chk);
  return 1;
}

static int
t_load(void)
{
  return load_case(1, 10, PG(1, 3))
      || load_case(2, PAGES_PER_EB, PG(2, PAGES_PER_EB - 1))   // a full block, the last offset
      || load_case(FARBLK, 5, PG(FARBLK, 4));                  // the last page that holds data
}

// ---------------------------------------------------------------- Quiz 3

// steps (1) and (2) are done by the test, then ftl_rewrite(blk, lba, data)
static int
rewrite_case(uint blk, uint n, uint lba)
{
  static uchar data[FLASH_PAGE];
  static char  err[160];
  char  fl[PAGES_PER_EB + 1], wp[PAGES_PER_EB + 1], yp[PAGES_PER_EB + 1];
  char  wv[PAGES_PER_EB + 1], yv[PAGES_PER_EB + 1];
  const char *chk;
  uint  first = blk * PAGES_PER_EB, i, p;
  int   nwant = 1, k, at;

  setup_block(blk, n);
  for(i = 0; i < PAGES_PER_EB; i++){         // step (1)
    buf_flag[i] = i < n && first + i != lba;
    if(buf_flag[i])
      sim_data(page_buf[i].data, first + i, 0);
    else
      memset(page_buf[i].data, 0, FLASH_PAGE);
    nwant += buf_flag[i];
    fl[i] = buf_flag[i]? '1' : '0';          // kept here: ftl_rewrite() may change buf_flag[]
  }
  flash_erase(blk);                          // step (2)
  for(i = 0; i < PAGES_PER_EB; i++)
    valid[first + i] = PG_ERASED;
  sim_counts();
  sim_data(data, lba, 1);
  t_case("ftl_rewrite(%u, %u, data)", blk, lba);
  ftl_rewrite(blk, lba, data);

  // a flash operation that ftl_rewrite() must not call
  err[0] = 0;
  if(otherop(EV_PROG))
    ksnprintf(err, sizeof err, "ftl_rewrite(%u, %u) called flash_%s()", blk, lba, otherop(EV_PROG));
  for(k = 0; k < sim.nevent && !err[0]; k++){
    p = sim.events[k].addr;
    if(p < first || p >= first + PAGES_PER_EB)
      ksnprintf(err, sizeof err, "ftl_rewrite(%u, %u) programmed page %u: erase block %u is pages %u..%u",
                blk, lba, p, blk, first, first + PAGES_PER_EB - 1);
  }
  if(!err[0] && sim.error)
    ksnprintf(err, sizeof err, "%s", sim.error);

  // one column for each offset: buf_flag[] as it was given, the page and valid[], expected and yours
  for(i = 0; i < PAGES_PER_EB; i++){
    p = first + i;
    wp[i] = p == lba? 'N' : fl[i] == '1'? 'D' : '.';
    yp[i] = !sim_programmed(p)? '.' : sim_holds(p, p, p == lba)? wp[i] == '.'? 'D' : wp[i] : 'x';
    wv[i] = wp[i] == '.'? 'E' : 'V';
    yv[i] = valid[p] == PG_VALID? 'V' : valid[p] == PG_ERASED? 'E' : '?';
  }
  fl[i] = wp[i] = yp[i] = wv[i] = yv[i] = 0;
  chk = sim_check();
  if(!err[0] && t_diff(wp, yp) < 0 && t_diff(wv, yv) < 0 && sim.nprog == nwant && !chk)
    return t_pass("%d programs", nwant);

  t_fail();
  t_ruler(blk);
  t_row("buf_flag[]", "input", fl);
  if((at = t_rows("pages", wp, yp)) >= 0)
    t_mark(at, yp[at] == '.'? "page %u holds no data" :
               wp[at] == '.'? "page %u must stay erased" : "page %u holds other data", first + at);
  if((at = t_rows("valid[]", wv, yv)) >= 0)
    t_mark(at, "valid[%u] must be %s", first + at, wv[at] == 'V'? "PG_VALID" : "PG_ERASED");
  t_line("programs: expected %d, yours %d%s", nwant, sim.nprog,
         sim.nprog != nwant? "  <- differs" : "");
  t_line("D: saved data   N: new data   .: erased   x: other data");
  t_line("V: PG_VALID   E: PG_ERASED   ?: another value");
  if(err[0])
    t_line("error: %s", err);
  else if(chk && t_diff(wv, yv) < 0)
    t_line("error: %s", chk);
  return 1;
}

static int
t_rewrite(void)
{
  return rewrite_case(1, 10, PG(1, 3))
      || rewrite_case(2, PAGES_PER_EB, PG(2, 0))               // a full block, the first offset
      || rewrite_case(FARBLK, 5, PG(FARBLK, 4));               // the last page that held data
}

const char *title = "Pre-project quiz: direct-mapped FTL";
const struct test tests[] = {
  { "1", "ftl_read()",     5, t_read,
    "TODO Quiz 1 ftl_read(): the state of page lba, the data returned" },
  { "2", "ftl_load()",    20, t_load,
    "TODO Quiz 2 ftl_load(): the pages to save, page_buf[], buf_flag[]" },
  { "3", "ftl_rewrite()", 15, t_rewrite,
    "TODO Quiz 3 ftl_rewrite(): the pages to program, valid[], no erase" },
  { "4", "workload: Quiz 1-3 together", 5, 0,          // fn 0: the workload (ftlwork.c)
    "Quiz 4 has no TODO: Quiz 1, 2 and 3 must pass first" },
};
const int ntests = (int)(sizeof tests / sizeof tests[0]);
