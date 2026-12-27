#!/usr/bin/env bash
# The background-program commands with real processes (SPEC §10.1, Linux).
#
#   bash tests/pm/run.sh CSTAR WORKDIR [CHECK...]
#
# Prints `PASS name` or `FAIL name` with indented details. The checks run at
# the same time, each with its own state folder below WORKDIR. They wait for
# conditions with a deadline, never for a fixed time. At the end no process
# with one of those state folders in its environment may be left; if there is
# one it is ended and reported.
cstar="$(realpath "$1")"
work="$(realpath "$2")"
shift 2
here="$(cd "$(dirname "$0")" && pwd)"
all="pm_detach pm_crash pm_give_up pm_stop pm_restart pm_logs pm_follow pm_names pm_parallel pm_damaged pm_boot pm_boot_errors"

ours() { grep -lsaz "^XDG_STATE_HOME=$work/" /proc/[0-9]*/environ 2>/dev/null | cut -d/ -f3; }
cleanup() {
  local p
  # The checks first (only when interrupted), so that none starts more.
  for p in $(jobs -p); do kill -KILL "$p" 2>/dev/null; done
  # Again until none is found: one that is just being killed may have started
  # another after the list was made.
  local left try
  for ((try = 0; try < 100; try++)); do
    left=0
    for p in $(ours); do
      [ "$p" != "$BASHPID" ] && kill -KILL "$p" 2>/dev/null && left=1
    done
    [ "$left" -eq 0 ] && break
    sleep 0.05
  done
}
trap cleanup EXIT

note() { detail+="  $*"$'\n'; }
# until_ok SECONDS COMMAND...: true once COMMAND succeeds
until_ok() {
  local end=$((SECONDS + $1))
  shift
  until "$@"; do
    [ "$SECONDS" -ge "$end" ] && return 1
    sleep 0.05
  done
}
# expect STATUS TEXT COMMAND...: exit status, and TEXT in what it prints
expect() {
  local want=$1 text=$2 out rc
  shift 2
  out="$("$@" 2>&1 </dev/null)"
  rc=$?
  [ "$rc" -eq "$want" ] || note "$*: exit $rc instead of $want: $out"
  case "$out" in *"$text"*) ;; *) note "$*: printed '$out', not '$text'" ;; esac
}
col() { "$cstar" list | awk -v n="$1" -v c="$2" '$1 == n { print $c }'; }
is() { [ "$(col "$1" "$2")" = "$3" ]; }             # is NAME COLUMN VALUE
# A process that ended but was not collected (a container's init may not) is gone.
gone() { ! grep -qs '^State:[[:space:]]*[^ZX[:space:]]' "/proc/$1/status"; }
logged() { "$cstar" logs "$1" -n 100000 | grep -qF -- "$2"; } # logged NAME TEXT
other_pid() { local p; p="$(col "$1" 3)"; [ -n "$p" ] && [ "$p" != - ] && [ "$p" != "$2" ]; }
get() { python3 -c 'import sys, urllib.request as u; print(u.urlopen("http://127.0.0.1:%s/" % sys.argv[1], timeout=5).read().decode())' "$1"; }
port() { "$cstar" logs "$1" -n 1000 | sed -n 's/^port //p' | tail -n 1; }

pm_detach() {
  cp "$here/server.cst" api.cst
  echo marked >marker.txt
  # Started in a session of its own, which then ends with all it contains.
  { PM_PROBE=seen setsid bash -c '"$1" start api.cst 8080 "two words" --name; echo "rc $?"; kill -KILL -- -$$' \
    x "$cstar" >start.txt 2>&1 </dev/null; } 2>/dev/null # the shell reports "Killed"
  grep -qx "started 'api'" start.txt && grep -qx "rc 0" start.txt || note "start printed: $(cat start.txt)"
  until_ok 10 logged api "port " || note "no port in the log"
  local answer
  answer="$(get "$(port api)")"
  [ "$answer" = "[8080, two words, --name] marked seen" ] || note "the server answered: $answer"
  local pid
  pid="$(col api 3)"
  [ "$(ps -o tty= -p "$pid" | tr -d ' ')" = "?" ] || note "the program has a terminal"
  expect 1 "app 'api' is already running (cstar restart api)" "$cstar" start api.cst
  expect 1 "app 'api' is already running (cstar restart api)" "$cstar" start API
  printf 'print(undefined_thing)\n' >bad.cst
  expect 1 "undefined" "$cstar" start bad.cst
  expect 1 "no app named 'bad'" "$cstar" stop bad
  [ -e "$XDG_STATE_HOME/cstar/apps/bad" ] && note "a program that does not compile left a folder"
  expect 0 "deleted 'api'" "$cstar" delete api
  gone "$pid" || note "delete left the program"
}

pm_crash() {
  cp "$here/ticker.cst" t.cst
  expect 0 "started 't'" "$cstar" start t.cst
  local pid supervisor
  pid="$(col t 3)"
  kill -KILL "$pid"
  until_ok 10 other_pid t "$pid" || note "not started again after SIGKILL"
  until_ok 10 is t 5 1 || note "restarts: $(col t 5)"
  logged t "ended by signal 9; starting again in 0.1 s" || note "the log does not say why"
  # The program never outlives its supervisor.
  pid="$(col t 3)"
  supervisor="$(ps -o ppid= -p "$pid" | tr -d ' ')"
  kill -KILL "$supervisor"
  until_ok 5 gone "$pid" || note "the program outlived its supervisor"
  is t 2 stopped || note "status after the supervisor was killed: $(col t 2)"
  expect 0 "started 't'" "$cstar" start t
  # SIGTERM to the supervisor (logout, shutdown) is a stop.
  pid="$(col t 3)"
  kill -TERM "$(ps -o ppid= -p "$pid" | tr -d ' ')"
  until_ok 5 is t 2 stopped || note "status after SIGTERM: $(col t 2)"
  gone "$pid" || note "SIGTERM to the supervisor left the program"
  # Exit code 0 is not a crash.
  echo 'print("bye")' >once.cst
  expect 0 "started 'once'" "$cstar" start once.cst
  until_ok 5 is once 2 finished || note "status after exit 0: $(col once 2)"
  is once 5 0 || note "a finished program was started again"
}

pm_give_up() {
  cp "$here/crash.cst" c.cst
  expect 0 "started 'c'" "$cstar" start c.cst
  until_ok 5 is c 2 waiting || note "never waiting"
  until_ok 60 is c 2 failed || note "status: $(col c 2)"
  is c 5 7 || note "restarts: $(col c 5) instead of 7"
  local n
  n="$("$cstar" logs c -n 1000 | grep -c '^crashing$')"
  [ "$n" -eq 8 ] || note "ran $n times instead of 8"
  logged c "8 times in a row" || note "the log does not say why"
  # A stop between two runs ends the series.
  expect 0 "started 'c'" "$cstar" start c
  until_ok 20 logged c "starting again in 1.6 s" || note "no fifth crash"
  expect 0 "stopped 'c'" "$cstar" stop c
  is c 2 stopped || note "status after stop: $(col c 2)"
}

pm_stop() {
  cp "$here/stubborn.cst" s.cst
  expect 0 "started 's'" "$cstar" start s.cst
  until_ok 10 logged s deaf || note "no output"
  local pid t0 took
  pid="$(col s 3)"
  t0=$(date +%s%N)
  expect 0 "stopped 's'" "$cstar" stop s
  took=$((($(date +%s%N) - t0) / 1000000))
  [ "$took" -ge 4500 ] || note "SIGKILL came after $took ms, before the program had its time"
  [ "$took" -le 12000 ] || note "stop took $took ms"
  group_gone() { ! ps -eo pgid=,stat= | awk -v g="$pid" '$1 == g && $2 !~ /^Z/ { f = 1 } END { exit !f }'; }
  until_ok 2 group_gone || note "processes of the group are left"
  expect 0 "app 's' is not running" "$cstar" stop s
  is s 2 stopped || note "status: $(col s 2)"
}

pm_restart() {
  mkdir -p project
  echo 'print("version 1 " + str(args()))' >project/v.cst
  cat "$here/ticker.cst" >>project/v.cst
  (cd project && "$cstar" start --name web v.cst a b) >/dev/null || note "start failed"
  until_ok 10 logged web "version 1 [a, b]" || note "version 1 did not run"
  local pid
  pid="$(col web 3)"
  sed -i 's/version 1/version 2/' project/v.cst
  # From another folder: its own folder and arguments are kept.
  expect 0 "restarted 'web'" "$cstar" restart web
  gone "$pid" || note "the old program is left"
  until_ok 10 logged web "version 2 [a, b]" || note "version 2 did not run"
  pid="$(col web 3)"
  echo 'this is not cstar (' >>project/v.cst
  expect 1 "error" "$cstar" restart web
  is web 3 "$pid" || note "a restart that did not compile touched the running program"
  [ "$(ls "$XDG_STATE_HOME/cstar/apps/web" | grep -c '^app-')" -eq 1 ] || note "binaries were left"
  expect 0 "stopped 'web'" "$cstar" stop web
}

pm_logs() {
  cp "$here/ticker.cst" t.cst
  cp "$here/order.cst" o.cst
  expect 0 "started 't'" "$cstar" start t.cst
  until_ok 10 logged t "tick 3" || note "a running program's lines do not reach the log"
  expect 0 "stopped 't'" "$cstar" stop t
  local n
  # Nothing printed before the end is lost: the numbers have no gap.
  n="$("$cstar" logs t -n 100000 | sed -n 's/^tick //p' | awk '$1 != NR { bad = 1 } END { print bad ? "gap" : "ok" }')"
  [ "$n" = ok ] || note "tick numbers have a gap"
  [ "$("$cstar" logs t -n 2 | wc -l)" -eq 2 ] || note "-n 2 did not print 2 lines"
  [ "$("$cstar" logs t -n 0 | wc -c)" -eq 0 ] || note "-n 0 printed something"
  expect 0 "started 'o'" "$cstar" start o.cst
  until_ok 5 is o 2 finished || note "o: $(col o 2)"
  [ "$("$cstar" logs o | grep -v '^\[cstar\]' | tr '\n' ',')" = "out 1,err 1,out 2,err 2," ] ||
    note "order: $("$cstar" logs o)"
  # Without the manager, output to a pipe is still written in blocks.
  "$cstar" build t.cst -o t.bin
  timeout 1 ./t.bin | cat >plain.txt
  [ -s plain.txt ] && note "a program that was not started by the manager is unbuffered"
  CSTAR_UNBUFFERED=1 timeout 1 ./t.bin | cat >plain.txt
  [ -s plain.txt ] || note "CSTAR_UNBUFFERED=1 has no effect"
}

pm_follow() {
  cp "$here/flood.cst" f.cst
  expect 0 "started 'f'" "$cstar" start f.cst
  "$cstar" logs f -n 1000000 -f >followed.txt &
  local follower=$!
  # The second rotation deletes the first lines, so the flood begins only when
  # the follower is there: it has printed the supervisor's "started".
  until_ok 20 test -s followed.txt || note "the follower printed nothing"
  touch go
  until_ok 60 grep -q "^flood done" followed.txt || note "the end was not followed"
  kill "$follower"
  wait "$follower" 2>/dev/null
  local n
  n="$(sed -n 's/^line \([0-9]*\) .*/\1/p' followed.txt | awk '$1 != NR { print "line " NR " is " $1; exit } END { if (NR != 500000) print NR " lines" }' | head -n 1)"
  [ -z "$n" ] || note "followed across two rotations: $n"
  local size
  for size in $(stat -c %s "$XDG_STATE_HOME"/cstar/apps/f/log*); do
    [ "$size" -lt 13000000 ] || note "a log of $size bytes"
  done
  [ "$(ls "$XDG_STATE_HOME"/cstar/apps/f | grep -c '^log')" -eq 2 ] || note "not two logs"
  expect 0 "deleted 'f'" "$cstar" delete f
}

pm_names() {
  expect 0 "no apps" "$cstar" list
  expect 1 "no app named 'nope'" "$cstar" stop nope
  expect 1 "no app named 'nope'" "$cstar" start nope
  expect 1 "no app named '../x'" "$cstar" delete ../x
  expect 2 "no source file given and ./index.cst does not exist" "$cstar" start
  echo 'print(1)' >a.cst
  local bad
  for bad in "" "../x" "a/b" ".x" "-x" "x." "con" "NUL.txt" "com1" "a b" "$(printf 'x%.0s' $(seq 65))"; do
    expect 2 "invalid app name '$bad'" "$cstar" start --name "$bad" a.cst
  done
  expect 2 "'--name' requires a name" "$cstar" start --name
  expect 2 "unknown option '--what'" "$cstar" start --what a.cst
  expect 2 "'stop' requires an app name" "$cstar" stop
  expect 2 "'stop' takes one app name" "$cstar" stop a b
  expect 2 "'-n' requires a number of lines" "$cstar" logs a -n x
  expect 2 "'list' takes no arguments" "$cstar" list a
  expect 2 "source path must end with '.cst': 'dir/x.py'" "$cstar" start dir/x.py
  expect 2 "rename it to 'a.cst'" "$cstar" start a.pen
  expect 0 "started 'a'" "$cstar" start a.cst
  until_ok 5 is a 2 finished || note "a: $(col a 2)"
  mkdir other
  cp a.cst other/
  expect 1 "already exists for '$PWD/a.cst'" "$cstar" start other/a.cst
  expect 0 "started 'a'" "$cstar" start ./a.cst ||
    note "the same file under another spelling"
  expect 0 "deleted 'a'" "$cstar" delete A
  [ -z "$(ls "$XDG_STATE_HOME/cstar/apps")" ] || note "delete left a folder"
  [ "$(stat -c %a "$XDG_STATE_HOME/cstar")" = 700 ] || note "the state folder is open to others"
}

pm_parallel() {
  cp "$here/ticker.cst" p.cst
  "$cstar" start p.cst >/dev/null
  local i pids="" n
  for i in 1 2 3; do
    "$cstar" start p.cst >/dev/null 2>&1 & pids+=" $!"
    "$cstar" stop p >/dev/null 2>&1 & pids+=" $!"
    "$cstar" restart p >/dev/null 2>&1 & pids+=" $!"
    "$cstar" list >/dev/null 2>&1 & pids+=" $!"
  done
  wait $pids
  n="$(ps -eo args= | grep -c "^$XDG_STATE_HOME/cstar/apps/p/app-")"
  [ "$n" -le 1 ] || note "$n programs for one app"
  # From the start of the line: this grep has the word in its arguments too.
  n="$(grep -lsaz "^XDG_STATE_HOME=$XDG_STATE_HOME\$" /proc/[0-9]*/environ 2>/dev/null | cut -d/ -f3 |
    xargs -r -n1 ps -o args= -p 2>/dev/null | grep -c '^cstar --supervise-app ')"
  [ "$n" -le 1 ] || note "$n supervisors for one app"
  "$cstar" start p >/dev/null 2>&1
  is p 2 running || note "status: $(col p 2)"
  ! gone "$(col p 3)" || note "list shows a process that is not there"
  expect 0 "stopped 'p'" "$cstar" stop p
}

pm_damaged() {
  cp "$here/ticker.cst" d.cst
  expect 0 "started 'd'" "$cstar" start d.cst
  local dir="$XDG_STATE_HOME/cstar/apps/d" pid
  pid="$(col d 3)"
  head -c 20 /dev/urandom >"$dir/status"
  is d 2 running || note "damaged status file: $("$cstar" list 2>&1)"
  rm "$dir/status"
  is d 2 running || note "no status file: $("$cstar" list 2>&1)"
  expect 0 "stopped 'd'" "$cstar" stop d
  gone "$pid" || note "stop left the program"
  # Settings that were cut short are no app; a new start repairs them.
  head -c 30 "$dir/settings" >cut && cp cut "$dir/settings"
  expect 0 "no apps" "$cstar" list
  expect 1 "no app named 'd'" "$cstar" start d
  expect 0 "started 'd'" "$cstar" start d.cst
  echo mine >"$dir/notes.txt"
  expect 0 "deleted 'd'" "$cstar" delete d
  [ -f "$dir/notes.txt" ] || note "delete removed a file that is not its own"
}

# Recording stand-ins for systemd, so that no check changes the login setup of
# the machine it runs on. `touch fail-WORD` makes calls with that word fail.
stand_ins() {
  mkdir -p bin
  cat >bin/systemctl <<EOF
#!/bin/sh
echo "\${0##*/} \$*" >>"$PWD/calls"
for word in "\$@"; do
  if [ -e "$PWD/fail-\$word" ]; then echo "refused \$word"; exit 1; fi
done
case "\$*" in
  *show-user*) if [ -e "$PWD/lingers" ]; then echo Linger=yes; else echo Linger=no; fi ;;
  *enable-linger*) touch "$PWD/lingers" ;;
esac
EOF
  chmod +x bin/systemctl
  cp bin/systemctl bin/loginctl
  export PATH="$PWD/bin:$PATH" XDG_CONFIG_HOME="$PWD/config dir/100%"
  unit="$XDG_CONFIG_HOME/systemd/user/cstar-apps.service"
}
# What systemd would run for the unit, without the variables of this shell.
boot() {
  python3 - "$unit" <<'EOF'
import shlex, subprocess, sys
line = next(l for l in open(sys.argv[1]) if l.startswith("ExecStart="))
words = shlex.split(line[len("ExecStart="):].replace("%%", "%").replace("$$", "$"))
sys.exit(subprocess.run(words, env={"PATH": "/nowhere", "HOME": "/nonexistent"}, stdin=subprocess.DEVNULL).returncode)
EOF
}

pm_boot() {
  stand_ins
  echo 'print("args " + str(args()))' >a.cst
  cat "$here/ticker.cst" >>a.cst
  cp "$here/ticker.cst" b.cst
  cp "$here/ticker.cst" c.cst
  "$cstar" start a.cst x "two words" >/dev/null
  "$cstar" start b.cst >/dev/null
  "$cstar" start c.cst >/dev/null
  is a 6 no || note "BOOT before enable: $(col a 6)"
  expect 0 "lingering is now on" "$cstar" enable a
  [ -f "$unit" ] || note "no unit file"
  grep -q "enable cstar-apps.service" calls || note "the unit was not enabled"
  is a 6 yes || note "BOOT after enable: $(col a 6)"
  [ "$("$cstar" enable A)" = "enabled 'a'" ] || note "a second enable says something else"
  "$cstar" enable b >/dev/null
  # Every way to start it again keeps the setting.
  "$cstar" restart a >/dev/null
  is a 6 yes || note "restart lost the setting"
  local app
  for app in a b c; do "$cstar" stop $app >/dev/null; done
  "$cstar" start a.cst x "two words" >/dev/null
  is a 6 yes || note "start with the file lost the setting"
  "$cstar" stop a >/dev/null
  is a 6 yes || note "stop lost the setting"
  # The boot: no compiler, and one source that no longer compiles.
  echo 'broken (' >>a.cst
  : >"$XDG_STATE_HOME/cstar/apps/a/log"
  boot >boot.txt 2>&1 || note "the boot failed: $(cat boot.txt)"
  is a 2 running || note "a after the boot: $(col a 2)"
  is b 2 running || note "b after the boot: $(col b 2)"
  is c 2 stopped || note "c is not enabled but is $(col c 2)"
  until_ok 10 logged a "args [x, two words]" || note "a lost its arguments"
  # Again, with everything running: nothing changes.
  local pid
  pid="$(col a 3)"
  boot >boot.txt 2>&1
  is a 3 "$pid" || note "a second boot command replaced a running app"
  expect 0 "disabled 'a'" "$cstar" disable a
  is a 3 "$pid" || note "disable touched the running app"
  [ -f "$unit" ] || note "the unit went while b is enabled"
  expect 0 "deleted 'b'" "$cstar" delete b
  [ -e "$unit" ] && note "the unit is left without an enabled app"
  expect 0 "disabled 'a'" "$cstar" disable a
  expect 0 "enabled 'c'" "$cstar" enable c
  expect 0 "disabled 'c'" "$cstar" disable c
  [ -e "$unit" ] && note "the unit is left after the last disable"
}

pm_boot_errors() {
  stand_ins
  cp "$here/ticker.cst" a.cst
  cp "$here/ticker.cst" b.cst
  "$cstar" start a.cst >/dev/null
  "$cstar" start b.cst >/dev/null
  expect 1 "no app named 'nope'" "$cstar" enable nope
  expect 2 "'enable' requires an app name" "$cstar" enable
  expect 2 "'disable' takes one app name" "$cstar" disable a b
  local word
  for word in show-environment enable enable-linger; do
    touch "fail-$word"
    expect 1 "error: cannot start apps with the computer: " "$cstar" enable a
    is a 6 no || note "enabled although $word failed"
    [ -e "$unit" ] && note "a unit is left although $word failed"
    rm "fail-$word"
  done
  # A failure for one app leaves the entry of another.
  "$cstar" enable b >/dev/null
  touch fail-enable
  expect 1 "systemctl: refused enable" "$cstar" enable a
  [ -f "$unit" ] || note "a failed enable removed the entry of another app"
  rm fail-enable
  # An app that can't start does not keep the next one from starting.
  "$cstar" enable a >/dev/null
  "$cstar" stop a >/dev/null
  "$cstar" stop b >/dev/null
  rm "$XDG_STATE_HOME"/cstar/apps/a/app-*
  boot >boot.txt 2>&1 || note "one bad app made the boot command fail"
  is a 2 failed || note "a without its program: $(col a 2)"
  logged a "cannot start the program" || note "a's log does not say why"
  is b 2 running || note "b was not started: $(col b 2)"
  # At the same time: the entry is there exactly when an app is enabled.
  local i pids
  for i in 1 2 3 4 5; do
    pids=""
    "$cstar" enable a >/dev/null 2>&1 & pids+=" $!"
    "$cstar" disable a >/dev/null 2>&1 & pids+=" $!"
    "$cstar" disable b >/dev/null 2>&1 & pids+=" $!"
    "$cstar" enable b >/dev/null 2>&1 & pids+=" $!"
    wait $pids
    if is a 6 yes || is b 6 yes; then
      [ -f "$unit" ] || note "round $i: an app is enabled without a unit"
    else
      [ -e "$unit" ] && note "round $i: a unit without an enabled app"
    fi
  done
}

one() {
  detail=""
  mkdir -p "$work/$1/cwd"
  export XDG_STATE_HOME="$work/$1/state"
  cd "$work/$1/cwd" || exit 1
  "$1"
  local app p left
  for app in $("$cstar" list | awk 'NR > 1 { print $1 }'); do "$cstar" delete "$app" >/dev/null; done
  left=""
  for p in $(grep -lsaz "^XDG_STATE_HOME=$XDG_STATE_HOME\$" /proc/[0-9]*/environ 2>/dev/null | cut -d/ -f3); do
    # Not this script's own subshells, which have it in their memory only.
    kill -0 "$p" 2>/dev/null && left+=" $(ps -o pid=,args= -p "$p")"
  done
  [ -z "$left" ] || note "processes left:$left"
  if [ -z "$detail" ]; then echo "PASS $1"; else printf 'FAIL %s\n%s' "$1" "$detail"; fi
}

checks="${*:-$all}"
for c in $checks; do
  one "$c" >"$work/$c.result" 2>&1 &
done
wait
for c in $checks; do cat "$work/$c.result"; done
