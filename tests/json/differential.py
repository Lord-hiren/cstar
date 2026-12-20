#!/usr/bin/env python3
"""Differential test: cstar json_text against Python's json.dumps (SPEC §5.11.11).

Generates a corpus of JSON-shaped values (seeded, so runs repeat), feeds it to
one cstar program that rebuilds each value and prints json_text(value[, indent]),
and compares every output byte for byte with json.dumps.

    python3 tests/json/differential.py [--seed N] [--count N] [--cstar PATH]

Prints the number of values compared and the number of differences (with the
first few shown); exits 1 if any differ. Not part of `make test`; the reviewed results
live in tests/cases/bi_json_text*.
"""

import argparse
import json
import math
import os
import random
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
INT_MIN, INT_MAX = -(2**63), 2**63 - 1


# ---- the corpus as a token stream --------------------------------------
#
# One small cstar program (READER) rebuilds each value from tokens on
# stdin, one per line, so clang runs once whatever the corpus size:
#   N T F            None, True, False
#   I<digits>        int          D<repr>   float (float() parses it)
#   S<b,b,…>         text from its UTF-8 bytes in decimal (S alone: "")
#   L<n> U<n> M<n>   list, tuple, map of n items (a map: key, value, …)
# Each corpus item is "J", then its indent ("-" none, "i<int>", "s<bytes>"),
# then its value; the program prints "#<n>" and json_text(value[, indent]).

READER = r"""// tests/json/differential.py: rebuild values from tokens, print json_text
utf8(t):
    out = []
    if len(t) > 1:
        for part in t[1:].split(","):
            out.append(int(part))
    return decode(bytes(out))

read():
    t = input()
    c = t[0]
    if c == "N":
        return None
    if c == "T":
        return True
    if c == "F":
        return False
    if c == "I":
        return int(t[1:])
    if c == "D":
        return float(t[1:])
    if c == "S":
        return utf8(t)
    n = int(t[1:])
    if c == "M":
        m = {}
        for i in range(n):
            k = read()
            m[k] = read()
        return m
    items = []
    for i in range(n):
        items.append(read())
    if c == "U":
        return tuple(items)
    return items

n = 0
while True:
    t = input()
    if t == None:
        break
    ind = input()
    print("#" + str(n))
    n += 1
    if ind == "-":
        print(json_text(read()))
    elif ind[0] == "i":
        print(json_text(read(), int(ind[1:])))
    else:
        print(json_text(read(), utf8(ind)))
"""


def tokens(v, out):
    if v is None:
        out.append("N")
    elif v is True:
        out.append("T")
    elif v is False:
        out.append("F")
    elif isinstance(v, int):
        out.append("I%d" % v)
    elif isinstance(v, float):
        out.append("D" + repr(v))
    elif isinstance(v, str):
        out.append("S" + ",".join(str(b) for b in v.encode("utf-8")))
    elif isinstance(v, (list, tuple)):
        out.append(("L%d" if isinstance(v, list) else "U%d") % len(v))
        for x in v:
            tokens(x, out)
    elif isinstance(v, dict):
        out.append("M%d" % len(v))
        for k, x in v.items():
            tokens(k, out)
            tokens(x, out)
    else:
        raise TypeError(type(v))


# ---- corpus ----------------------------------------------------------------

EDGE_FLOATS = [0.0, -0.0, 0.1, 0.5, 1.0, -1.5, 100.0, 1e15, 1e16, 1e17, 1e-4,
               1e-5, 1.5e-7, 5e-324, 2.2250738585072014e-308, 1.7976931348623157e308,
               0.30000000000000004, 123456789012345.6, 1234567890123456.7,
               123456789012345680.0, 9007199254740993.0, 1e22, 1e21, 1e-7,
               float("nan"), float("inf"), float("-inf"), 2.5, 1 / 3]
EDGE_INTS = [0, 1, -1, 2**31, -(2**31), 2**53 + 1, INT_MAX, INT_MIN, 10**18]
EDGE_TEXTS = ["", "a", '"', "\\", "/", "\b\f\n\r\t", "\x00\x01\x1f", "\x7f",
              "\x80\xff", "é", "€", "\u2028\u2029", "\ufeff", "\uffff", "😀",
              "\U0010ffff", "mixed é \"q\" \\ \n 😀 end", "ascii only text"]


def rand_float(r):
    k = r.random()
    if k < 0.3:  # any bit pattern
        d = struct.unpack("<d", struct.pack("<Q", r.getrandbits(64)))[0]
        return d
    if k < 0.5:  # powers of two (asymmetric rounding intervals)
        return math.ldexp(1.0, r.randint(-1074, 1023)) * r.choice([1, -1])
    if k < 0.8:  # short decimals at every scale
        return float("%de%d" % (r.randint(-999, 999), r.randint(-330, 310)))
    return r.uniform(-1e6, 1e6)


def rand_text(r):
    out = []
    for _ in range(r.randint(0, 12)):
        k = r.random()
        if k < 0.4:
            cp = r.randint(0x20, 0x7E)
        elif k < 0.55:
            cp = r.randint(0, 0x1F)
        elif k < 0.75:
            cp = r.randint(0x7F, 0x7FF)
        elif k < 0.9:
            cp = r.choice([r.randint(0x800, 0xD7FF), r.randint(0xE000, 0xFFFF)])
        else:
            cp = r.randint(0x10000, 0x10FFFF)
        out.append(chr(cp))
    return "".join(out)


def rand_scalar(r):
    k = r.random()
    if k < 0.1:
        return None
    if k < 0.2:
        return r.choice([True, False])
    if k < 0.4:
        return r.choice([r.randint(-1000, 1000), r.randint(INT_MIN, INT_MAX)])
    if k < 0.65:
        return rand_float(r)
    return rand_text(r)


def rand_key(r, used):
    # Keys that are distinct in Python are distinct in cstar, and vice versa:
    # no bool/0/1 mix, no integral floats, no NaN (tested in bi_json_text).
    for _ in range(20):
        k = r.random()
        if k < 0.6:
            key = rand_text(r)
        elif k < 0.75:
            key = r.choice([r.randint(2, 10**6), r.randint(INT_MIN, -1)])
        elif k < 0.85:
            key = r.uniform(-1e3, 1e3)
            if key == int(key):
                continue
        else:
            key = r.choice([None, True, False])
        if key not in used:
            used.add(key)
            return key
    return None


def rand_value(r, depth):
    if depth <= 0 or r.random() < 0.35:
        return rand_scalar(r)
    k = r.random()
    n = r.randint(0, 5)
    if k < 0.4:
        return [rand_value(r, depth - 1) for _ in range(n)]
    if k < 0.55:
        return tuple(rand_value(r, depth - 1) for _ in range(n))
    used = set()
    d = {}
    for _ in range(n):
        key = rand_key(r, used)
        d[key] = rand_value(r, depth - 1)
    return d


INDENTS = [None, None, None, 0, 1, 2, 4, -3, "\t", "--", ""]


def corpus(seed, count):
    r = random.Random(seed)
    items = []
    for v in EDGE_FLOATS + EDGE_INTS + EDGE_TEXTS:
        items.append((v, None))
        items.append(([v, {"k": v}], 2))
    for v in [[], {}, (), [[]], [{}], {"a": []}, {"a": {}}, [[[]]], (1,)]:
        for ind in INDENTS:
            items.append((v, ind))
    for _ in range(2000):  # random bit-pattern floats on their own
        items.append((rand_float(r), None))
    while len(items) < count:
        items.append((rand_value(r, 4), r.choice(INDENTS)))
    return items


# ---- run -------------------------------------------------------------------

def run_all(cstar, items, workdir):
    path = os.path.join(workdir, "json_diff.cst")
    with open(path, "w", encoding="utf-8") as f:
        f.write(READER)
    toks = []
    for v, ind in items:
        toks.append("J")
        if ind is None:
            toks.append("-")
        elif isinstance(ind, int):
            toks.append("i%d" % ind)
        else:
            toks.append("s" + ",".join(str(b) for b in ind.encode("utf-8")))
        tokens(v, toks)
    p = subprocess.run([cstar, "run", path], input="\n".join(toks).encode() + b"\n",
                       capture_output=True)
    if p.returncode != 0:
        sys.stderr.write(p.stderr.decode("utf-8", "replace"))
        raise SystemExit("cstar failed (%s)" % path)
    # stdout is "#0\n<out0>\n#1\n<out1>\n…": cut it at the markers in order
    out = p.stdout.decode("utf-8")
    got = []
    pos = 0
    for i in range(len(items)):
        start = out.index("#%d\n" % i, pos) + len("#%d\n" % i)
        end = out.find("\n#%d\n" % (i + 1), start) if i + 1 < len(items) else len(out) - 1
        got.append(out[start:end])
        pos = end
    return got


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--seed", type=int, default=15)
    ap.add_argument("--count", type=int, default=20000)
    ap.add_argument("--cstar", default=os.path.join(ROOT, "build", "cstar"))
    a = ap.parse_args()
    items = corpus(a.seed, a.count)
    diffs = []
    with tempfile.TemporaryDirectory() as wd:
        got = run_all(a.cstar, items, wd)
    for i, (v, ind) in enumerate(items):
        want = json.dumps(v) if ind is None else json.dumps(v, indent=ind)
        if got[i] != want:
            diffs.append((i, v, ind, want, got[i]))
    print("compared %d values, %d differences" % (len(items), len(diffs)))
    for n, v, ind, want, have in diffs[:10]:
        print("--- #%d indent=%r value=%r" % (n, ind, v))
        print("  python: %r" % want)
        print("  cstar:  %r" % have)
    return 1 if diffs else 0


if __name__ == "__main__":
    sys.exit(main())
