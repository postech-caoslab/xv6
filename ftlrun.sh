#!/bin/sh
# ftlrun.sh -- runs the FTL tests.  DO NOT MODIFY.
#
#   make logtest-check [TEST=n]       sh ftlrun.sh check [n]
#       Checks each TODO (n = 1..8) on its own (ftlunit.c), each in its own
#       boot.  No score: it tells you which TODOs are done right.  With TEST=n,
#       every test of TODO n in detail.
#   make logtest1                     sh ftlrun.sh main test1
#   make logtest2                     sh ftlrun.sh main test2
#       The graded tests: test1 (4 points) and test2 (6 points).  The runs
#       named small-* use the small device (GEOM=small).
#   make weartest1                    sh ftlrun.sh weartest1
#   make weartest2                    sh ftlrun.sh weartest2
#       The post quiz's graded tests: Q1 (15 points) and Q2 (30 points).
#
# The console of each run goes to ftlout/ (the next run of the same test
# overwrites it; make clean removes ftlout/).  A run is judged by the
# numbers the kernel prints at its end -- the counts of flash operations and
# a hash of the whole sequence of programs and erases -- against the
# reference FTL's (ftlref/expected).  It needs only what building xv6 needs
# (make, a C compiler, QEMU) and the usual POSIX tools: sh, awk, grep, sed, wc.

OUT=ftlout
AWK=${AWK:-awk}
# Bytes, not characters: the console of a broken kernel can hold any bytes, and
# the locale (e.g. ko_KR.UTF-8) must not change what awk and grep do with them.
LC_ALL=C; export LC_ALL

# There is no time limit (machines differ a lot in speed).  A run is stopped
# only when it stops making progress or runs away:
IDLE=60                 # no new console output for this long (s)
MAXLOG=1048576          # console output past this many bytes (a run prints at most about 20 KB)
# An FTL that programs and erases without end is stopped by the kernel
# itself (the guard in flash.c): a panic.

# How often a run is looked at (s): sleep 0.2 if this sleep can, else 1.
if sleep 0.2 2>/dev/null; then TICK=0.2; IDLETICKS=300; else TICK=1; IDLETICKS=60; fi

now() { date +%s; }

# build WHAT VERDICT MAKEARGS...: build the kernel and the file system; on
# failure show why and stop (with VERDICT 1, print the one-word result FAIL
# last, for the judge).
build() {
  what=$1 verdict=$2
  shift 2
  if ! make -s xv6.img fs.img SCREEN=off "$@" </dev/null >"$OUT/build.log" 2>&1; then
    echo "BUILD FAILED ($what):"
    grep -v -e '^gcc ' -e '^ld ' -e '^objdump' -e '^objcopy' -e 'GNU-stack' "$OUT/build.log" | tail -n 25 | sed 's/^/    /'
    if [ "$verdict" = 1 ]; then
      echo FAIL
      exit 0
    fi
    exit 2
  fi
}

size() { if [ -f "$1" ]; then n=$(wc -c <"$1"); echo $((n + 0)); else echo 0; fi; }

# boot LOG MAKEARGS...: boot xv6 as make qemu-nox MAKEARGS would (stdin
# closed), the console going to LOG.  An xv6 panic leaves QEMU running, so
# stop it as soon as the console shows one.  Stop it too when it stops
# making progress (no new console output for IDLE seconds), prints without
# end (the console past MAXLOG bytes), or reboots by itself (a triple
# fault, usually a kernel stack overflow).  Sets HOW to exit, panic,
# stalled, runaway or reboot.
boot() {
  log=$1
  shift
  HOW=exit
  # QEMU is started here, not by make, so that it can be stopped
  if ! make -s flash.img xv6.img SCREEN=off "$@" </dev/null >"$log" 2>&1; then
    return
  fi
  qemu=$(make -s --no-print-directory qemu-nox-cmd SCREEN=off "$@" </dev/null 2>/dev/null)
  set -f; $qemu </dev/null >>"$log" 2>&1 &
  pid=$!; set +f
  # QEMU, started in the background, ignores Ctrl-C: stop it when the tests are stopped
  trap 'kill $pid 2>/dev/null; exit 130' INT TERM HUP
  seen= idle=0
  while kill -0 $pid 2>/dev/null; do
    sleep $TICK
    cur=$(size "$log")
    if [ "$cur" = "$seen" ]; then
      idle=$((idle + 1))
      if [ $idle -gt $IDLETICKS ]; then HOW=stalled; break; fi
      continue
    fi
    seen=$cur idle=0
    if grep 'panic: ' "$log" >/dev/null 2>&1; then
      sleep 1
      HOW=panic
      break
    fi
    if [ "$(grep -c 'cpu0: starting' "$log")" -gt 1 ]; then HOW=reboot; break; fi
    if [ "$cur" -gt $MAXLOG ]; then HOW=runaway; break; fi
  done
  kill $pid 2>/dev/null
  wait $pid 2>/dev/null
  trap - INT TERM HUP
}

# ---------------------------------------------------------------- check

unit_args() {     # the make arguments of the check of n
  case $1 in
    Q1) echo UNIT=9 GEOM=small WLGAP=16 ;;
    Q2) echo UNIT=10 GEOM=small WLGAP=16 ;;
    8) echo UNIT=8 GEOM=small WLGAP=off ;;   # TODO 8 (FIFO) runs a whole workload: on the small device, where it is quick
    *) echo UNIT=$1 GEOM=standard WLGAP=off ;;
  esac
}
label() { case $1 in Q*) echo $1 ;; *) echo "TODO $1" ;; esac; }

check_one() {
  build "$(label $1) check" $2 $(unit_args $1)
  boot "$OUT/check-$1.log" CPUS=1 $(unit_args $1)
}

check() {
  todos=${1:-1 2 3 4 5 6 7 8}
  case "$todos" in
    [1-8]|"1 2 3 4 5 6 7 8") ;;
    *) echo "usage: make logtest-check [TEST=n]   (n = 1..8)" >&2; exit 2 ;;
  esac
  mkdir -p "$OUT"
  details=0
  [ "$todos" != "1 2 3 4 5 6 7 8" ] && details=1         # one TODO: every test in detail
  res=$OUT/check.res
  : >"$res"
  for n in $todos; do
    check_one $n 0
    $AWK -f ftlcheck.awk -v n=$n -v how=$HOW -v details=$details -v res="$res" "$OUT/check-$n.log"
  done
  $AWK -f ftlcheck.awk -v summary=1 -v todos="$todos" -v res="$res" /dev/null
}

# ---------------------------------------------------------------- main

# test workload policy: logtest runs; then usertests with each policy.
# Workloads named small-* run on the small device (GEOM=small): the same FTL
# must work whatever the sizes are (FSSIZE, FLASH_NBLKS, PAGES_PER_EB, ...).
RUNS="test1:test1-seq:greedy test1:test1-rand:greedy
test2:hotcold:fifo test2:hotcold:greedy test2:random:fifo test2:random:greedy
test2:small-random:fifo test2:small-random:greedy"
USERTESTS="test2:fifo test2:greedy"

geom_of() { case $1 in small-*) echo small ;; *) echo standard ;; esac; }
points_of() { if [ $1 = test1 ]; then echo 4; else echo 6; fi; }
about() {
  if [ $1 = test1 ]; then echo "TODO 1-4: writes without GC"
  else echo "GC with both policies, on both devices, and usertests"; fi
}

# is X one of the words of the list?
among() { _x=$1; shift; for _w in $*; do [ "$_w" = "$_x" ] && return 0; done; return 1; }

run_logtest() {
  wl=$1 pol=$2 gap=${3:-off} wear=${4:--} tag=${6:-}
  name=$tag$1-$2
  ref=${5:-$1-$2}
  init="logtest $wl $pol"
  [ "$wear" = wear ] && init="$init wear"
  t0=$(now)
  boot "$OUT/$name.console" CPUS=1 GEOM=$(geom_of $wl) WLGAP=$gap "init=$init"
  secs=$(($(now) - t0))
  if [ "$wear" = wear ]; then
    $AWK -f ftljudge.awk -v mode=logtest -v how=$HOW -v secs=$secs -v idle=$IDLE \
         -v run=$ref -v expected=ftlref/expected -v out="$OUT/$name.verdict" \
         -v wear="ftlref/$wl-$pol.wear" -v show=wear \
         -v wtest="$WTEST" -v wname="$wl $pol" -v logname="$OUT/$name.console" "$OUT/$name.console"
  else
    $AWK -f ftljudge.awk -v mode=logtest -v how=$HOW -v secs=$secs -v idle=$IDLE \
         -v run=$ref -v expected=ftlref/expected -v out="$OUT/$name.verdict" \
         -v wtest="$WTEST" -v wname="$wl $pol" -v logname="$OUT/$name.console" "$OUT/$name.console"
  fi
}

run_usertests() {   # policy
  name=usertests-$1
  t0=$(now)
  boot "$OUT/$name.console" CPUS=1 GEOM=standard WLGAP=off POLICY=$1 init=usertests
  secs=$(($(now) - t0))
  $AWK -f ftljudge.awk -v mode=usertests -v how=$HOW -v secs=$secs -v idle=$IDLE \
       -v logname="$OUT/$name.console" -v out="$OUT/$name.verdict" "$OUT/$name.console"
}

cell() {   # the WAF of a run in the table: x.xx, (x.xx) if the run did not pass, - if none
  if [ ! -f "$OUT/$1.verdict" ] || ! among "$1" $ran; then echo -; return; fi
  read v w <"$OUT/$1.verdict"
  if [ "$w" = - ]; then echo -; elif [ "$v" = OK ]; then echo "$w"; else echo "($w)"; fi
}

main_tests() {   # test1 | test2
  test=$1
  case "$test" in
    test1|test2) ;;
    *) echo "usage: make logtest1 | make logtest2" >&2; exit 2 ;;
  esac
  target=logtest${test#test}
  mkdir -p "$OUT"
  echo "# P4 Take-home: log-structured (page-mapping) FTL with FIFO and greedy GC [$target]"
  echo
  echo "== $test ($(points_of $test) points): $(about $test)"
  # standard device first (logtest, then usertests), then the small
  # device: the kernel is rebuilt once when the geometry changes
  jobs=
  for r in $RUNS; do
    wp=${r#*:}
    [ ${r%%:*} = $test ] && [ $(geom_of ${wp%%:*}) = standard ] && jobs="$jobs f:$wp"
  done
  for u in $USERTESTS; do [ ${u%%:*} = $test ] && jobs="$jobs u:${u#*:}"; done
  for r in $RUNS; do
    wp=${r#*:}
    [ ${r%%:*} = $test ] && [ $(geom_of ${wp%%:*}) = small ] && jobs="$jobs f:$wp"
  done
  ok=1 ran= table=0 built=
  for j in $jobs; do
    kind=${j%%:*} rest=${j#*:}
    if [ $kind = f ]; then geom=$(geom_of ${rest%%:*}); else geom=standard; fi
    if [ "$geom" != "$built" ]; then
      what=$target
      [ $geom = small ] && what="$target (small device)"
      build "$what" 1 GEOM=$geom WLGAP=off
      built=$geom
    fi
    if [ $kind = f ]; then
      wl=${rest%%:*} pol=${rest#*:}
      rm -f "$OUT/$wl-$pol.verdict"
      printf 'TEST %s %s %s ... ' $test $wl $pol
      run_logtest $wl $pol
      ran="$ran $wl-$pol"
      case $wl in hotcold|random|small-random) table=1 ;; esac
      read v w <"$OUT/$wl-$pol.verdict"
    else
      printf 'TEST %s usertests %s ... ' $test $rest
      run_usertests $rest
      read v w <"$OUT/usertests-$rest.verdict"
    fi
    [ "$v" = OK ] || ok=0
  done
  if [ $table = 1 ]; then
    echo "  WAF of the measured part      FIFO    greedy"
    paren=0
    for wl in hotcold random small-random; do
      name=$wl
      [ $wl = small-random ] && name="random (small device)"
      a=$(cell $wl-fifo) b=$(cell $wl-greedy)
      printf '  %-28s%8s  %8s\n' "$name" "$a" "$b"
      case "$a$b" in *"("*) paren=1 ;; esac
    done
    [ $paren = 1 ] && echo "  (x.xx): that run did not pass; its WAF is shown only for comparison"
  fi
  if [ $ok = 1 ]; then
    echo "$test: $(points_of $test)/$(points_of $test) points"
    echo PASS
  else
    echo "$test: 0/$(points_of $test) points"
    echo FAIL
  fi
}

WEARRUNS="small-hotcold:greedy small-hotcold:fifo"

wear_tests() {    # weartest1 | weartest2
  target=$1
  if [ $target = weartest1 ]; then q=Q1 points=15 gap=off what="the erase counts, with wear leveling off"
  else q=Q2 points=30 gap=16 what="wear leveling, WL_GAP 16"; fi
  mkdir -p "$OUT"
  echo "# P4 Post-quiz: erase counts (Q1) and wear leveling (Q2) [$target]"
  echo
  echo "== $target ($points points): $q: $what"
  ok=1 built=
  nrun=4; [ $q = Q2 ] && nrun=7      # Q1 has 4 checks, Q2 has 7
  rows=$OUT/$target.rows
  : >"$rows"
  WTEST=
  check_one $q 1
  $AWK -f ftlcheck.awk -v n=$q -v how=$HOW -v wearchecks=1 -v out="$OUT/check-$q.verdict" "$OUT/check-$q.log"
  read v <"$OUT/check-$q.verdict"
  [ "$v" = OK ] || ok=0
  for r in $WEARRUNS; do
    wl=${r%%:*} pol=${r#*:}
    geom=$(geom_of $wl)
    if [ "$geom" != "$built" ]; then
      what=$target
      [ $geom = small ] && what="$target (small device)"
      build "$what" 1 GEOM=$geom WLGAP=$gap
      built=$geom
    fi
    nrun=$((nrun + 1))
    WTEST=$q-$nrun                    # the runs are numbered after the checks
    ref=
    [ $gap != off ] && [ $wl-$pol = small-hotcold-greedy ] && ref=small-hotcold-greedy-wl16
    wear=-
    [ $q = Q1 ] && wear=wear
    rm -f "$OUT/$target-$wl-$pol.verdict"
    run_logtest $wl $pol $gap $wear "$ref" $target-
    read v w <"$OUT/$target-$wl-$pol.verdict"
    [ "$v" = OK ] || ok=0
    echo "$wl $pol $v $w" >>"$rows"
  done
  WTEST=
  [ $q = Q2 ] && $AWK -f ftljudge.awk -v mode=weartable "$rows"
  if [ $ok = 1 ]; then echo "$target: $points/$points points"; echo PASS
  else echo "$target: 0/$points points"; echo FAIL; fi
}

cd "$(dirname "$0")" || exit 2
case "$1" in
  check) shift; check "$*" ;;
  main) main_tests "$2" ;;
  weartest1|weartest2) wear_tests $1 ;;
  *) sed -n '2,/^$/s/^# \{0,1\}//p' "$0" >&2; exit 2 ;;
esac
