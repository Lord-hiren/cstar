#!/usr/bin/env python3
"""Differential test: cstar json_text/json_parse against Python's json (SPEC §5.11.11).

Three checks, each fed (seeded, so runs repeat) to one cstar program:
  dumps   — rebuilds JSON-shaped values and prints json_text(value[, indent]),
            compared byte for byte with json.dumps; then parses that output
            back and writes it again, compared with dumps(loads(...));
  valid   — JSON documents written with random whitespace, escapes, number
            spellings and repeated keys, as text or UTF-8 bytes; cstar prints
            json_text(json_parse(doc)), Python json.dumps(json.loads(doc));
  broken  — those documents mutated (cut, characters deleted, inserted or
            replaced, junk added); both print the value or the error text.

    python3 tests/json/differential.py [--seed N] [--count N] [--only dumps|parse]

Only SPEC §5.11.11's deviations are allowed: a lone surrogate is compared as
U+FFFD, an int outside 64 bits as `integer out of range` when Python fails at
or after it (or succeeds). On Python 3.13+, documents Python rejects with its
newer `Illegal trailing comma` message are skipped (SPEC follows 3.12).
Prints counts, the number of differences (first few shown) and a count per
error message; exits 1 if any differ. Not part of `make test`; the reviewed
results live in tests/cases/bi_json_text*, bi_json_parse*.
"""

import argparse
import collections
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

// writes s back after json_parse, or the error ("--" indents are not JSON)
back(s, ind):
    try:
        v = json_parse(s)
    except ValueError as e:
        print("E", e)
        return
    print(json_text(v, ind))

n = 0
while True:
    t = input()
    if t == None:
        break
    ind = input()
    print("#" + str(n))
    n += 1
    if ind == "-":
        u = None
    elif ind[0] == "i":
        u = int(ind[1:])
    else:
        u = utf8(ind)
    s = json_text(read(), u)
    print(s)
    print("%")
    back(s, u)
"""

# Documents, one per line: "t<b,b,…>" (text) or "b<b,b,…>" (bytes), the
# UTF-8 bytes in decimal; prints "#<n>" then json_text(value) or "E <error>".
PARSER = r"""// tests/json/differential.py: json_parse documents, print the result
n = 0
while True:
    t = input()
    if t == None:
        break
    out = []
    if len(t) > 1:
        for part in t[1:].split(","):
            out.append(int(part))
    print("#" + str(n))
    n += 1
    try:
        if t[0] == "t":
            print(json_text(json_parse(decode(bytes(out)))))
        else:
            print(json_text(json_parse(bytes(out))))
    except ValueError as e:
        print("E", e)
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


# ---- documents for json_parse ---------------------------------------------

WS = [" ", "\t", "\n", "\r"]
SHORT = {'"': '\\"', "\\": "\\\\", "\b": "\\b", "\f": "\\f", "\n": "\\n",
         "\r": "\\r", "\t": "\\t"}


def ws(r):
    if r.random() < 0.6:
        return ""
    return "".join(r.choice(WS) for _ in range(r.randint(1, 3)))


def enc_str(r, t, ascii_only):
    out = ['"']
    for ch in t:
        cp = ord(ch)
        k = r.random()
        if ch in SHORT and (cp < 0x20 or ch in '"\\' or k < 0.7):
            out.append(SHORT[ch])
        elif cp < 0x20 or ch in '"\\' or (ascii_only and cp > 0x7E) or k < 0.08:
            if cp > 0xFFFF:  # a surrogate pair
                v = cp - 0x10000
                hs = ["\\u%04x" % (0xD800 + (v >> 10)), "\\u%04x" % (0xDC00 + (v & 0x3FF))]
                out.append("".join(h.upper().replace("\\U", "\\u") if r.random() < 0.3 else h for h in hs))
            else:
                h = "\\u%04x" % cp
                out.append(h.upper().replace("\\U", "\\u") if r.random() < 0.3 else h)
        elif ch == "/" and k < 0.5:
            out.append("\\/")
        else:
            out.append(ch)
    if r.random() < 0.03:  # a lone surrogate escape (deviation 2)
        out.insert(r.randint(1, len(out)), "\\u%04x" % r.randint(0xD800, 0xDFFF))
    out.append('"')
    return "".join(out)


def enc_num(r, v):
    if isinstance(v, bool) or v is None:
        return {True: "true", False: "false", None: "null"}[v]
    if isinstance(v, int):
        return str(v)
    if v != v:
        return "NaN"
    if v in (float("inf"), float("-inf")):
        return "Infinity" if v > 0 else "-Infinity"
    k = r.random()
    if k < 0.5:
        return repr(v)
    if k < 0.75:
        return "%.17e" % v if r.random() < 0.5 else ("%.17E" % v)
    s = "%.20f" % v if abs(v) < 1e30 else repr(v)
    return s


def enc(r, v, ascii_only):
    if isinstance(v, str):
        return enc_str(r, v, ascii_only)
    if isinstance(v, (list, tuple)):
        if not v:
            return "[" + ws(r) + "]"
        return "[" + ",".join(ws(r) + enc(r, x, ascii_only) + ws(r) for x in v) + "]"
    if isinstance(v, dict):
        items = list(v.items())
        if items and r.random() < 0.2:  # a repeated key (the last value wins)
            items.append((items[0][0], rand_scalar(r)))
        if not items:
            return "{" + ws(r) + "}"
        parts = []
        for k, x in items:
            ks = k if isinstance(k, str) else json.dumps(k)
            parts.append(ws(r) + enc_str(r, ks, ascii_only) + ws(r) + ":" + ws(r)
                         + enc(r, x, ascii_only) + ws(r))
        return "{" + ",".join(parts) + "}"
    return enc_num(r, v)


JUNK = list('{}[],:"\\ 0123456789eE+-.ntfNIa') + ["\x01", "\x1f", "\n", "\t", "é", "\ufeff",
                                                   "true", "null", "-Infinity", "\\u", "\\ud800"]


def mutate(r, d):
    k = r.random()
    if not d:
        return r.choice(JUNK)
    i = r.randint(0, len(d))
    if k < 0.25:
        return d[:i]
    if k < 0.45:
        return d[:i] + d[i + 1:]
    if k < 0.7:
        return d[:i] + r.choice(JUNK) + d[i:]
    if k < 0.9:
        return d[:i] + r.choice(JUNK) + d[i + 1:]
    if k < 0.95:
        return d + ws(r) + r.choice(JUNK)
    return d.replace(",", ",,", 1) if "," in d else d + ","


def documents(seed, count):
    r = random.Random(seed * 7919 + 1)
    valid, broken = [], []
    while len(valid) < count:
        v = rand_value(r, 4)
        valid.append(ws(r) + enc(r, v, r.random() < 0.5) + ws(r))
    while len(broken) < count:
        v = rand_value(r, 3)
        d = enc(r, v, r.random() < 0.5)
        for _ in range(r.choice([1, 1, 1, 2, 3])):
            d = mutate(r, d)
        broken.append(d)
    return valid, broken


def py_result(doc, as_bytes):
    """Python's answer in cstar's printed form, or None to skip the doc."""
    src = doc.encode("utf-8") if as_bytes else doc
    try:
        v = json.loads(src)
    except ValueError as e:
        msg = str(e)
        if msg.startswith("Illegal trailing comma"):
            return None
        return "E ValueError: " + msg, e
    return "=" + json.dumps(fix(v)), v


def fix(v):
    """Deviation 2: a lone surrogate Python keeps is U+FFFD in cstar."""
    if isinstance(v, str):
        return "".join("\ufffd" if 0xD800 <= ord(c) <= 0xDFFF else c for c in v)
    if isinstance(v, list):
        return [fix(x) for x in v]
    if isinstance(v, dict):
        out = {}
        for k, x in v.items():
            out[fix(k)] = fix(x)
        return out
    return v


def big_int_ok(doc, have, pyres):
    """Deviation 1: cstar's `integer out of range: <lit>` is right when
    <lit> is in the document as a number and Python succeeded or failed at
    or after it."""
    lit = have[len("E ValueError: integer out of range: "):]
    try:
        if INT_MIN <= int(lit) <= INT_MAX:
            return False
    except ValueError:
        return False
    at = doc.find(lit)
    if at < 0:
        return False
    if isinstance(pyres, Exception):
        return pyres.pos >= at
    return True


def run_parse(cstar, docs, workdir):
    path = os.path.join(workdir, "json_parse_diff.cst")
    with open(path, "w", encoding="utf-8") as f:
        f.write(PARSER)
    lines = []
    for doc, as_bytes in docs:
        lines.append(("b" if as_bytes else "t") + ",".join(str(b) for b in doc.encode("utf-8")))
    p = subprocess.run([cstar, "run", path], input="\n".join(lines).encode() + b"\n",
                       capture_output=True)
    if p.returncode != 0:
        sys.stderr.write(p.stderr.decode("utf-8", "replace"))
        raise SystemExit("cstar failed (%s)" % path)
    out = p.stdout.decode("utf-8").split("\n")
    got = []
    i = 0
    for n in range(len(docs)):
        assert out[i] == "#%d" % n, (out[i], n)
        line = out[i + 1]
        got.append(line if line.startswith("E ") else "=" + line)
        i += 2
    return got


def check_parse(cstar, seed, count):
    valid, broken = documents(seed, count)
    r = random.Random(seed)
    docs = []
    for d in valid + broken:
        # bytes only where Python would read them as UTF-8 (no NUL in the
        # first bytes, which it takes for UTF-16/32: deviation 3)
        as_bytes = r.random() < 0.25 and "\x00" not in d[:4]
        docs.append((d, as_bytes))
    with tempfile.TemporaryDirectory() as wd:
        got = run_parse(cstar, docs, wd)
    diffs, skipped, deviated = [], 0, 0
    msgs = collections.Counter()
    for n, ((doc, as_bytes), have) in enumerate(zip(docs, got)):
        res = py_result(doc, as_bytes)
        if res is None:
            skipped += 1
            continue
        want, pyv = res
        if want.startswith("E "):
            msgs[want[len("E ValueError: "):].split(": line ")[0]] += 1
        if have == want:
            continue
        if have.startswith("E ValueError: integer out of range: ") and big_int_ok(doc, have, pyv):
            deviated += 1
            continue
        diffs.append((n, doc, as_bytes, want, have))
    return len(valid), len(broken), diffs, skipped, deviated, msgs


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
        text, back = out[start:end].split("\n%\n")
        got.append((text, back))
        pos = end
    return got


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--seed", type=int, default=15)
    ap.add_argument("--count", type=int, default=20000)
    ap.add_argument("--cstar", default=os.path.join(ROOT, "build", "cstar"))
    ap.add_argument("--only", choices=["dumps", "parse"])
    a = ap.parse_args()
    bad = 0
    if a.only != "parse":
        items = corpus(a.seed, a.count)
        diffs = []
        with tempfile.TemporaryDirectory() as wd:
            got = run_all(a.cstar, items, wd)
        for i, (v, ind) in enumerate(items):
            want = json.dumps(v) if ind is None else json.dumps(v, indent=ind)
            try:
                back = json.dumps(json.loads(want), indent=ind)
            except ValueError as e:
                back = "E ValueError: " + str(e)
            if got[i] != (want, back):
                diffs.append((i, v, ind, (want, back), got[i]))
        print("dumps: compared %d values (and their round trips), %d differences"
              % (len(items), len(diffs)))
        for n, v, ind, want, have in diffs[:10]:
            print("--- #%d indent=%r value=%r" % (n, ind, v))
            print("  python: %r" % (want,))
            print("  cstar:  %r" % (have,))
        bad += len(diffs)
    if a.only != "dumps":
        nv, nb, diffs, skipped, deviated, msgs = check_parse(a.cstar, a.seed, a.count)
        print("parse: compared %d valid and %d broken documents, %d differences"
              " (%d allowed int-range deviations, %d skipped for Python 3.13+)"
              % (nv, nb, len(diffs), deviated, skipped))
        for m, c in sorted(msgs.items(), key=lambda x: -x[1]):
            print("  %6d  %s" % (c, m))
        for n, doc, as_bytes, want, have in diffs[:10]:
            print("--- #%d %s %r" % (n, "bytes" if as_bytes else "text", doc))
            print("  python: %r" % want)
            print("  cstar:  %r" % have)
        bad += len(diffs)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
