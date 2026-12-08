# ftljudge.awk -- judge one run of make logtest1 or logtest2.  DO NOT MODIFY.
#
# The kernel counts the flash operations of the run and keeps a hash of the
# whole sequence of programs and erases (which page, which LBA, which
# block, in which order: flash.c).  At the end logtest prints them:
#   FTLSTAT host H programs P erases E free F hash X policy ...
# The run is right when these are the reference FTL's numbers for the same
# run (ftlref/expected), every LBA reads back its data, and ftlcheck finds
# no problem.  Any difference in what is programmed or erased, or in the
# order, changes the hash.  Used by ftlrun.sh.
#
#   awk -f ftljudge.awk -v mode=logtest -v how=HOW -v secs=S -v idle=60 \
#       -v run=RUN -v expected=ftlref/expected -v out=FILE CONSOLE
#   awk -f ftljudge.awk -v mode=usertests -v how=HOW -v secs=S -v idle=60 \
#       -v logname=CONSOLE -v out=FILE CONSOLE
# HOW is how the run ended (exit, panic, reboot, stalled, runaway).  It
# prints the result (what follows "TEST ... ..." on the screen) and writes
# "<verdict> <waf>" to FILE.  Plain POSIX awk: no gawk extensions.

{ RAW[++nraw] = $0 }

END {
  console_text()
  console_info()
  if (mode == "usertests")
    usertests()
  else
    judge()
}

# ---------------------------------------------------------------- the console

# The console as the run left it: escape sequences, the panic's stack of
# PCs and QEMU's own messages removed; after a reboot, the first boot only.
function console_text(   t, i, first, second, bios, p, q, n) {
  t = ""
  for (i = 1; i <= nraw; i++)
    t = t RAW[i] "\n"
  if (how == "reboot") {
    first = index(t, "cpu0: starting")
    p = first ? index(substr(t, first + 1), "cpu0: starting") : 0
    second = p ? first + p : 0
    if (first && second) {
      bios = 0
      for (p = first; (q = index(substr(t, p + 1), "SeaBIOS")) > 0; p += q) {
        if (p + q + 7 - 1 > second - 1) break
        bios = p + q
      }
      t = substr(t, 1, (bios > first ? bios : second) - 1) "\n(the machine rebooted here)\n"
    }
  }
  n = split(t, CL, "\n")
  if (n > 0 && CL[n] == "") n--
  ncl = n
  CT = ""
  for (i = 1; i <= ncl; i++) {
    gsub(/\033\[[0-9;?]*[a-zA-Z]/, "", CL[i])
    gsub(/\033c/, "", CL[i])
    gsub(/\r/, "", CL[i])
    if (CL[i] ~ /^ ffffffff[0-9a-f ]*/) CL[i] = ""
    sub(/qemu-system-[^ \t]+: terminating.*/, "", CL[i])
    CT = CT CL[i] "\n"
  }
}

function strip(s) {
  gsub(/^[ \t\f\v]+/, "", s)
  gsub(/[ \t\f\v]+$/, "", s)
  return s
}

function startswith(s, p) { return substr(s, 1, length(p)) == p }

# What the console says about the run.
function console_info(   i, l, s, f, k) {
  for (i = 1; i <= ncl; i++) {
    l = CL[i]
    # logtest prints each result line once; the FTL's cprintf must not print them
    if (index(l, "SEQHASH ")) NRES["SEQHASH"]++
    if (index(l, "FTLSTAT ")) NRES["FTLSTAT"]++
    if (l ~ /WAF [0-9]+\.[0-9]+ \(measured part/) NRES["WAF"]++
    if (index(l, "logtest: data ")) NRES["logtest: data"]++
    if (!("seqhash" in INFO) && match(l, /SEQHASH [0-9A-Fa-f]+/))
      INFO["seqhash"] = toupper(substr(l, RSTART + 8, RLENGTH - 8))
    if (!("hash" in INFO) && match(l, /FTLSTAT host [0-9]+ programs [0-9]+ erases [0-9]+ free [0-9]+ hash [0-9A-Fa-f]+ policy [A-Za-z0-9_]+/)) {
      split(substr(l, RSTART, RLENGTH), f, " ")
      INFO["host"] = f[3] + 0; INFO["programs"] = f[5] + 0; INFO["erases"] = f[7] + 0
      INFO["free"] = f[9] + 0; INFO["hash"] = toupper(f[11])
    }
    if (!("waf" in INFO) && match(l, /^WAF [0-9]+\.[0-9]+/))
      INFO["waf"] = substr(l, 5, RLENGTH - 4)
    if (!("data" in INFO) && match(l, /logtest: data [A-Za-z0-9_]+ \([0-9]+ LBAs read back[^,]*, [0-9]+ wrong\), ftlcheck [0-9]+ problems/)) {
      s = substr(l, RSTART, RLENGTH)
      split(s, f, " ")
      INFO["data"] = f[3]
      k = index(s, " wrong)")
      s = substr(s, 1, k - 1)
      sub(/.*, /, "", s)
      INFO["wrong"] = s + 0
      s = substr(l, RSTART, RLENGTH)
      sub(/.*ftlcheck /, "", s)
      INFO["ftlcheck"] = s + 0
    }
    if (!("runaway" in INFO) && (k = index(l, "flash: runaway: ")) > 0)
      INFO["runaway"] = strip(substr(l, k + 16))
    if (!("panic" in INFO) && (k = index(l, "panic: ")) > 0)
      INFO["panic"] = strip(substr(l, k + 7))
  }
}

# The reference's numbers for the run: the line "RUN seqhash host programs
# erases free hash waf" of the file expected.
function load_expected(   line, f, n) {
  if (expected == "") return 0
  while ((getline line < expected) > 0) {
    n = split(line, f, " ")
    if (n >= 8 && f[1] == run) {
      REF["seqhash"] = toupper(f[2]); REF["host"] = f[3] + 0; REF["programs"] = f[4] + 0
      REF["erases"] = f[5] + 0; REF["free"] = f[6] + 0; REF["hash"] = toupper(f[7]); REF["waf"] = f[8]
      close(expected)
      return 1
    }
  }
  close(expected)
  return 0
}

# ---------------------------------------------------------------- the verdict

function numbers(which, A) {
  return A["programs"] " programs, " A["erases"] " erases, " A["free"] " free blocks at the end (WAF " A["waf"] ")"
}

function judge(   msg, k, top, before, before_all, nb, n, j, verdict, f) {
  NMSG = 0
  if (!load_expected()) {
    verdict = "ENV-ERROR"
    MSG[++NMSG] = "no reference numbers for " run " in " expected
  } else if ("runaway" in INFO) {
    verdict = "RUNAWAY"
    MSG[++NMSG] = "the kernel stopped the run: " INFO["runaway"]
    MSG[++NMSG] = "hint     : GC that never ends (R2), or that never frees a block (a victim that is free or active, pages not marked invalid)"
  } else if (how == "panic" || ("panic" in INFO)) {
    msg = ("panic" in INFO) ? INFO["panic"] : "?"
    verdict = "CRASH"
    if (match(msg, /^TODO [0-9]: [A-Za-z0-9_]+/)) {
      split(substr(msg, RSTART, RLENGTH), f, " ")
      sub(/:$/, "", f[2])
      MSG[++NMSG] = "TODO " f[2] " (" f[3] ") is not done yet"
      MSG[++NMSG] = "console  : panic: " msg
      MSG[++NMSG] = "hint     : make logtest-check shows which TODOs are done"
    } else {
      MSG[++NMSG] = "the kernel panicked"
      # the lines before the panic line
      k = index(CT, "panic: ")
      nb = 0
      n = split(substr(CT, 1, k - 1), before_all, "\n")
      for (j = 1; j < n; j++)
        if (strip(before_all[j]) != "" && before_all[j] !~ /^\.+$/) before[++nb] = before_all[j]
      top = 0
      for (j = 1; j <= nb; j++) if (!startswith(before[j], " ")) top = j
      if (top && before[top] !~ /^(cpu[0-9]|sb:|ftl: GC policy|init:|\$|LOGTEST)/) {
        MSG[++NMSG] = "cause    : " strip(before[top])
        for (j = top + 1; j <= nb; j++) MSG[++NMSG] = "           " strip(before[j])
      }
      if (top > 1)
        for (j = 1; j < top; j++) if (startswith(before[j], "ftlcheck: ")) MSG[++NMSG] = "console  : " strip(before[j])
      MSG[++NMSG] = "console  : panic: " msg
    }
  } else if (how == "reboot") {
    verdict = "CRASH"
    MSG[++NMSG] = "the machine rebooted by itself: a triple fault, usually a kernel stack overflow (e.g. endless recursion such as ftl_write -> gc -> gc_collect -> ftl_write)"
  } else if (how == "stalled") {
    verdict = "STALLED"
    MSG[++NMSG] = "the run stopped making progress: no console output for " idle " s (logtest prints a dot every 1000 writes) -- an endless loop that does not program or erase?"
  } else if (how == "runaway") {
    verdict = "RUNAWAY"
    MSG[++NMSG] = "the run printed without end (more than 1 MB on the console)"
  } else if (extra_lines()) {
    verdict = "ENV-ERROR"
    MSG[++NMSG] = "the console has " EXTRA ": only logtest prints them (does the FTL print them with cprintf?)"
  } else if (!("hash" in INFO) || !("data" in INFO)) {
    verdict = "CRASH"
    MSG[++NMSG] = "logtest did not finish (see the console log)"
  } else if (INFO["seqhash"] != REF["seqhash"] || INFO["host"] != REF["host"]) {
    verdict = "ENV-ERROR"
    MSG[++NMSG] = "the writes of this run are not the reference's (logtest.c, the file system image or the boot changed?)"
  } else if (INFO["hash"] != REF["hash"] || INFO["programs"] != REF["programs"] || INFO["erases"] != REF["erases"] ||
             (INFO["free"] != REF["free"] && INFO["data"] == "OK" && INFO["ftlcheck"] == 0)) {
    verdict = "WRONG-ANSWER"
    INFO["waf"] = ("waf" in INFO) ? INFO["waf"] : "?"
    MSG[++NMSG] = "the flash operations are not the reference FTL's (the hash of all programs and erases differs)"
    MSG[++NMSG] = "yours    : " numbers("yours", INFO)
    MSG[++NMSG] = "expected : " numbers("expected", REF)
    if (REF["erases"] == 0 && INFO["erases"] > 0)
      MSG[++NMSG] = "hint     : GC ran, but this run never needs it (R1: GC starts only when free blocks <= GC_LOW)"
    else if (REF["erases"] > 0 && INFO["erases"] == 0)
      MSG[++NMSG] = "hint     : GC never ran (R1: at the start of ftl_write(), if free blocks <= GC_LOW, gc())"
    else if (INFO["programs"] == REF["programs"] && INFO["erases"] == REF["erases"])
      MSG[++NMSG] = "hint     : as many programs and erases as the reference, but not the same ones: which page each write gets (R6), which victim GC picks (R3, ties), or the order of the copies (R4)"
    if (INFO["data"] != "OK" || INFO["ftlcheck"] != 0)
      MSG[++NMSG] = "data     : " INFO["wrong"] " LBAs read back wrong; ftlcheck found " INFO["ftlcheck"] " problems"
    MSG[++NMSG] = "hint     : make logtest-check tests each TODO on its own"
  } else if (INFO["data"] != "OK") {
    verdict = "DATA-ERROR"
    MSG[++NMSG] = INFO["wrong"] " LBAs read back wrong data"
  } else if (INFO["ftlcheck"] != 0) {
    verdict = "DATA-ERROR"
    MSG[++NMSG] = "ftlcheck found " INFO["ftlcheck"] " problems in the FTL state at the end of the run"
    k = 0
    for (j = 1; j <= ncl && k < 5; j++)
      if (startswith(CL[j], "ftlcheck: ")) { MSG[++NMSG] = "console  : " strip(CL[j]); k++ }
    MSG[++NMSG] = "hint     : the flash operations are right, but l2p / valid / vcnt / active_blk do not agree with the flash"
  } else
    verdict = "OK"
  report(verdict, ("waf" in INFO) ? INFO["waf"] : "", ("erases" in INFO) ? INFO["erases"] : "None")
}

# A result line that appears more than once: EXTRA says which.
function extra_lines(   k) {
  EXTRA = ""
  for (k in NRES)
    if (NRES[k] > 1) EXTRA = EXTRA (EXTRA == "" ? "" : ", ") NRES[k] " lines \"" k " ...\""
  return EXTRA != ""
}

function report(verdict, waf, erases,   k) {
  if (verdict == "OK")
    print "OK (" secs " s, WAF " (waf == "" ? "None" : waf) ", " erases " erases)"
  else {
    print ""
    print verdict " " MSG[1]
    for (k = 2; k <= NMSG; k++) print "    " MSG[k]
  }
  if (out != "") {
    print verdict " " (waf == "" || waf == "?" ? "-" : waf) > out
    close(out)
  }
}

# usertests passes when it says so.
function usertests(   i, n, k, why, tail) {
  NMSG = 0
  for (i = 1; i <= ncl; i++)
    if (index(CL[i], "ALL TESTS PASSED")) { print "OK (" secs " s)"; if (out != "") { print "OK -" > out; close(out) }; return }
  n = 0
  for (i = 1; i <= ncl; i++)
    if (strip(CL[i]) != "") tail[++n] = CL[i]
  if ("runaway" in INFO) why = "the kernel stopped it: " INFO["runaway"]
  else if (how == "stalled") why = "it stopped making progress (no console output for " idle " s): an endless loop?"
  else if (how == "runaway") why = "it printed without end (more than 1 MB on the console)"
  else if (how == "reboot") why = "the machine rebooted by itself (a kernel stack overflow? e.g. endless recursion)"
  else if (how == "panic") why = "the kernel panicked"
  else why = "a test failed"
  MSG[++NMSG] = why " (see " logname "); last lines:"
  for (k = (n > 6 ? n - 5 : 1); k <= n; k++) MSG[++NMSG] = "  " tail[k]
  print ""
  print "FAIL " MSG[1]
  for (k = 2; k <= NMSG; k++) print "    " MSG[k]
  if (out != "") { print "FAIL -" > out; close(out) }
}
