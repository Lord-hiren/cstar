#!/usr/bin/env python3
"""Python side of the http_python check (tests/run_tests.sh, SPEC §5.11.14).

  client.py PORT FOLDER [windows]
                   talks to tests/httpserver/server.cst on 127.0.0.1:PORT:
                   20 threads with one keep-alive http.client connection
                   each make 50 requests (1 000 in all: path parameters,
                   query strings, POST bodies, JSON in and out), then a
                   fixed script of edge cases runs over http.client and raw
                   sockets (404, 405 and Allow, HEAD, 204, 301, 500, HTTP/1.0,
                   pipelining, Expect: 100-continue, 400, 413, 431, 501,
                   505), then the static files of FOLDER (mounted at
                   /static: written here with a fixed modification time;
                   types, index.html, 301, Last-Modified, 304, a 1 MiB file,
                   no way out of the folder; on POSIX also links and an
                   unreadable file), and GET /stop ends the server. Every status, header
                   and body is compared exactly. Prints "http ok", else one
                   line per difference.

Every wait is bounded by a 20-second timeout.
"""
import email.utils
import http.client
import json
import os
import random
import socket
import sys
import threading

T = 20
N = 50
port = int(sys.argv[1])
folder = sys.argv[2]
# "windows": the server is cstar.exe (tests/run_tests_windows.sh): links and
# permissions are POSIX-only parts, skipped even when this Python is WSL's.
server_posix = os.name == "posix" and sys.argv[3:] != ["windows"]
problems = []
lock = threading.Lock()


def problem(text):
    with lock:
        problems.append(text)


def check(what, got, want):
    if got != want:
        problem("%s: got %r, want %r" % (what, got, want))


def worker(t):
    try:
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=20)
        for i in range(N):
            k = (t * N + i) % 4
            if k == 0:
                c.request("GET", "/item/%d-%d?a=%d&b=x+y&c=%%C3%%A9" % (t, i, i), headers={"X-Client": "py%d" % t})
                r = c.getresponse()
                b = r.read()
                want = json.dumps({"id": "%d-%d" % (t, i), "q": {"a": str(i), "b": "x y", "c": "\u00e9"}, "agent": "py%d" % t}).encode()
                check("item %d/%d status" % (t, i), r.status, 200)
                check("item %d/%d body" % (t, i), b, want)
                check("item %d/%d type" % (t, i), r.getheader("Content-Type"), "application/json")
            elif k == 1:
                data = bytes((t * 7 + i * 13 + j) % 256 for j in range(i * 37))
                c.request("POST", "/echo", body=data)
                r = c.getresponse()
                b = r.read()
                check("echo %d/%d status" % (t, i), (r.status, r.reason), (201, "Created"))
                check("echo %d/%d body" % (t, i), b, data)
                check("echo %d/%d length header" % (t, i), r.getheader("X-Body-Length"), str(len(data)))
                check("echo %d/%d type" % (t, i), r.getheader("Content-Type"), "application/octet-stream")
            elif k == 2:
                nums = list(range(i))
                c.request("POST", "/sum", body=json.dumps({"numbers": nums, "name": "t%d" % t}),
                          headers={"Content-Type": "application/json"})
                r = c.getresponse()
                b = r.read()
                check("sum %d/%d" % (t, i), (r.status, b), (200, json.dumps({"sum": sum(nums), "name": "t%d" % t}).encode()))
            else:
                c.request("GET", "/page/a/%d/b%%20c" % i)
                r = c.getresponse()
                b = r.read()
                check("page %d/%d" % (t, i), (r.status, r.getheader("Content-Type"), b),
                      (200, "text/html; charset=utf-8", ("<p>a/%d/b c</p>" % i).encode()))
            check("keep-alive %d/%d" % (t, i), r.getheader("Connection"), None)
        c.close()
    except Exception as e:  # noqa: BLE001 - every failure is a reported difference
        problem("thread %d: %r" % (t, e))


def raw(data):
    s = socket.create_connection(("127.0.0.1", port), timeout=20)
    s.sendall(data)
    out = b""
    while True:
        p = s.recv(65536)
        if not p:
            break
        out += p
    s.close()
    return out


def auto(status, reason, close=True, allow=None, head=False):
    body = reason.encode()
    h = b"HTTP/1.1 %d %s\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: %d\r\n" % (status, reason.encode(), len(body))
    if allow:
        h += b"Allow: " + allow.encode() + b"\r\n"
    if close:
        h += b"Connection: close\r\n"
    return h + b"\r\n" + (b"" if head else body)


def put(rel, data, mtime=None):
    path = os.path.join(folder, *rel.split("/"))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)
    if mtime is not None:
        os.utime(path, (mtime, mtime))
    return path


def static_files():
    """The /static mount (SPEC §5.11.14 Static files)."""
    t0 = 1577934245  # 2020-01-02 03:04:05 UTC
    date = email.utils.formatdate(t0, usegmt=True)
    check("formatdate", date, "Thu, 02 Jan 2020 03:04:05 GMT")
    put("a.css", b"p { margin: 0 }\n", t0)
    put("index.html", b"<h1>static</h1>\n", t0)
    put("sub/index.html", b"<p>sub</p>\n", t0)
    put("sub/data.svg", b"<svg/>", t0)
    big = random.Random(7).randbytes(1 << 20)
    put("big.bin", big)

    def file_reply(ctype, body, close=True, head=False):
        h = b"HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: %d\r\nLast-Modified: %s\r\n" % (
            ctype.encode(), len(body), date.encode())
        if close:
            h += b"Connection: close\r\n"
        return h + b"\r\n" + (b"" if head else body)

    def get(path, extra=b"", method=b"GET"):
        return raw(method + b" " + path + b" HTTP/1.1\r\nHost: t\r\n" + extra + b"Connection: close\r\n\r\n")

    check("static css", get(b"/static/a.css"), file_reply("text/css; charset=utf-8", b"p { margin: 0 }\n"))
    check("static HEAD", get(b"/static/a.css", method=b"HEAD"),
          file_reply("text/css; charset=utf-8", b"p { margin: 0 }\n", head=True))
    check("static index", get(b"/static/"), file_reply("text/html; charset=utf-8", b"<h1>static</h1>\n"))
    check("static sub index", get(b"/static/sub/"), file_reply("text/html; charset=utf-8", b"<p>sub</p>\n"))
    check("static svg", get(b"/static/sub/data.svg"), file_reply("image/svg+xml", b"<svg/>"))
    moved = b"Moved Permanently"
    check("static 301", get(b"/static/sub?q=%41"),
          b"HTTP/1.1 301 Moved Permanently\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: %d\r\n"
          b"Location: /static/sub/?q=%%41\r\nConnection: close\r\n\r\n%s" % (len(moved), moved))
    check("static 304", get(b"/static/a.css", b"If-Modified-Since: " + date.encode() + b"\r\n"),
          b"HTTP/1.1 304 Not Modified\r\nLast-Modified: " + date.encode() + b"\r\nConnection: close\r\n\r\n")
    check("static 304 later", get(b"/static/a.css", b"If-Modified-Since: Sat, 01 Jan 2050 00:00:00 GMT\r\n")[:29],
          b"HTTP/1.1 304 Not Modified\r\nLa")
    earlier = email.utils.formatdate(t0 - 1, usegmt=True).encode()
    check("static 200 earlier", get(b"/static/a.css", b"If-Modified-Since: " + earlier + b"\r\n"),
          file_reply("text/css; charset=utf-8", b"p { margin: 0 }\n"))
    check("static 200 other form", get(b"/static/a.css", b"If-Modified-Since: 2020-01-02T03:04:05Z\r\n"),
          file_reply("text/css; charset=utf-8", b"p { margin: 0 }\n"))
    for bad in (b"/static/../hs.port", b"/static/%2e%2e/hs.port", b"/static/sub/..%2f..%2fhs.port",
                b"/static/.hidden", b"/static/a%5c..%5chs.port", b"/static/C:%5cWindows", b"/static/missing"):
        check("static 404 " + bad.decode(), get(bad), auto(404, "Not Found"))
    put(".hidden", b"no")
    check("static 404 dot file", get(b"/static/.hidden"), auto(404, "Not Found"))
    check("static 405", get(b"/static/a.css", method=b"PUT"), auto(405, "Method Not Allowed", allow="GET, HEAD"))

    c = http.client.HTTPConnection("127.0.0.1", port, timeout=20)
    c.request("GET", "/static/big.bin")
    r = c.getresponse()
    body = r.read()
    check("static 1 MiB", (r.status, r.getheader("Content-Type"), r.getheader("Content-Length"), body == big),
          (200, "application/octet-stream", str(1 << 20), True))
    c.request("GET", "/static/a.css", headers={"If-Modified-Since": date})
    r = c.getresponse()
    check("static 304 keep-alive", (r.status, r.read(), r.getheader("Connection")), (304, b"", None))
    c.request("GET", "/item/after-static")
    r = c.getresponse()
    check("route after static", (r.status, json.loads(r.read())["id"]), (200, "after-static"))
    c.close()

    if server_posix:
        os.symlink(os.path.join("..", "hs.port"), os.path.join(folder, "out.txt"))
        os.symlink(os.path.abspath(os.path.join(folder, "..")), os.path.join(folder, "up"))
        os.symlink("a.css", os.path.join(folder, "in.txt"))
        check("static link out", get(b"/static/out.txt"), auto(404, "Not Found"))
        check("static link to a folder out", get(b"/static/up/hs.port"), auto(404, "Not Found"))
        check("static link inside", get(b"/static/in.txt"), file_reply("text/plain; charset=utf-8", b"p { margin: 0 }\n"))
        locked = put("locked.txt", b"no")
        os.chmod(locked, 0)
        if os.geteuid() != 0:  # root reads it anyway
            check("static 403", get(b"/static/locked.txt"), auto(403, "Forbidden"))


threads = [threading.Thread(target=worker, args=(t,)) for t in range(T)]
for th in threads:
    th.start()
for th in threads:
    th.join(30)

try:
    c = http.client.HTTPConnection("127.0.0.1", port, timeout=20)
    c.request("GET", "/nowhere")
    r = c.getresponse()
    check("404", (r.status, r.reason, r.read(), r.getheader("Content-Type")), (404, "Not Found", b"Not Found", "text/plain; charset=utf-8"))
    c.request("GET", "/echo")
    r = c.getresponse()
    check("405", (r.status, r.getheader("Allow"), r.read()), (405, "POST, PUT", b"Method Not Allowed"))
    c.request("HEAD", "/page/x")
    r = c.getresponse()
    check("HEAD", (r.status, r.getheader("Content-Length"), r.read()), (200, "8", b""))
    c.request("DELETE", "/nothing")
    r = c.getresponse()
    check("204", (r.status, r.getheader("Content-Length"), r.getheader("Content-Type"), r.read()), (204, None, None, b""))
    c.request("GET", "/moved")
    r = c.getresponse()
    check("301", (r.status, r.getheader("Location"), r.getheader("Content-Length"), r.read()), (301, "/page/new", "0", b""))
    c.request("GET", "/boom")
    r = c.getresponse()
    check("500", (r.status, r.read()), (500, b"Internal Server Error"))
    c.request("GET", "/item/after-500")
    r = c.getresponse()
    check("after 500", (r.status, json.loads(r.read())["id"]), (200, "after-500"))
    c.close()

    got = raw(b"GET /item/old HTTP/1.0\r\n\r\n")
    body = b'{"id": "old", "q": {}, "agent": ""}'
    check("HTTP/1.0", got, b"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: %d\r\nConnection: close\r\n\r\n%s" % (len(body), body))
    got = raw(b"GET /item/1 HTTP/1.1\r\n\r\nGET /item/2 HTTP/1.1\r\n\r\nGET /item/3 HTTP/1.1\r\nConnection: close\r\n\r\n")
    check("pipelined", got.count(b"HTTP/1.1 200 OK\r\n"), 3)
    check("pipelined order", [got.index(b'"id": "%d"' % i) for i in (1, 2, 3)] == sorted(got.index(b'"id": "%d"' % i) for i in (1, 2, 3)), True)

    s = socket.create_connection(("127.0.0.1", port), timeout=20)
    s.sendall(b"POST /echo HTTP/1.1\r\nContent-Length: 4\r\nExpect: 100-continue\r\nConnection: close\r\n\r\n")
    check("100-continue", s.recv(1000), b"HTTP/1.1 100 Continue\r\n\r\n")
    s.sendall(b"data")
    out = b""
    while True:
        p = s.recv(65536)
        if not p:
            break
        out += p
    s.close()
    check("after 100", out, b"HTTP/1.1 201 Created\r\nContent-Type: application/octet-stream\r\nContent-Length: 4\r\nX-Body-Length: 4\r\nConnection: close\r\n\r\ndata")

    check("400", raw(b"NOT HTTP\r\n\r\n"), auto(400, "Bad Request"))
    check("400 header", raw(b"GET / HTTP/1.1\r\nBad header\r\n\r\n"), auto(400, "Bad Request"))
    check("413", raw(b"POST /echo HTTP/1.1\r\nContent-Length: 20000000\r\n\r\n"), auto(413, "Request Entity Too Large"))
    check("431", raw(b"GET / HTTP/1.1\r\nX: " + b"a" * 70000 + b"\r\n\r\n"), auto(431, "Request Header Fields Too Large"))
    check("501", raw(b"POST /echo HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n"), auto(501, "Not Implemented"))
    check("505", raw(b"GET / HTTP/3.0\r\n\r\n"), auto(505, "HTTP Version Not Supported"))
    check("HEAD 404", raw(b"HEAD /nowhere HTTP/1.1\r\nConnection: close\r\n\r\n"), auto(404, "Not Found", head=True))

    static_files()

    c = http.client.HTTPConnection("127.0.0.1", port, timeout=20)
    c.request("GET", "/stop")
    r = c.getresponse()
    check("stop", (r.status, r.read()), (200, b"stopping"))
    c.close()
except Exception as e:  # noqa: BLE001
    problem("edge script: %r" % (e,))

if problems:
    for p in problems[:20]:
        print(p)
    if len(problems) > 20:
        print("... %d more" % (len(problems) - 20))
else:
    print("http ok")
