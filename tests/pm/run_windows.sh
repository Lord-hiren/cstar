#!/usr/bin/env bash
# The background-program commands on Windows (SPEC §10.1), with real processes.
#
#   bash tests/pm/run_windows.sh WORKDIR CHECK...
#
# Called by tests/run_tests_windows.sh, from WSL or Git Bash; it needs that
# script's win_cstar function and CSTAR_* variables. Each check writes its
# problems to WORKDIR/CHECK.detail, which is empty when it passed, and its
# commands to WORKDIR/CHECK.trace, whose end tells where it is. The checks
# run at the same time, each with its own state folder, and wait for conditions
# with a deadline, never for a fixed time. Only processes whose ids cstar
# printed, or that a check started itself, are ended. When the harness's time
# limit ends this script (SIGTERM), it deletes the apps first.
work="$(cd "$1" && pwd)"
shift
here="$(cd "$(dirname "$0")" && pwd)"

winpath() { if [ "$CSTAR_MODE" = native ]; then cygpath -w "$1"; else wslpath -w "$1"; fi; }
cstar() { win_cstar "$CSTAR_WIN_RUN/cache" "$CSTAR_WIN_RUN/tmp" "$@" </dev/null; }
ps1() { "$CSTAR_POWERSHELL" -NoProfile -Command "$1" </dev/null | tr -d '\r'; }

note() { detail+="  $*"$'\n'; }
until_ok() { # until_ok SECONDS COMMAND...
  local end=$((SECONDS + $1))
  shift
  until "$@"; do
    [ "$SECONDS" -ge "$end" ] && return 1
    sleep 0.1
  done
}
# expect STATUS TEXT ARGS...: exit status, and TEXT in what cstar prints. Its
# output goes to a file: pm_win_detach alone tests that a pipe is let go.
expect() {
  local want=$1 text=$2 rc
  shift 2
  cstar "$@" >said.txt 2>&1
  rc=$?
  [ "$rc" -eq "$want" ] || note "cstar $*: exit $rc instead of $want: $(head -n 5 said.txt)"
  grep -qF -- "$text" said.txt || note "cstar $*: printed '$(head -n 5 said.txt)', not '$text'"
}
col() { cstar list | tr -d '\r' | awk -v n="$1" -v c="$2" '$1 == n { print $c }'; }
is() { [ "$(col "$1" "$2")" = "$3" ]; }
logged() { cstar logs "$1" -n 100000 | grep -qF -- "$2"; }
other_pid() { local p; p="$(col "$1" 3)"; [ -n "$p" ] && [ "$p" != - ] && [ "$p" != "$2" ]; }
alive() { [ -n "$(ps1 "(Get-Process -Id $1 -ErrorAction SilentlyContinue).Id")" ]; }
gone() { ! alive "$1"; }
end_process() { ps1 "Stop-Process -Force -Id $1"; }
parent() { ps1 "(Get-CimInstance Win32_Process -Filter 'ProcessId=$1').ParentProcessId"; }

pm_win_detach() {
  cp "$here/server.cst" api.cst
  echo marked >marker.txt
  # A supervisor that kept this pipe open would keep `cat` waiting.
  (cstar start api.cst 8080 "two words" --name | cat >start.txt; touch piped) &
  until_ok 60 test -f piped || note "start's output pipe is still open"
  grep -q "started 'api'" start.txt || note "start printed: $(cat start.txt)"
  until_ok 20 logged api "port " || note "no port in the log: $(cstar logs api)"
  local port answer pid
  port="$(cstar logs api | tr -d '\r' | sed -n 's/^port //p' | tail -n 1)"
  answer="$("$CSTAR_PY" -c 'import sys, urllib.request as u; print(u.urlopen("http://127.0.0.1:%s/" % sys.argv[1], timeout=10).read().decode())' "$port" 2>&1 | tr -d '\r' | tail -n 1)"
  case "$answer" in
    "[8080, two words, --name] marked "*) ;;
    *) note "the server answered: $answer" ;;
  esac
  pid="$(col api 3)"
  expect 1 "app 'api' is already running (cstar restart api)" start API
  expect 1 "no app named 'nope'" stop nope
  expect 2 "invalid app name 'con'" start --name con api.cst
  expect 0 "deleted 'api'" delete api
  gone "$pid" || note "delete left the program"
  [ -e "$state/cstar/apps/api" ] && note "delete left: $(ls "$state/cstar/apps/api")"
}

pm_win_crash() {
  cp "$here/ticker.cst" t.cst
  expect 0 "started 't'" start t.cst
  local pid supervisor
  pid="$(col t 3)"
  end_process "$pid"
  until_ok 20 other_pid t "$pid" || note "not started again after its process was ended"
  is t 5 1 || note "restarts: $(col t 5)"
  logged t "starting again in 0.1 s" || note "the log does not say why: $(cstar logs t -n 5)"
  # The program never outlives its supervisor.
  pid="$(col t 3)"
  supervisor="$(parent "$pid")"
  if [ -z "$supervisor" ]; then
    note "no supervisor found for process $pid"
  else
    end_process "$supervisor"
    until_ok 10 gone "$pid" || note "the program outlived its supervisor"
    is t 2 stopped || note "status after the supervisor was ended: $(col t 2)"
  fi
  echo 'print("bye")' >once.cst
  expect 0 "started 'once'" start once.cst
  until_ok 10 is once 2 finished || note "status after exit 0: $(col once 2)"
}

pm_win_stop() {
  cp "$here/ticker.cst" t.cst
  cp "$here/crash.cst" c.cst
  expect 0 "started 't'" start t.cst
  until_ok 20 logged t "tick 3" || note "a running program's lines do not reach the log"
  local pid
  pid="$(col t 3)"
  expect 0 "stopped 't'" stop t
  gone "$pid" || note "stop left the program"
  is t 2 stopped || note "status: $(col t 2)"
  expect 0 "app 't' is not running" stop t
  # A stop between two runs ends the series.
  expect 0 "started 'c'" start c.cst
  until_ok 30 logged c "starting again in 1.6 s" || note "no fifth crash: $(cstar logs c -n 5)"
  expect 0 "stopped 'c'" stop c
  is c 2 stopped || note "status after a stop between runs: $(col c 2)"
}

pm_win_restart() {
  mkdir -p project
  echo 'print("version 1 " + str(args()))' >project/v.cst
  cat "$here/ticker.cst" >>project/v.cst
  (cd project && cstar start --name web v.cst a b) >said.txt 2>&1 || note "start: $(cat said.txt)"
  until_ok 20 logged web "version 1 [a, b]" || note "version 1 did not run"
  local pid
  pid="$(col web 3)"
  sed -i 's/version 1/version 2/' project/v.cst
  expect 0 "restarted 'web'" restart web
  gone "$pid" || note "the old program is left"
  until_ok 20 logged web "version 2 [a, b]" || note "version 2 did not run"
  pid="$(col web 3)"
  echo 'this is not cstar (' >>project/v.cst
  expect 1 "error" restart web
  is web 3 "$pid" || note "a restart that did not compile touched the running program"
  [ "$(ls "$state/cstar/apps/web" | grep -c '^app-')" -eq 1 ] || note "binaries were left"
}

pm_win_follow() {
  cp "$here/flood.cst" f.cst
  expect 0 "started 'f'" start f.cst
  # One PowerShell starts the follower and ends it. Start-Process hands on
  # PowerShell's own output too, so whoever reads that waits for the follower:
  # had PowerShell ended before it, this script would never go on.
  ps1 "\$f = Start-Process -PassThru -WindowStyle Hidden -FilePath '$(winpath "$CSTAR_WIN_EXE")' -ArgumentList 'logs f -n 1000000 -f' -RedirectStandardOutput followed.txt; \
    \$end = (Get-Date).AddSeconds(120); \
    while (\$f -and -not \$f.HasExited -and (Get-Date) -lt \$end -and (Get-Content followed.txt -Tail 1) -ne 'flood done') { Start-Sleep -Milliseconds 100 }; \
    if (\$f) { Stop-Process -Force -Id \$f.Id -ErrorAction SilentlyContinue }" &
  # The second rotation deletes the first lines, so the flood begins only when
  # the follower is there: it has printed the supervisor's "started". PowerShell
  # can need longer to start than the whole flood takes.
  until_ok 60 test -s followed.txt || note "the follower printed nothing"
  touch go
  wait $!
  local n
  grep -q "^flood done" followed.txt || note "the end was not followed"
  n="$(sed -n 's/^line \([0-9]*\) .*/\1/p' followed.txt | awk '$1 != NR { print "line " NR " is " $1; exit } END { if (NR != 500000) print NR " lines" }' | head -n 1)"
  [ -z "$n" ] || note "followed across two rotations: $n"
  [ "$(ls "$state/cstar/apps/f" | grep -c '^log')" -eq 2 ] || note "not two logs"
}

enter() { # enter CHECK: its folder and its apps, for the rest of this shell
  detail=""
  state="$work/$1/state"
  mkdir -p "$state" "$work/$1/cwd"
  cd "$work/$1/cwd" || exit 1
  if [ "$CSTAR_MODE" = native ]; then
    XDG_STATE_HOME="$(winpath "$state")"
  else
    XDG_STATE_HOME="$state"
    export WSLENV="$WSLENV:XDG_STATE_HOME/p"
  fi
  export XDG_STATE_HOME
}
delete_apps() {
  local app
  for app in $(cstar list | tr -d '\r' | awk 'NR > 1 { print $1 }'); do
    cstar delete "$app" >said.txt 2>&1 || note "delete $app: $(cat said.txt)"
  done
}

one() {
  enter "$1"
  exec 9>"$work/$1.trace"
  BASH_XTRACEFD=9
  set -x
  "$1"
  set +x
  delete_apps
  [ "$(cstar list | tr -d '\r')" = "no apps" ] || note "apps are left: $(cstar list)"
  printf '%s' "$detail" >"$work/$1.detail"
}

checks=("$@")
ended() {
  trap '' TERM
  kill $(jobs -p) 2>/dev/null
  wait
  for c in "${checks[@]}"; do
    [ -e "$work/$c.detail" ] || (enter "$c" && delete_apps) &
  done
  wait
  exit 1
}
trap ended TERM

for c in "${checks[@]}"; do
  one "$c" &
done
wait
