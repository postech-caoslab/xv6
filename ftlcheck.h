// ftlcheck.h -- for the tests (ftlcheck.c, ftlcases_direct.c, ftlwork.c).  DO NOT MODIFY.

#ifndef FTLCHECK_H
#define FTLCHECK_H

#include "ftl_direct.h"

// The flash operations the FTL called, in order
enum evtype { EV_READ = 1, EV_PROG, EV_ERASE };
struct event { int type; uint addr; };      // addr: page (read, program) or block (erase)
#define MAXEVENT 4096

struct sim {
  struct event events[MAXEVENT];            // the first MAXEVENT calls
  int          nevent;
  int          nread, nprog;                // flash reads and programs the device ran
  uint64       us;                          // the time of the operations it ran, in microseconds
  const char  *error;                       // the first error, or 0
};
extern struct sim sim;

// The test device (flash.c): set-up and inspection, never counted
void         flash_testmode(int on);        // the operations of flash.h use the test device
void         tdev_reset(void);              // every page erased
int          tdev_put(uint ppn, const uchar *data);
int          tdev_programmed(uint ppn);     // 1: page ppn holds data, 0: erased
const uchar* tdev_data(uint ppn);           // the data of page ppn, 0 if erased

// Test support (ftlcheck.c)
void        sim_reset(void);                // every page erased (also in valid[]), counters 0
void        sim_put(uint ppn, uint ver);    // page ppn holds block ppn, version ver; not counted
void        sim_fill(uint first, uint n);   // pages first..first+n-1 hold their blocks (version 0)
void        sim_setvalid(void);             // valid[] as the device is
void        sim_data(uchar *buf, uint lba, uint ver);  // the data of block lba, version ver
int         sim_programmed(uint ppn);       // 1: page ppn holds data, 0: erased
int         sim_holds(uint ppn, uint lba, uint ver);   // page ppn holds that data
const char* sim_what(const uchar *buf);     // what 512 bytes are, in words
const char* sim_check(void);                // 0 if valid[] agrees with the device
void        sim_counts(void);               // counters and the log back to 0 (after setup)
void        sim_fail(const char *fmt, ...); // record the first error in sim.error
void        sim_vfail(const char *fmt, __builtin_va_list ap);

// Text: like snprintf(), with %d %u %x %s %c and a width (%4d, %-43s, %*s)
int         ksnprintf(char *buf, int size, const char *fmt, ...);
int         kvsnprintf(char *buf, int size, const char *fmt, __builtin_va_list ap);

// The tests (ftlcases_direct.c)
//
// A test prints one line, then one line for each of its cases (a case is one call
// of your function), like the tests of project 3:
//   [3] ftl_rewrite()                                      20/20  PASS
//       ftl_rewrite(1, 35, data)       10 programs                PASS
// A case that fails prints FAIL, then what was expected and what your code did
// ("yours").  Quiz 2 and 3 show the erase block as a picture: one column for each
// offset, and a ^ under the first column that differs.
void say(const char *fmt, ...);             // add to the test's output
void t_case(const char *fmt, ...);          // a case starts: the call
int  t_pass(const char *fmt, ...);          // it passed: what the call did.  Returns 0
int  t_fail(void);                          // it failed: the details follow.  Returns 1
void t_line(const char *fmt, ...);          // one line of details
void t_ruler(uint blk);                     // the offsets of erase block blk
void t_row(const char *name, const char *who, const char *cells);     // one row of the picture
int  t_diff(const char *want, const char *have);                      // the first offset that differs, or -1
int  t_rows(const char *name, const char *want, const char *have);    // "expected" and "yours" rows; t_diff()
void t_mark(int off, const char *fmt, ...); // a ^ under offset off, and what is wrong there

// hint: printed as "check:" when the test fails (the TODO to look at)
// fn 0: the workload (ftlwork.c)
struct test { const char *id, *name; int pts; int (*fn)(void); const char *hint; };
extern const struct test tests[];
extern const int   ntests;
extern const char *title;

// The workload (ftlwork.c)
int  ftl_workload_run(void);                // 1: passed
void ftl_workload_print(void);              // the table of the last run and its result

#endif
