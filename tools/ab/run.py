#!/usr/bin/env python3
"""A/B runner: two cstar drivers, byte-identical outputs, interleaved timings.

Performance changes are validated A/B (docs/performance/optimization.md §9):
the program outputs of the old and the new driver must be byte-identical,
and the speed is compared as the minimum of interleaved, CPU-pinned runs.
This runner does both for any two drivers — typically A built in a git
worktree at the base commit and B = build/cstar
(docs/development/benchmarking.md § "A/B: two drivers").

Usage:
  python3 tools/ab/run.py --a DRIVER --b DRIVER [--cases] [--bench]
                          [--rounds N] [--timeout S] [--build-timeout S]
                          [--filter REGEX] [--jobs N]

  --cases   every tests/cases/*.cst, run the way tests/run_tests.sh runs it:
            from the repository root, `<driver> run tests/cases/X.cst`, stdin
            from X.in or /dev/null, each driver with its own XDG_CACHE_HOME.
            Stdout, stderr and the exit code must be byte-identical. A case
            that differs is run again under both drivers: when a driver
            disagrees with itself the case is reported UNSTABLE (its output
            depends on something other than the driver), otherwise DIFF.
            A run past --timeout is reported TIMEOUT for that driver. --jobs
            cases run at a time (default: one per CPU); a case's two drivers
            never overlap, because some cases write fixed names in /tmp.
  --bench   every benchmark program (bench/cases, bench/cases/m2b,
            bench/cases/varq, tools/hpcbench), built once per driver with
            `<driver> build`. Outputs are compared the same way (for the
            tools/hpcbench programs only the checksum line: their second
            line is the kernel time), then the programs run --rounds times,
            alternating which driver goes first, pinned with `taskset -c 0`
            when available. The table gives the minimum wall time, the
            minimum kernel time for programs that print one (tools/hpcbench),
            the speed-up (A / B: above 1 means B is faster) and the peak RSS.
  With neither --cases nor --bench, both run.

Exit status: 0 when no output differs, 1 on a difference, a TIMEOUT under
--bench or a program that cannot be built or run, 2 on a usage error. The
runner writes nothing into the repository; its temporary directory is
removed on exit, Ctrl-C and SIGTERM, and it stops only the processes it
started (each runs in its own session).
"""
import argparse
import concurrent.futures
import glob
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BENCH_DIRS = ["bench/cases", "bench/cases/m2b", "bench/cases/varq", "tools/hpcbench"]
KERNEL_DIR = "tools/hpcbench"   # programs whose line 2 is the kernel time

TMP = None          # the runner's temporary directory
CHILDREN = set()    # the processes currently running (each its own session)
LOCK = threading.Lock()
STOPPING = False    # set by cleanup(): a process started after it is killed


def cleanup():
    global STOPPING
    STOPPING = True
    for child in list(CHILDREN):    # no lock: a signal may interrupt its holder
        try:
            os.killpg(child.pid, signal.SIGKILL)
        except OSError:
            pass
    if TMP is not None:
        shutil.rmtree(TMP, ignore_errors=True)


def on_signal(signum, _frame):
    cleanup()
    name = "interrupted" if signum == signal.SIGINT else "terminated"
    print("FAIL: " + name, file=sys.stderr, flush=True)
    os._exit(1)


def run(cmd, cwd, env, stdin_path=None, timeout=None):
    """Run cmd in its own session; return (stdout, stderr, exit, wall,
    rusage) or None on timeout (the whole session is killed). The wait
    blocks in wait4, so the wall time has no polling error; a timer kills
    the session when the timeout passes."""
    with open(stdin_path or os.devnull, "rb") as fin, \
            tempfile.TemporaryFile(dir=TMP) as fout, \
            tempfile.TemporaryFile(dir=TMP) as ferr:
        expired = []

        def expire(pid):
            expired.append(True)
            try:
                os.killpg(pid, signal.SIGKILL)
            except OSError:
                pass
        t0 = time.monotonic()
        child = subprocess.Popen(cmd, cwd=cwd, env=env, stdin=fin,
                                 stdout=fout, stderr=ferr,
                                 start_new_session=True)
        with LOCK:
            CHILDREN.add(child)
        if STOPPING:
            os.killpg(child.pid, signal.SIGKILL)
        timer = None
        if timeout is not None:
            timer = threading.Timer(timeout, expire, (child.pid,))
            timer.daemon = True
            timer.start()
        _pid, status, ru = os.wait4(child.pid, 0)
        wall = time.monotonic() - t0
        if timer is not None:
            timer.cancel()
        with LOCK:
            CHILDREN.discard(child)
        code = child.returncode = os.waitstatus_to_exitcode(status)
        if expired:
            return None
        fout.seek(0)
        ferr.seek(0)
        return fout.read(), ferr.read(), code, wall, ru


def first_difference(a, b):
    """The first differing line of two byte strings, for the report."""
    la, lb = a.split(b"\n"), b.split(b"\n")
    for i in range(max(len(la), len(lb))):
        x = la[i] if i < len(la) else b"<end>"
        y = lb[i] if i < len(lb) else b"<end>"
        if x != y:
            return "line %d: A %r / B %r" % (i + 1, x[:120], y[:120])
    return "same lines, different bytes"


def describe(ra, rb):
    """Which streams differ between two (stdout, stderr, exit) results."""
    parts = []
    if ra[2] != rb[2]:
        parts.append("exit A %d / B %d" % (ra[2], rb[2]))
    if ra[0] != rb[0]:
        parts.append("stdout " + first_difference(ra[0], rb[0]))
    if ra[1] != rb[1]:
        parts.append("stderr " + first_difference(ra[1], rb[1]))
    return "; ".join(parts)


def same(ra, rb):
    return ra[:3] == rb[:3]


def run_cases(drivers, envs, args, pattern):
    if subprocess.call(["bash", "tests/ffi/build.sh"], cwd=ROOT) != 0:
        print("FAIL: cannot build the extern test library (tests/ffi/build.sh)",
              file=sys.stderr)
        return 1
    cases = sorted(glob.glob(os.path.join(ROOT, "tests", "cases", "*.cst")))
    cases = [c for c in cases if pattern.search(os.path.basename(c))]
    diffs, unstable, timeouts = [], [], []

    def compare(path):
        """(list to report in, text), or None when both drivers agree."""
        name = os.path.basename(path)[:-4]
        rel = os.path.relpath(path, ROOT)
        stdin = path[:-4] + ".in"
        stdin = stdin if os.path.exists(stdin) else None

        def once(side):
            return run([drivers[side], "run", rel], ROOT, envs[side], stdin,
                       args.timeout)

        def late(ra, rb, note):
            who = [s for s, r in (("A", ra), ("B", rb)) if r is None]
            return timeouts, "%s (%s%s)" % (name, "+".join(who), note)
        ra, rb = once("A"), once("B")
        if ra is None or rb is None:
            return late(ra, rb, "")
        if same(ra, rb):
            return None
        ra2, rb2 = once("A"), once("B")
        if ra2 is None or rb2 is None:
            return late(ra2, rb2, ", rerun")
        if not same(ra, ra2) or not same(rb, rb2):
            who = [s for s, x, y in (("A", ra, ra2), ("B", rb, rb2)) if not same(x, y)]
            return unstable, "%s (%s differs from itself)" % (name, "+".join(who))
        return diffs, "%s: %s" % (name, describe(ra, rb))

    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        for found in pool.map(compare, cases):
            if found is not None:
                found[0].append(found[1])
    print("cases: %d compared, %d differ, %d unstable, %d timeouts"
          % (len(cases), len(diffs), len(unstable), len(timeouts)))
    for d in diffs:
        print("  DIFF " + d)
    for u in unstable:
        print("  UNSTABLE " + u)
    for t in timeouts:
        print("  TIMEOUT " + t)
    return 1 if diffs else 0


def kernel_of(stdout):
    lines = [ln for ln in stdout.decode("utf-8", "replace").splitlines() if ln.strip()]
    try:
        return float(lines[1])
    except (IndexError, ValueError):
        return None


def comparable(rel, result):
    """What must be identical: all of it, but only the checksum line of a
    tools/hpcbench program (its second line is the kernel time)."""
    out, err, code = result[0], result[1], result[2]
    if os.path.dirname(rel) == KERNEL_DIR:
        out = out.split(b"\n", 1)[0]
    return out, err, code


def run_bench(drivers, envs, args, pattern):
    programs = []
    for d in BENCH_DIRS:
        programs += sorted(glob.glob(os.path.join(ROOT, d, "*.cst")))
    programs = [os.path.relpath(p, ROOT) for p in programs]
    programs = [p for p in programs if pattern.search(p)]
    bins = {}
    status = 0
    for side in ("A", "B"):
        os.makedirs(os.path.join(TMP, "bin-" + side), exist_ok=True)

    def build(job):
        rel, side = job
        out = os.path.join(TMP, "bin-" + side, rel.replace("/", "__")[:-4])
        return job, out, run([drivers[side], "build", rel, "-o", out], ROOT,
                             envs[side], None, args.build_timeout)

    jobs = [(rel, side) for rel in programs for side in ("A", "B")]
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        built = list(pool.map(build, jobs))     # all done before any timing
    for (rel, side), out, r in built:
        if r is None or r[2] != 0:
            msg = "timed out" if r is None else r[1].decode("utf-8", "replace")
            print("FAIL: %s does not build under %s: %s" % (rel, side, msg.strip()))
            return 1
        bins[(rel, side)] = out
    workdir = os.path.join(TMP, "run")
    os.makedirs(workdir, exist_ok=True)
    pin = []
    if shutil.which("taskset") and subprocess.call(
            ["taskset", "-c", "0", "true"], stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL) == 0:
        pin = ["taskset", "-c", "0"]
    else:
        print("note: taskset -c 0 unavailable — timings are unpinned")
    best = {}
    for rnd in range(args.rounds):
        order = ("A", "B") if rnd % 2 == 0 else ("B", "A")
        for rel in programs:
            results = {}
            for side in order:
                r = run(pin + [bins[(rel, side)]], workdir, envs[side], None,
                        args.timeout)
                if r is None:
                    print("TIMEOUT: %s under %s" % (rel, side))
                    return 1
                results[side] = r
                wall, rss = r[3], r[4].ru_maxrss / 1024.0
                kern = kernel_of(r[0]) if os.path.dirname(rel) == KERNEL_DIR else None
                b = best.setdefault((rel, side), [wall, kern, rss])
                b[0] = min(b[0], wall)
                if kern is not None:
                    b[1] = kern if b[1] is None else min(b[1], kern)
                b[2] = max(b[2], rss)
            ca, cb = comparable(rel, results["A"]), comparable(rel, results["B"])
            if ca != cb:
                print("  DIFF %s (round %d): %s" % (rel, rnd + 1, describe(ca, cb)))
                status = 1
            for side in ("A", "B"):
                if results[side][2] != 0:
                    print("  FAIL %s exits %d under %s" % (rel, results[side][2], side))
                    status = 1
    print("bench: %d programs, %d rounds, outputs %s"
          % (len(programs), args.rounds, "identical" if status == 0 else "DIFFER"))
    print()
    print("| program | A wall s | B wall s | A/B wall | A kernel s | B kernel s "
          "| A/B kernel | A RSS MB | B RSS MB |")
    print("|---|---:|---:|---:|---:|---:|---:|---:|---:|")
    for rel in programs:
        wa, ka, ra = best[(rel, "A")]
        wb, kb, rb = best[(rel, "B")]
        kcols = ("%.3f | %.3f | %.2f×" % (ka, kb, ka / kb)
                 if ka is not None and kb is not None and kb > 0 else "— | — | —")
        print("| %s | %.3f | %.3f | %.2f× | %s | %.1f | %.1f |"
              % (rel, wa, wb, wa / wb if wb > 0 else float("nan"), kcols, ra, rb))
    return status


def main():
    global TMP
    ap = argparse.ArgumentParser(
        description="A/B two cstar drivers: byte-identical outputs and "
                    "interleaved min-of-N timings (see the module docstring).")
    ap.add_argument("--a", required=True, help="driver A (the baseline)")
    ap.add_argument("--b", required=True, help="driver B (the change)")
    ap.add_argument("--cases", action="store_true", help="compare every test case")
    ap.add_argument("--bench", action="store_true", help="compare and time the benchmarks")
    ap.add_argument("--rounds", type=int, default=5, help="timing rounds (default 5)")
    ap.add_argument("--timeout", type=float, default=300.0,
                    help="seconds per run before it is killed (default 300)")
    ap.add_argument("--build-timeout", type=float, default=1800.0,
                    help="seconds per --bench build (default 1800: clang needs "
                         "minutes for the generated bench/cases programs)")
    ap.add_argument("--filter", default="", help="only names matching this regex")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 1,
                    help="cases compared, or programs built, at a time "
                         "(default: one per CPU); timed runs never overlap")
    args = ap.parse_args()
    drivers = {"A": os.path.abspath(args.a), "B": os.path.abspath(args.b)}
    for side, d in drivers.items():
        if not (os.path.isfile(d) and os.access(d, os.X_OK)):
            ap.error("driver %s is not an executable file: %s" % (side, d))
    if args.rounds < 1 or args.jobs < 1 or args.timeout <= 0 \
            or args.build_timeout <= 0:
        ap.error("--rounds and --jobs must be at least 1 and the timeouts positive")
    try:
        pattern = re.compile(args.filter)
    except re.error as e:
        ap.error("--filter: %s" % e)
    if not args.cases and not args.bench:
        args.cases = args.bench = True

    signal.signal(signal.SIGINT, on_signal)
    signal.signal(signal.SIGTERM, on_signal)
    TMP = tempfile.mkdtemp(prefix="cstar-ab-")
    envs = {}
    for side in ("A", "B"):
        env = dict(os.environ)
        env["XDG_CACHE_HOME"] = os.path.join(TMP, "cache-" + side)
        os.makedirs(env["XDG_CACHE_HOME"])
        envs[side] = env
    try:
        for side in ("A", "B"):
            v = subprocess.run([drivers[side], "--version"], capture_output=True,
                               text=True).stdout.strip()
            print("== %s: %s (%s)" % (side, drivers[side], v))
        sys.stdout.flush()
        status = 0
        if args.cases:
            status |= run_cases(drivers, envs, args, pattern)
            sys.stdout.flush()
        if args.bench:
            status |= run_bench(drivers, envs, args, pattern)
        return status
    finally:
        cleanup()


if __name__ == "__main__":
    sys.exit(main())
