#!/bin/sh
# Check that the FTL (ftl_log.c) uses only what an FTL may use:
# the flash device (flash.h), the FTL state and free queue (ftl_log.h), and a
# few kernel helpers; that it defines no global names but the FTL
# functions; and that its own (static) variables are small.  Run by the
# Makefile after compiling ftl_log.c; the kernel is not linked if this
# fails.
#
# usage: sh student-check.sh ftl_log.c ftl_log.o

ok=1
NM=${NM:-nm}     # the Makefile passes the nm of the toolchain that compiled the files
LC_ALL=C; export LC_ALL   # bytes, not characters: comments may be Korean, in any encoding
size=0           # the bytes of the files' own variables, all files together

# Symbols the FTL may use from other files.
USES="flash_read flash_program flash_oob flash_erase
      freeq_push freeq_pop freeq_count blk_is_free pick_simple
      l2p valid vcnt active_blk active_off gcbuf gc_policy erasecnt
      memset memmove memcpy memcmp panic cprintf"

# The only global symbols the FTL may define (helpers must be static).
DEFINES_ftl_log="ftl_read ftl_write alloc_page mark_valid mark_invalid
         gc_pick_victim pick_fifo pick_greedy gc_collect gc"
DEFINES_wear="ftl_wearstat wear_level"
CALLS_ftl_log="$DEFINES_wear"
CALLS_wear="$DEFINES_ftl_log"

inlist() {
  for w in $2; do
    [ "$w" = "$1" ] && return 0
  done
  return 1
}

while [ $# -ge 2 ]; do
  src=$1
  obj=$2
  shift 2
  case "$src" in
  wear.c) defines=$DEFINES_wear; calls=$CALLS_wear;;
  *)      defines=$DEFINES_ftl_log; calls=$CALLS_ftl_log;;
  esac

  for s in $($NM -u "$obj" | awk '{print $NF}'); do
    if ! inlist "$s" "$USES $calls"; then
      echo "$src: uses $s, which the FTL may not use (allowed: flash_*, freeq_*, blk_is_free, the FTL state in ftl_log.h, memset, memmove, memcpy, memcmp, panic, cprintf)"
      ok=0
    fi
  done

  for s in $($NM -g --defined-only "$obj" | awk '{print $NF}'); do
    if ! inlist "$s" "$defines"; then
      echo "$src: defines the global symbol $s; only its functions in ftl_log.h may be global, so make it static"
      ok=0
    fi
  done

  for h in $($NM -S "$obj" | awk '($3 == "b" || $3 == "d") && NF == 4 {print $2}'); do
    size=$((size + 0x$h))
  done

  if grep -nE '(^|[^A-Za-z0-9_])(__)?asm(__)?([^A-Za-z0-9_]|$)' "$src"; then
    echo "$src: inline assembly is not allowed"
    ok=0
  fi

  if grep -nE '^[[:space:]]*#[[:space:]]*include' "$src" |
     grep -vE '#[[:space:]]*include[[:space:]]*"(types|defs|param|fs|flash|ftl_log|ftlstat)\.h"'; then
    echo "$src: may include only types.h, defs.h, param.h, fs.h, flash.h, ftl_log.h and ftlstat.h"
    ok=0
  fi
done

# Variables of its own (static: local data symbols b, d) are fine, but
# small: the kernel has little memory, and the FTL state belongs in ftl_log.h.
MAXVARS=8192
if [ $size -gt $MAXVARS ]; then
  echo "student-check: your own variables take $size bytes in all; the limit is $MAXVARS (the FTL state is in ftl_log.h; gcbuf is a page buffer)"
  ok=0
fi

[ $ok = 1 ]
