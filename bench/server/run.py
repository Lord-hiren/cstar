#!/usr/bin/env python3
"""cstar's http_app against Node.js's http module, three scenarios (Phase 19).

Entry point: `bash bench/run-server.sh [ROUNDS]` (default 5). Results are quoted in
docs/performance/vs-node.md; the method is described in docs/development/benchmarking.md.

What it does:
  1. builds bench/bin/hello_cstar (`build/cstar build bench/server/hello.cst`) and
     bench/bin/httpload (clang -O2 bench/tools/httpload.c); needs node on PATH;
  2. byte check: starts both servers once and fetches every scenario with http.client.
     Status and Content-Type must be equal, each body must be exactly the bytes expected
     from that server (cstar writes json_text's ", "/": " separators, Node JSON.stringify's
     compact ones; both are derived here from one value), and both bodies must decode to
     the same value. The header sets must match apart from Date, Connection, Keep-Alive
     (Node's) and Content-Length (it follows the body);
  3. ROUNDS rounds; each starts every server in turn (rotating which goes first), and for
     every scenario (rotating too) runs httpload: a warm-up, then the timed requests, every
     reply checked byte for byte. Servers run pinned to CPU 0 and httpload to CPU 1
     (taskset), so each side has one core;
  4. prints a Markdown table: best and median req/s, median p99 latency, the server's CPU
     use during the timed runs and its peak RSS, and the cstar/Node ratio of the medians.

It only prints: nothing is recorded. Every server it starts is stopped on success, on
failure and on Ctrl-C. Environment: SERVER_BENCH_CONNS (50), SERVER_BENCH_REQUESTS
(200000), SERVER_BENCH_WARMUP (10000).
"""
import http.client
import json
import os
import platform
import shutil
import signal
import statistics
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
BIN = os.path.join(ROOT, "bench", "bin")
CSTAR = os.path.join(ROOT, "build", "cstar")
HTTPLOAD_SRC = os.path.join(ROOT, "bench", "tools", "httpload.c")
HTTPLOAD = os.path.join(BIN, "httpload")
HELLO_CSTAR = os.path.join(BIN, "hello_cstar")

CONNS = int(os.environ.get("SERVER_BENCH_CONNS", "50"))
REQUESTS = int(os.environ.get("SERVER_BENCH_REQUESTS", "200000"))
WARMUP = int(os.environ.get("SERVER_BENCH_WARMUP", "10000"))

ECHO_BODY = '{"name": "cstar", "values": [1, 2, 3], "ok": true}'

# name, method, path, request body, response Content-Type, response value
SCENARIOS = [
    ("plain", "GET", "/plain", None, "text/plain; charset=utf-8", "Hello, World!"),
    ("json", "GET", "/json", None, "application/json", {"message": "Hello, World!", "id": 1}),
    ("echo", "POST", "/echo/7", ECHO_BODY, "application/json",
     {"id": 7, "got": json.loads(ECHO_BODY)}),
]
SERVERS = ["cstar", "node"]
IGNORED_HEADERS = {"date", "connection", "keep-alive", "content-length"}

started = []   # every Popen this runner started, killed in cleanup()


def die(msg):
    print("FAIL:", msg, file=sys.stderr)
    sys.exit(1)


def expected_body(server, value):
    """The exact bytes each server sends for a scenario's value."""
    if isinstance(value, str):
        return value.encode()
    if server == "cstar":
        return json.dumps(value).encode()                        # json_text = json.dumps (SPEC §5.11.11)
    return json.dumps(value, separators=(",", ":")).encode()     # JSON.stringify


def run(cmd, **kw):
    return subprocess.run(cmd, capture_output=True, text=True, **kw)


def build():
    if not os.access(CSTAR, os.X_OK):
        die("build/cstar missing: run `make` first")
    clang = shutil.which("clang")
    if not clang:
        die("clang not found on PATH")
    node = shutil.which("node")
    if not node:
        die("node not found on PATH: this benchmark compares cstar with Node.js")
    os.makedirs(BIN, exist_ok=True)
    b = run([CSTAR, "build", os.path.join(HERE, "hello.cst"), "-o", HELLO_CSTAR])
    if b.returncode != 0:
        die("cstar build bench/server/hello.cst:\n" + b.stdout + b.stderr)
    b = run([clang, "-std=c11", "-O2", "-o", HTTPLOAD, HTTPLOAD_SRC])
    if b.returncode != 0:
        die("clang bench/tools/httpload.c:\n" + b.stdout + b.stderr)
    return node


def pinning():
    """(server prefix, load prefix, note) — one core each when possible."""
    if shutil.which("taskset") and (os.cpu_count() or 1) >= 2:
        return ["taskset", "-c", "0"], ["taskset", "-c", "1"], "server on CPU 0, httpload on CPU 1 (taskset)"
    return [], [], "NOT pinned (taskset missing or one CPU): server and httpload share the machine"


class Server:
    def __init__(self, name, node, prefix, tmp):
        self.name = name
        self.port_file = os.path.join(tmp, name + ".port")
        self.log_path = os.path.join(tmp, name + ".log")
        if os.path.exists(self.port_file):
            os.remove(self.port_file)
        cmd = [HELLO_CSTAR] if name == "cstar" else [node, os.path.join(HERE, "hello.js")]
        self.log = open(self.log_path, "w")
        self.proc = subprocess.Popen(prefix + cmd + [self.port_file], stdout=self.log,
                                     stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
        started.append(self.proc)
        self.port = self._wait_port()

    def _wait_port(self):
        deadline = time.monotonic() + 15
        while time.monotonic() < deadline:
            if self.proc.poll() is not None:
                die("%s server exited (%d) before listening:\n%s"
                    % (self.name, self.proc.returncode, self.log_text()))
            try:
                with open(self.port_file) as f:
                    text = f.read()
                if text.endswith("\n") and text.strip().isdigit():
                    return int(text)
            except OSError:
                pass
            time.sleep(0.05)
        die("%s server did not write its port within 15 s:\n%s" % (self.name, self.log_text()))

    def log_text(self):
        try:
            with open(self.log_path) as f:
                return f.read()
        except OSError:
            return ""

    def cpu_seconds(self):
        """utime + stime of the server process (all its threads), from /proc."""
        try:
            with open("/proc/%d/stat" % self.proc.pid) as f:
                fields = f.read().rsplit(")", 1)[1].split()
            return (int(fields[11]) + int(fields[12])) / os.sysconf("SC_CLK_TCK")
        except (OSError, IndexError, ValueError):
            return None

    def peak_rss_mb(self):
        try:
            with open("/proc/%d/status" % self.proc.pid) as f:
                for line in f:
                    if line.startswith("VmHWM:"):
                        return int(line.split()[1]) / 1024.0
        except OSError:
            pass
        return None

    def fetch(self, method, path, body):
        conn = http.client.HTTPConnection("127.0.0.1", self.port, timeout=10)
        headers = {"Content-Type": "application/json"} if body is not None else {}
        conn.request(method, path, body=body, headers=headers)
        r = conn.getresponse()
        data = r.read()
        hdrs = [(k, v) for k, v in r.getheaders()]
        conn.close()
        return r.status, hdrs, data

    def stop(self):
        """GET /stop, then kill after 5 s. Safe in a finally: it never fails."""
        self.killed = False
        if self.proc.poll() is None:
            try:
                self.fetch("GET", "/stop", None)
            except Exception:
                pass
            try:
                self.proc.wait(5)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait()
                self.killed = True
        self.log.close()

    def check_exit(self):
        """After a clean stop(): the server must have exited 0 on GET /stop."""
        if self.killed:
            print("WARNING: the %s server did not exit within 5 s of GET /stop and was killed"
                  % self.name, file=sys.stderr)
        elif self.proc.returncode != 0:
            die("%s server ended with %d:\n%s" % (self.name, self.proc.returncode, self.log_text()))


def cleanup():
    for p in started:
        if p.poll() is None:
            p.kill()
            try:
                p.wait(5)
            except subprocess.TimeoutExpired:
                pass


def byte_check(node, prefix, tmp):
    servers = {name: Server(name, node, prefix, tmp) for name in SERVERS}
    try:
        for name, method, path, body, ctype, value in SCENARIOS:
            got = {}
            for s in SERVERS:
                status, hdrs, data = servers[s].fetch(method, path, body)
                if status != 200:
                    die("%s %s: status %d, body %r" % (s, name, status, data))
                want = expected_body(s, value)
                if data != want:
                    die("%s %s: body %r, expected %r" % (s, name, data, want))
                lower = {k.lower(): v for k, v in hdrs}
                if lower.get("content-type") != ctype:
                    die("%s %s: Content-Type %r, expected %r" % (s, name, lower.get("content-type"), ctype))
                if lower.get("content-length") != str(len(data)):
                    die("%s %s: Content-Length %r for %d body bytes"
                        % (s, name, lower.get("content-length"), len(data)))
                kept = sorted((k.lower(), v) for k, v in hdrs if k.lower() not in IGNORED_HEADERS)
                got[s] = (kept, data, hdrs)
            if got["cstar"][0] != got["node"][0]:
                die("%s: header sets differ (Date, Connection, Keep-Alive, Content-Length ignored):\n"
                    "  cstar %r\n  node  %r" % (name, got["cstar"][0], got["node"][0]))
            if isinstance(value, str):
                same = got["cstar"][1] == got["node"][1]
            else:
                same = json.loads(got["cstar"][1]) == json.loads(got["node"][1]) == value
            if not same:
                die("%s: the two bodies differ in value: %r vs %r" % (name, got["cstar"][1], got["node"][1]))
            for s in SERVERS:
                print("  %-5s %-5s 200  %s  body %d bytes"
                      % (name, s, " | ".join("%s: %s" % kv for kv in got[s][2]), len(got[s][1])))
    finally:
        for s in servers.values():
            s.stop()
    for s in servers.values():
        s.check_exit()


def httpload(load_prefix, port, server, scenario):
    name, method, path, body, ctype, value = scenario
    cmd = load_prefix + [HTTPLOAD, "--host", "127.0.0.1", "--port", str(port),
                         "--conns", str(CONNS), "--requests", str(REQUESTS), "--warmup", str(WARMUP),
                         "--method", method, "--path", path,
                         "--expect-body", expected_body(server, value).decode(), "--expect-type", ctype]
    if body is not None:
        cmd += ["--body", body]
    t0 = time.monotonic()
    r = run(cmd)
    wall = time.monotonic() - t0
    if r.returncode != 0:
        die("httpload %s/%s failed (%d):\n%s%s" % (server, name, r.returncode, r.stdout, r.stderr))
    out = dict(kv.split("=", 1) for kv in r.stdout.split())
    # wall: the whole httpload run (connect, warm-up, timed part), the span the server's CPU is read over
    return {"rps": float(out["rps"]), "p99_ms": int(out["p99_us"]) / 1000.0, "wall": wall}


def version(cmd):
    try:
        out = run(cmd)
        return (out.stdout or out.stderr).strip().splitlines()[0]
    except (OSError, IndexError):
        return "unknown"


def cpu_model():
    try:
        with open("/proc/cpuinfo") as f:
            for line in f:
                if line.startswith("model name"):
                    return line.split(":", 1)[1].strip()
    except OSError:
        pass
    return platform.processor() or "unknown"


def main():
    sys.stdout.reconfigure(line_buffering=True)   # progress lines appear as they happen, in order with errors
    rounds = int(sys.argv[1]) if len(sys.argv) > 1 else 5
    if rounds < 1:
        die("ROUNDS must be at least 1")
    signal.signal(signal.SIGTERM, lambda *_: sys.exit("FAIL: terminated"))
    node = build()
    server_prefix, load_prefix, pin_note = pinning()
    print("# cstar http_app vs Node.js http — %s" % time.strftime("%Y-%m-%d %H:%M"))
    print()
    print("* host: %s, %d CPUs, %s %s" % (cpu_model(), os.cpu_count() or 0, platform.system(), platform.release()))
    print("* cstar: %s; node: %s; httpload: %s" % (version([CSTAR, "--version"]), version([node, "--version"]),
                                                    version(["clang", "--version"])))
    print("* load: %d connections, keep-alive, one request in flight each; %d warm-up + %d timed requests "
          "per run, every reply checked byte for byte" % (CONNS, WARMUP, REQUESTS))
    print("* pinning: %s" % pin_note)
    print("* method: %d round(s); each round starts every server fresh (first server and scenario order "
          "rotate); best and median over the rounds; server CPU %% = its CPU time over the whole httpload "
          "run (warm-up included)" % rounds)
    print()
    tmp = tempfile.mkdtemp(prefix="cstar-server-bench-")
    results = {}   # (scenario, server) -> list of dicts
    rss = {s: [] for s in SERVERS}
    try:
        print("byte check:")
        byte_check(node, server_prefix, tmp)
        print()
        for rnd in range(rounds):
            order = SERVERS[rnd % len(SERVERS):] + SERVERS[:rnd % len(SERVERS)]
            scen = SCENARIOS[rnd % len(SCENARIOS):] + SCENARIOS[:rnd % len(SCENARIOS)]
            for s in order:
                srv = Server(s, node, server_prefix, tmp)
                try:
                    for sc in scen:
                        cpu0 = srv.cpu_seconds()
                        res = httpload(load_prefix, srv.port, s, sc)
                        cpu1 = srv.cpu_seconds()
                        res["cpu_pct"] = (None if cpu0 is None or cpu1 is None
                                          else 100.0 * (cpu1 - cpu0) / res["wall"])
                        results.setdefault((sc[0], s), []).append(res)
                        print("round %d  %-5s %-5s %8.0f req/s  p99 %6.2f ms" %
                              (rnd + 1, sc[0], s, res["rps"], res["p99_ms"]))
                    peak = srv.peak_rss_mb()
                    if peak is not None:
                        rss[s].append(peak)
                finally:
                    srv.stop()
                srv.check_exit()
    finally:
        cleanup()
        shutil.rmtree(tmp, ignore_errors=True)

    print()
    print("| scenario | server | best req/s | median req/s | median p99 ms | server CPU % (median) |")
    print("|---|---|---:|---:|---:|---:|")
    for sc in SCENARIOS:
        for s in SERVERS:
            rs = results[(sc[0], s)]
            cpus = [r["cpu_pct"] for r in rs if r["cpu_pct"] is not None]
            print("| %s | %s | %.0f | %.0f | %.2f | %s |" % (
                sc[0], s, max(r["rps"] for r in rs), statistics.median(r["rps"] for r in rs),
                statistics.median(r["p99_ms"] for r in rs),
                "%.0f" % statistics.median(cpus) if cpus else "—"))
    print()
    print("| scenario | cstar / Node.js (median req/s) |")
    print("|---|---:|")
    for sc in SCENARIOS:
        c = statistics.median(r["rps"] for r in results[(sc[0], "cstar")])
        n = statistics.median(r["rps"] for r in results[(sc[0], "node")])
        print("| %s | %.2f\u00d7 |" % (sc[0], c / n))
    print()
    print("Peak RSS of the server process after a round's runs (max over rounds): %s" %
          ", ".join("%s %.1f MB" % (s, max(rss[s])) for s in SERVERS if rss[s]))


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        cleanup()
        die("interrupted")
