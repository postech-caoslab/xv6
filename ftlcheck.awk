# ftlcheck.awk -- shows the result of make logtest-check.  DO NOT MODIFY.
#
#   awk -f ftlcheck.awk -v n=N -v how=HOW -v details=0|1 -v res=FILE CONSOLE
#       The tests of TODO N, from the console of its boot (HOW: how the boot
#       ended, as in ftljudge.awk).  Appends "N status info" to FILE.
#   awk -f ftlcheck.awk -v summary=1 -v todos="1 2 ..." -v res=FILE /dev/null
#       The summary of all the TODOs that ran.
#
# The output, as the pre-project quiz prints its tests: one line for each
# TODO with its result, then one line for each test with PASS or FAIL in
# column COL; under a test that failed, what was expected and what your code
# did ("yours"), and what to check.  Plain POSIX awk: no gawk extensions.

BEGIN {
  COL = 64; WIDTH = 80; IDLE = 60
  NAMES[1] = "ftl_read"; NAMES[2] = "alloc_page"; NAMES[3] = "mark_valid, mark_invalid"; NAMES[4] = "ftl_write"
  NAMES[5] = "gc_collect"; NAMES[6] = "gc"; NAMES[7] = "pick_greedy"; NAMES[8] = "pick_fifo"
  FUNCS[1] = "ftl_read()"; FUNCS[2] = "alloc_page()"; FUNCS[3] = "mark_valid(), mark_invalid()"; FUNCS[4] = "ftl_write()"
  FUNCS[5] = "gc_collect()"; FUNCS[6] = "gc()"; FUNCS[7] = "pick_greedy()"; FUNCS[8] = "pick_fifo()"
  NAMES["Q1"] = "ftl_wearstat"; NAMES["Q2"] = "wear_level"
  FUNCS["Q1"] = "ftl_wearstat()"; FUNCS["Q2"] = "wear_level()"
  # TODO n calls the functions of these TODOs (its tests cannot pass without them)
  DEPS[4] = "2 3"; DEPS[5] = "2 3"; DEPS[6] = "2 3 4 5"; DEPS[8] = "1 2 3 4 5 6"
  DEPS["Q1"] = "2 3 5"; DEPS["Q2"] = "2 3 4 5 6"
  if (res != "") {
    while ((getline line < res) > 0) {
      split(line, f, " ")
      ST[f[1]] = f[2]
      INFO[f[1]] = substr(line, length(f[1]) + length(f[2]) + 3)
    }
    close(res)
  }
}

{ RAW[++nraw] = $0 }

END {
  if (summary) show_summary()
  else if (wearchecks) wear_checks()
  else check_todo()
}

function lbl(n) { return (n ~ /^[0-9]+$/) ? "TODO " n : n }

function labels(list,   a, m, k, t, q) {
  m = split(list, a, " ")
  t = ""; q = ""
  for (k = 1; k <= m; k++) {
    if (a[k] ~ /^[0-9]+$/) t = t (t == "" ? "" : ", ") a[k]
    else q = q ", " a[k]
  }
  t = (t != "" ? "TODO " t : "") q
  sub(/^, /, "", t)
  return t
}

function startswith(s, p) { return substr(s, 1, length(p)) == p }

function strip(s) {
  gsub(/^[ \t\f\v]+/, "", s)
  gsub(/[ \t\f\v]+$/, "", s)
  return s
}

function spaces(k,   s) { s = ""; while (k-- > 0) s = s " "; return s }
function ljust(s, w) { return length(s) >= w ? s : s spaces(w - length(s)) }
function rjust(s, w) { return length(s) >= w ? s : spaces(w - length(s)) s }

# The console as the boot left it (as in ftljudge.awk).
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
  n = split(t, L, "\n")
  if (n > 0 && L[n] == "") n--
  NL = n
  for (i = 1; i <= NL; i++) {
    gsub(/\033\[[0-9;?]*[a-zA-Z]/, "", L[i])
    gsub(/\033c/, "", L[i])
    gsub(/\r/, "", L[i])
    if (L[i] ~ /^ ffffffff[0-9a-f ]*/) L[i] = ""
    sub(/qemu-system-[^ \t]+: terminating.*/, "", L[i])
  }
}

# Split text at spaces into W[1..NW]: the first line at most width
# characters, the others at most rest (0: width).
function wrap(text, width, rest,   words, nw, k, cur, w, word) {
  nw = split(text, words, / /)
  if (nw == 0) { nw = 1; words[1] = "" }
  NW = 0; cur = ""; w = width
  for (k = 1; k <= nw; k++) {
    word = words[k]
    if (cur != "" && length(cur) + 1 + length(word) > w) {
      W[++NW] = cur
      cur = word
      w = rest ? rest : width
    } else
      cur = (cur != "") ? cur " " word : word
  }
  W[++NW] = cur
}

function show_head(n, count, word,   head) {
  head = "  [" n "] "
  print head ljust(FUNCS[n], COL - 8 - length(head)) rjust(count, 6) "  " word
}

# '      1-1 <name> .... PASS', the name wrapped so that the word is in COL.
function show_test(first, word,   s, ident, name, pad, i, text) {
  s = substr(first, 6)
  ident = substr(s, 1, index(s, ":") - 1)
  name = substr(s, length(ident) + 3)
  wrap(name, COL - 8 - length(ident) - 1, 0)
  pad = spaces(length(ident) + 1)
  for (i = 1; i <= NW; i++) {
    text = (i == 1 ? ident " " : pad) W[i]
    print "      " (i == NW ? ljust(text, COL - 6) word : text)
  }
}

# '        label:    text', wrapped at WIDTH under the text.
function show_detail(label, text, indent, cont,   field, i) {
  if (indent == "") indent = 8
  field = (label != "check") ? ljust(label ":", 10) : "check: "
  if (cont) field = spaces(length(field))
  wrap(text, WIDTH - indent - length(field), 0)
  print spaces(indent) field W[1]
  for (i = 2; i <= NW; i++) print spaces(indent + length(field)) W[i]
}

# The test blocks of the output: B[b, 1..BN[b]], b = 1..NB.
function blocks(   i, l, cur) {
  NB = 0; cur = 0
  for (i = 1; i <= NT; i++) {
    l = T[i]
    if (startswith(l, "  #")) continue
    if (startswith(l, "TEST ")) {
      cur = ++NB
      BN[cur] = 1; B[cur, 1] = l
    } else if (cur && startswith(l, "  ")) {
      B[cur, ++BN[cur]] = l
      if (startswith(l, "  -> ")) cur = 0
    }
  }
}

function show_block(b, details, nstopped,   last, done, ok, i, l, label, prev, check, k) {
  last = B[b, BN[b]]
  done = startswith(last, "  -> ")
  ok = done && last == "  -> OK"
  show_test(B[b, 1], ok ? "PASS" : "FAIL")
  if (!(details || !ok)) return
  check = ""; prev = ""
  for (i = 2; i <= BN[b]; i++) {
    l = B[b, i]
    if (!match(l, /^  (input|expected|yours|check): +/)) continue
    label = substr(l, 3, index(l, ":") - 3)
    if (ok && details == 2 && label != "expected" && label != "yours") continue
    if (label == "check") check = substr(l, RLENGTH + 1)
    else show_detail(label, substr(l, RLENGTH + 1), 8, label == prev)
    prev = label
  }
  if (nstopped >= 0) {
    show_detail("yours", "the kernel stopped during this test:")
    for (k = 1; k <= nstopped; k++) print spaces(18) "| " STOPPED[k]
  }
  if (check != "") show_detail("check", check, 6)
}

# The lines of the tests of one TODO.  Returns 1 if it showed the test
# that was running when the kernel stopped.
function show_tests(details,   b, last, start, rest, n, i, k, ns) {
  blocks()
  for (b = 1; b <= NB; b++) {
    ns = -1
    last = B[b, BN[b]]
    if (b == NB && !startswith(last, "  -> ")) {
      start = index(TT, last) + length(last)
      n = split(substr(TT, start), rest, "\n")
      ns = 0
      for (i = 1; i <= n && ns < 8; i++) {
        if (strip(rest[i]) == "") continue
        STOPPED[++ns] = rest[i]
      }
    }
    show_block(b, details, ns)
  }
  return NB > 0 && !startswith(B[NB, BN[NB]], "  -> ")
}

function in_list(x, list,   a, k, n) {
  n = split(list, a, " ")
  for (k = 1; k <= n; k++) if (a[k] == x) return 1
  return 0
}

# The TODOs that TODO n needs and that are not written yet.
function missing_deps(n, info,   a, k, m, d, set, out, x) {
  m = split(info, a, " ")
  for (k = 1; k <= m; k++) set[a[k]] = 1
  m = split(DEPS[n], a, " ")
  for (k = 1; k <= m; k++)
    if (ST[a[k]] == "notdone" || ST[a[k]] == "needs") set[a[k]] = 1
  out = ""
  for (x = 1; x <= 8; x++) if (x in set) out = out (out == "" ? "" : " ") x
  for (x = 1; x <= 2; x++) if (("Q" x) in set) out = out (out == "" ? "" : " ") "Q" x
  return out
}

function status(   i, h, m, ok, total, st, info, msg, k, a) {
  console_text()
  # the output of TODO n starts at "TODO n: <function>()"
  h = 0
  for (i = 1; i <= NL; i++) if (startswith(L[i], lbl(n) ": ")) { h = i; break }
  NT = 0; TT = ""
  for (i = (h ? h : 1); i <= NL; i++) { T[++NT] = L[i]; TT = TT L[i] "\n" }
  m = ""
  for (i = 1; i <= NT; i++)
    if (T[i] ~ ("^" lbl(n) " \\(.*\\): (PASS|FAIL)$")) { m = T[i]; break }
  if (m != "") {
    ok = 0; total = 0
    for (i = 1; i <= NT; i++) { if (T[i] == "  -> OK") ok++; if (startswith(T[i], "TEST ")) total++ }
    st = (m ~ /: PASS$/ && ok == total) ? "pass" : "fail"
    info = ok "/" total
  } else if (how == "panic") {
    msg = "?"
    for (i = 1; i <= NT; i++) if ((k = index(T[i], "panic: ")) > 0) { msg = strip(substr(T[i], k + 7)); break }
    if (match(msg, /^TODO Q?[0-9]: [A-Za-z0-9_]+/)) {
      split(substr(msg, RSTART, RLENGTH), a, " ")
      sub(/:$/, "", a[2])
      k = a[2]
      if (k == n) { st = "notdone"; info = "" }
      else if (in_list(k, DEPS[n])) { st = "needs"; info = k }
      else { st = "fail"; info = "it called " a[3] "() (" lbl(k) "), which it should not call here" }
    } else {
      if (msg == "flash")         # the device: the reason is on the line "flash: ..." before
        for (i = 1; i <= NT; i++) if (T[i] ~ /^flash: (flash_[A-Za-z0-9_]+\(|runaway: )/) msg = strip(substr(T[i], 8))
      st = "fail"; info = "the kernel panicked: " msg
    }
  } else if (how == "stalled") { st = "fail"; info = "it stopped making progress (no output for " IDLE " s): an endless loop?" }
  else if (how == "runaway") { st = "fail"; info = "it printed without end (more than 1 MB of output): an endless loop?" }
  else if (how == "reboot") { st = "fail"; info = "the machine rebooted by itself (a kernel stack overflow? e.g. endless recursion)" }
  else { st = "fail"; info = "the test stopped without a result" }

  ST[n] = st; INFO[n] = info
}

function check_todo(   i, word, st, info, pm, shown, count) {
  status()
  st = ST[n]; info = INFO[n]
  if (res != "") { print n " " st " " info >> res; close(res) }

  count = (st == "pass" || (st == "fail" && info ~ /^[0-9]+\/[0-9]+$/)) ? info : ""
  if (st == "pass") word = "PASS"
  else if (st == "fail") word = "FAIL"
  else if (st == "notdone") word = "not done"
  else word = "needs " labels(missing_deps(n, info))
  show_head(n, count, word)
  if (st == "pass" || st == "fail") {
    shown = show_tests(details)
    if (count == "" && !(shown && startswith(info, "the kernel panicked")))
      show_detail("error", info, 6)
  } else {
    pm = "TODO"
    for (i = 1; i <= NT; i++)
      if (match(T[i], /panic: TODO Q?[0-9]: [A-Za-z0-9_]+/)) { pm = substr(T[i], RSTART + 7, RLENGTH - 7); break }
    print "      the kernel stopped at panic(\"" pm "\"): " (st == "notdone" ? "write " lbl(n) : lbl(n) " calls it")
  }
}

function show_summary(   nt, t, k, n, st, info, word, bad, a, m, j, d) {
  print ""
  print "logtest-check summary"
  nt = split(todos, t, " ")
  for (k = 1; k <= nt; k++) {
    n = t[k]; st = ST[n]; info = INFO[n]
    if (st == "pass") word = "PASS (" info ")"
    else if (st == "notdone") word = "not done"
    else if (st == "needs") word = "needs " labels(missing_deps(n, info))
    else {
      word = lbl(n) " failed" (info ~ /^[0-9]+\/[0-9]+$/ ? " (" info ")" : ": " info)
      bad = ""; d = 0
      m = split(DEPS[n], a, " ")
      for (j = 1; j <= m; j++) if (ST[a[j]] == "fail") { bad = bad (bad == "" ? "" : " ") a[j]; d++ }
      if (d) word = word " -- " labels(bad) " also failed: fix " (d == 1 ? "it" : "them") " first"
    }
    print "  " ljust(lbl(n), 6) "  " dots(NAMES[n] " ", 28) " " word
  }
  print "(check gives no points; it shows which TODOs are right.  The graded tests: make logtest1, make logtest2)"
}

function nonum(s) {
  gsub(/Q[12] \([0-9]\)[:,] */, "", s)
  gsub(/Q[12]: /, "", s)
  gsub(/R[0-9]+: /, "", s)
  gsub(/ \[R[0-9]+\]/, "", s)
  gsub(/ \(R[0-9]+(, R[0-9]+)*\)/, "", s)
  gsub(/\(R[0-9]+(, R[0-9]+)*: /, "(", s)
  return s
}

function wear_head(id, name, word,   t) {
  t = "TEST " id " " name
  print ljust(t, 72) word
}

function wear_lines(label, arr, cnt,   k) {
  for (k = 1; k <= cnt; k++) print "    " (k == 1 ? ljust(label ":", 10) : spaces(10)) arr[k]
}

function wear_checks(   st, info, b, i, l, last, done, ok, id, name, s, label, text, wexp, ny, np, Y, P, hint, always, start, rest, nr, k, allok, m) {
  status()
  st = ST[n]; info = INFO[n]
  blocks()
  allok = (st == "pass")
  for (b = 1; b <= NB; b++) {
    last = B[b, BN[b]]
    done = startswith(last, "  -> ")
    ok = done && last == "  -> OK"
    s = substr(B[b, 1], 6)
    id = substr(s, 1, index(s, ":") - 1)
    name = substr(s, length(id) + 3)
    wexp = ""; ny = 0; np = 0; hint = ""
    for (i = 2; i <= BN[b]; i++) {
      l = B[b, i]
      if (!match(l, /^  (input|expected|yours|print|check): +/)) continue
      label = substr(l, 3, index(l, ":") - 3)
      text = substr(l, RLENGTH + 1)
      if (label == "expected") wexp = (wexp == "" ? "" : wexp " ") text
      else if (label == "yours") Y[++ny] = text
      else if (label == "print") P[++np] = text
      else if (label == "check") hint = (hint == "" ? "" : hint " ") text
    }
    always = (wexp ~ /^erase count: /)
    if (!done) {                       # the kernel stopped in this test
      ok = 0
      start = index(TT, last) + length(last)
      nr = split(substr(TT, start), rest, "\n")
      for (k = 1; k <= nr && ny < 8; k++) {
        if (strip(rest[k]) == "" || rest[k] ~ /^ ?[0-9a-f]+( [0-9a-f]+)+ *$/) continue
        m = rest[k]; sub(/^lapicid [0-9]+: /, "", m)
        Y[++ny] = m
      }
      if (st == "notdone") hint = n " (" NAMES[n] ") is not done yet"
      else if (st == "needs") hint = "this test needs " labels(info) ", not written yet"
      else hint = info
    }
    wear_head(id, name, ok ? "PASS" : "FAIL")
    if (!ok || always) print "    " ljust("expected:", 10) wexp
    wear_lines("yours", P, np)
    if (!ok || always) {
      if (np == 0) wear_lines("yours", Y, ny)
      else for (k = 1; k <= ny; k++) print "    " spaces(10) Y[k]
    }
    if (!ok && hint != "") print "    " ljust("hint:", 10) nonum(hint)
  }
  if (NB == 0 && !allok) {             # no test ran at all
    wear_head(n, "(" NAMES[n] ")", "FAIL")
    if (st == "notdone") print "    " ljust("hint:", 10) n " (" NAMES[n] ") is not done yet"
    else print "    " ljust("hint:", 10) (info == "" ? "the tests did not run (see ftlout/check-" n ".log)" : info)
  }
  print (allok ? "OK" : "FAIL") > out; close(out)
}

function dots(s, w) { while (length(s) < w) s = s "."; return s }
