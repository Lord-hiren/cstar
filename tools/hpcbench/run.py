#!/usr/bin/env python3
"""Interleaved scoreboard runner for tools/hpcbench (method in README.md).

Builds every .cst with build/cstar and every .c with clang under the
driver's own flags (-std=c11 -O3 -march=native, no fast-math), runs every
.js with node (the js variants are skipped, with a note, when node is not
on PATH), asserts that all variants of a workload print the SAME checksum,
then runs HPCBENCH_ROUNDS (default 5) interleaved rounds — start order
rotated each round to defeat thermal/scheduler drift — and reports:

  * min kernel time (the program's own CLOCK_MONOTONIC section; the same
    clock cstar's clock() and node's process.hrtime read) — the primary
    metric;
  * min whole-process CPU time (user + system, from wait4) — secondary;
  * min whole-process wall time and the peak RSS (wait4's ru_maxrss), so
    setup work outside the kernel (startup, building the data) shows;
  * ratios: cstar-fused vs C baselines, vs the dynamic cstar route where
    one exists, and vs Node.js (kernel and wall) where a js variant exists.

Usage:  python3 tools/hpcbench/run.py [--write]   (--write: also save
tools/hpcbench/RESULTS.md).  Exit 1 on build failure, variant crash, or
checksum mismatch.
"""
import atexit
import math
import os
import platform
import shutil
import subprocess
import sys
import tempfile
import time

ROUNDS = int(os.environ.get("HPCBENCH_ROUNDS", "5"))
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
CSTAR = os.path.join(ROOT, "build", "cstar")
CFLAGS = ["-std=c11", "-O3", "-march=native"]

# workload -> [(label, kind, path, extra-argv)]
#   kind "pen" builds with `cstar build`; kind "c" with clang; kind "js" runs
#   with `node` (no build step).
WORKLOADS = [
    ("saxpy", [
        ("pen-fused", "pen", "saxpy.cst", []),
        ("c-multi",   "c",   "saxpy.c",   ["multi"]),
        ("c-fused",   "c",   "saxpy.c",   ["fused"]),
    ]),
    ("chain3", [
        ("pen-fused", "pen", "chain3.cst",     []),
        ("pen-dyn",   "pen", "chain3_dyn.cst", []),
        ("c-multi",   "c",   "chain3.c",       ["multi"]),
        ("c-fused",   "c",   "chain3.c",       ["fused"]),
    ]),
    ("dot", [
        ("pen-fused", "pen", "dot.cst", []),
        ("c-fused",   "c",   "dot.c",   []),
    ]),
    ("collatz", [
        ("pen", "pen", "collatz.cst", []),
        ("c",   "c",   "collatz.c",   []),
    ]),
    ("ptrlist", [
        ("pen", "pen", "ptrlist.cst", []),
        ("c",   "c",   "ptrlist.c",   []),
        ("js",  "js",  "ptrlist.js",  []),
    ]),
    ("records", [
        ("pen", "pen", "records.cst", []),
        ("js",  "js",  "records.js",  []),
    ]),
    ("particles", [
        ("pen", "pen", "particles.cst", []),
        ("js",  "js",  "particles.js",  []),
    ]),
    ("io", [
        ("pen",      "pen", "io.cst",      []),
        ("pen-join", "pen", "io_join.cst", []),
        ("c-stdio",  "c",   "io.c",        ["stdio"]),
        ("c-raw",    "c",   "io.c",        ["raw"]),
    ]),
    ("wordfreq", [
        ("pen", "pen", "wordfreq.cst", []),
        ("js",  "js",  "wordfreq.js",  []),
    ]),
]

# The io workload writes its data file into the cwd (the shared temp
# dir); cstar has no file-delete builtin, so the runner removes it.
IO_ARTIFACT = os.path.join(tempfile.gettempdir(), "hpcbench_io.dat")


def die(msg):
    print("FAIL:", msg, file=sys.stderr)
    sys.exit(1)


def drop_js_without_node():
    """Remove the js variants when node is not on PATH; returns node's path or None."""
    node = shutil.which("node")
    if node:
        return node
    print("note: node not found on PATH — the js variants are skipped")
    for i, (wname, variants) in enumerate(WORKLOADS):
        WORKLOADS[i] = (wname, [v for v in variants if v[1] != "js"])
    return None


def build_all(tmp, node):
    """Return {label: [argv]} for every variant; builds once."""
    clang = shutil.which("clang")
    if not clang:
        die("clang not found on PATH")
    if not os.access(CSTAR, os.X_OK):
        die("build/cstar missing — run `make` first")
    cmds = {}
    for wname, variants in WORKLOADS:
        for label, kind, path, extra in variants:
            src = os.path.join(HERE, path)
            out = os.path.join(tmp, "%s_%s" % (wname, label))
            if kind == "js":
                cmds[(wname, label)] = [node, src] + extra
                continue
            if kind == "pen":
                b = subprocess.run([CSTAR, "build", src, "-o", out],
                                   capture_output=True, text=True)
                if b.returncode != 0:
                    die("cstar build %s:\n%s%s" % (path, b.stdout, b.stderr))
            else:
                b = subprocess.run([clang] + CFLAGS + ["-o", out, src, "-lm"],
                                   capture_output=True, text=True)
                if b.returncode != 0:
                    die("clang %s:\n%s%s" % (path, b.stdout, b.stderr))
            cmds[(wname, label)] = [out] + extra
    return cmds


def run_once(cmd):
    """Run one variant; return (checksum, kernel_seconds, cpu_seconds,
    wall_seconds, peak_rss_mb) — CPU and peak RSS from wait4 for this
    process alone, wall from just before the start to its exit."""
    with tempfile.TemporaryFile() as fout, tempfile.TemporaryFile() as ferr:
        t0 = time.monotonic()
        p = subprocess.Popen(cmd, stdout=fout, stderr=ferr,
                             cwd=tempfile.gettempdir())
        _pid, status, ru = os.wait4(p.pid, 0)
        wall = time.monotonic() - t0
        p.returncode = os.waitstatus_to_exitcode(status)
        fout.seek(0)
        ferr.seek(0)
        stdout = fout.read().decode("utf-8", "replace")
        stderr = ferr.read().decode("utf-8", "replace")
    if p.returncode != 0:
        die("crash (%d): %s\n%s%s" % (p.returncode, " ".join(cmd),
                                      stdout, stderr))
    lines = [ln for ln in stdout.splitlines() if ln.strip() != ""]
    if len(lines) < 2:
        die("bad output from %s: %r" % (" ".join(cmd), stdout))
    try:
        ck = float(lines[0])
        kernel = float(lines[1])
    except ValueError:
        die("unparseable output from %s: %r" % (" ".join(cmd), stdout))
    cpu = ru.ru_utime + ru.ru_stime
    rss_mb = ru.ru_maxrss / 1024.0   # Linux reports KiB
    return ck, kernel, cpu, wall, rss_mb


def cpu_model():
    try:
        with open("/proc/cpuinfo") as f:
            for line in f:
                if line.startswith("model name"):
                    return line.split(":", 1)[1].strip()
    except OSError:
        pass
    return platform.processor() or "unknown"


def cleanup_io_artifact():
    try:
        os.remove(IO_ARTIFACT)
    except OSError:
        pass


def main():
    atexit.register(cleanup_io_artifact)
    write = "--write" in sys.argv[1:]
    node = drop_js_without_node()
    with tempfile.TemporaryDirectory(prefix="hpcbench-") as tmp:
        cmds = build_all(tmp, node)

        # (wname, label) -> [kernel], [cpu], [wall], [peak RSS] samples
        results = {}
        for wname, variants in WORKLOADS:
            # 1. checksum identity across all variants of the workload
            cks = {}
            for label, _kind, _path, _extra in variants:
                ck, _k, _c, _w, _r = run_once(cmds[(wname, label)])
                cks[label] = ck
            ref = next(iter(cks.values()))
            for label, ck in cks.items():
                if ck != ref:   # exact: values are exact dyadic doubles
                    die("%s checksum mismatch: %s=%r vs ref=%r"
                        % (wname, label, ck, ref))
            print("%s: checksum %r identical across %d variants"
                  % (wname, ref, len(cks)))

            # 2. interleaved rounds, rotated start order
            labels = [v[0] for v in variants]
            for rnd in range(ROUNDS):
                order = labels[rnd % len(labels):] + labels[:rnd % len(labels)]
                for label in order:
                    ck, kernel, cpu, wall, rss = run_once(cmds[(wname, label)])
                    if ck != ref:
                        die("%s/%s checksum drifted: %r vs %r"
                            % (wname, label, ck, ref))
                    results.setdefault((wname, label), ([], [], [], []))
                    for i, v in enumerate((kernel, cpu, wall, rss)):
                        results[(wname, label)][i].append(v)

    # 3. report
    lines = []
    lines.append("# hpcbench results — %s" % time.strftime("%Y-%m-%d %H:%M"))
    lines.append("")
    lines.append("* host: %s, %d CPUs, kernel %s" %
                 (cpu_model(), os.cpu_count() or 0, platform.release()))
    try:
        v = subprocess.run(["clang", "--version"], capture_output=True,
                           text=True).stdout.splitlines()[0]
        lines.append("* clang: %s" % v)
    except Exception:
        pass
    if node:
        try:
            v = subprocess.run([node, "--version"], capture_output=True,
                               text=True).stdout.strip()
            lines.append("* node: %s (`node <file>.js`, default flags)" % v)
        except Exception:
            pass
    lines.append("* flags: `%s` for C, the driver's own line for `.cst` "
                 "(no fast-math either side)" % " ".join(CFLAGS))
    lines.append("* method: %d interleaved rounds, rotated start order; "
                 "min-of-%d; checksums asserted identical across variants "
                 "every round" % (ROUNDS, ROUNDS))
    lines.append("")
    lines.append("| workload | variant | kernel s (min) | CPU s (min) | "
                 "wall s (min) | peak RSS MB (max) |")
    lines.append("|---|---|---|---|---|---|")
    for (wname, label), (ks, cs, ws, rs) in results.items():
        lines.append("| %s | %s | %.3f | %.3f | %.3f | %.1f |"
                     % (wname, label, min(ks), min(cs), min(ws), max(rs)))
    lines.append("")
    lines.append("Ratios (kernel time; the cstar baseline is the workload's "
                 "first `pen*` variant; >1 means cstar is faster):")
    lines.append("")
    lines.append("| workload | vs c-multi | vs c-fused | vs fastest C | "
                 "vs pen-dyn | vs js | vs js (wall) |")
    lines.append("|---|---|---|---|---|---|---|")
    for wname, variants in WORKLOADS:
        labels = [v[0] for v in variants]
        pen = next(v[0] for v in variants if v[1] == "pen")
        base = min(results[(wname, pen)][0])
        def ratio(other, col=0):
            if other not in labels:
                return "—"
            b = base if col == 0 else min(results[(wname, pen)][col])
            return "%.2f\u00d7" % (min(results[(wname, other)][col]) / b)
        c_times = [min(results[(wname, v[0])][0]) for v in variants
                   if v[1] == "c"]
        fastest = ("—" if not c_times
                   else "%.2f\u00d7" % (min(c_times) / base))
        lines.append("| %s | %s | %s | %s | %s | %s | %s |"
                     % (wname, ratio("c-multi"), ratio("c-fused"), fastest,
                        ratio("pen-dyn"), ratio("js"), ratio("js", 2)))
    lines.append("")
    lines.append("Raw min kernel times per round are the reported values; "
                 "the full sample vectors stay in the runner output above.")
    out = "\n".join(lines)
    print()
    print(out)
    if write:
        with open(os.path.join(HERE, "RESULTS.md"), "w") as f:
            f.write(out + "\n")
        print("\nwrote tools/hpcbench/RESULTS.md")


if __name__ == "__main__":
    main()
